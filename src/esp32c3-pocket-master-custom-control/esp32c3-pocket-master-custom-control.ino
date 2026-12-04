// ESP32-C3 BLE MIDI 控制端（主动配对 Pocket Master BLE）
//
// 本文件只保留：灵活配置（引脚 / 常量 / 默认按键表）+ 主体结构（setup / loop + BLE 胶水逻辑）。
// 具体功能实现拆分在同目录各模块中：
//   led.h/.cpp            LED 控制（闪烁 / 熄灭）
//   keys.h/.cpp           自定义按键（映射 + NVS + 扫描 / 去抖 / 长按连发）
//   power.h/.cpp          电源管理（电量 / 充电检测 / 空闲浅睡眠）
//   config_serial.h/.cpp  串口通信（行式 JSON 配置协议）
//   ble_peer.h/.cpp       BLE 对端地址学习 / 持久化 + 长按清除
//   ble_app.h/.cpp        BLE 配对状态 / 地址学习 / 回配超时 / 睡眠进入
//
// 按键功能可配置：8 个按键各自保存 {CC 号, 值, 通道} 到 NVS，
// 开机 setup() 读一次，loop() 查表调用 sendControlChange()。
// 修改配置通过 USB 串口（行式 JSON），写入 NVS 后发 reload 立即生效，无需重启。
//
// 串口走 UART0(GPIO20/21) → 板载 CH343P USB-UART 桥 → USB 口。
// 合宙这块板上 GPIO18/19（ESP32-C3 原生 USB）悬空，
// 因此 "USB CDC On Boot" 保持 Disabled 即可，无需开启。
//
// 串口协议（每行一个 JSON，'\n' 结束）
//   上位机 -> 设备
//     {"cmd":"ping"}                                       探测设备
//     {"cmd":"get"}                                        读配置
//     {"cmd":"set","key":1,"cc":24,"value":0,"channel":1}  改单键（key=1..8, cc=0..127 或 255=禁用, value=0..127 或 254=循环 / 255=切换, channel=1..16）
//     {"cmd":"reset"}                                      恢复默认（写 NVS）
//     {"cmd":"reload"}                                     重新载入 NVS 按键表，立即生效（不重启、不断连）
//     {"cmd":"forget"}                                     忘记已学习 BLE 地址并重启（按键配置不变）
//     {"cmd":"factory"}                                    恢复出厂：清地址 + 默认按键表，重启生效
//     {"cmd":"reboot"}                                     纯重启，保留用于需要完整重启的场景（不清 NVS）
//     {"cmd":"verbose","on":true}                          开关 BLE 扫描详细日志（无需重启/重刷）
//     {"cmd":"emulate","on":true}                          开关按键模拟（未配对时打日志+推进状态，无需重启；不传 on 则取反）
//     {"cmd":"power"}                                      调试：读取电池电压（mV）与电量百分比
//   设备 -> 上位机
//     {"ok":true,"cmd":"ping","product":"pocket-master-custom-control","version":"v0.1.2","verbose":false,"emulate":false}
//     {"ok":true,"cmd":"get","keys":[{"key":1,"cc":24,"value":0,"channel":1}, ...]}
//     {"ok":false,"cmd":"set","error":"out of range"}
//     {"ok":true,"cmd":"reload"}                           已重新载入按键配置
//     {"ok":true,"cmd":"forget"}                           回包后设备立即重启
//     {"ok":true,"cmd":"factory"}                          回包后设备立即重启
//     {"ok":true,"cmd":"reboot"}                           回包后设备立即重启
//     {"ok":true,"cmd":"verbose","on":true}
//     {"ok":true,"cmd":"emulate","on":true}
//     {"ok":true,"cmd":"power","milliVolts":4000,"percent":80}
//   提示：BLE-MIDI 库自己的调试日志也会打在同一个串口上，那是纯文本行；
//         上位机只需解析以 '{' 开头并且含 "ok" 字段的行。
//         上位机必须校验 ping 响应里的 product == "pocket-master-custom-control"，
//         否则可能误连到其他 ESP32 项目。

#include <BLEMIDI_Transport.h>
#include <driver/gpio.h>

#include "ble_midi_client.h" // BLE-MIDI 客户端本地副本，适配 NimBLE 2.x；扫描/配对逻辑与详细日志开关
#include "ble_app.h"         // BLE 配对状态、地址学习、回配超时、空闲睡眠的胶水逻辑
#include "led.h"             // 三颗 LED 的闪烁/熄灭控制（高电平点亮）
#include "keys.h"            // 按键映射（CC/值/通道）、去抖与长按连发
#include "power.h"           // 电池电压换算、充电检测与空闲浅睡眠
#include "config_serial.h"   // USB 串口 JSON 配置协议：ping/get/set/reset/reload/forget/factory/reboot/verbose/emulate/power
#include "ble_peer.h"        // 已学习 BLE 对端地址的 NVS 持久化，以及 ERASE_PIN 长按清除

// ============================ 灵活配置 ============================

#define CONFIG_PRODUCT "pocket-master-custom-control"
#define CONFIG_VERSION "v0.2.1"
#define CONFIG_AUTHOR "Leo DENG"
#define POCKET_MASTER_BLE "Pocket Master BLE" // device broadcast name, do not change!
#define PEER_FALLBACK_MS 30000                // 按地址回配的超时；超时退回按名称搜索

#define KEY_COUNT 8
#define KEY1_PIN GPIO_NUM_7
#define KEY2_PIN GPIO_NUM_6
#define KEY3_PIN GPIO_NUM_8
#define KEY4_PIN GPIO_NUM_13
#define KEY5_PIN GPIO_NUM_10
#define KEY6_PIN GPIO_NUM_3
#define KEY7_PIN GPIO_NUM_19
#define KEY8_PIN GPIO_NUM_18
#define KEY_DEBOUNCE_MS 15     // 按键去抖时间
#define REPEAT_DELAY_MS 500    // 长按连发：按住多久后开始连发
#define REPEAT_INTERVAL_MS 200 // 长按连发：连发间隔

#define ERASE_PIN GPIO_NUM_5
#define ERASE_HOLD_MS 3000 // 长按 ERASE_PIN 多久算“清除已学习地址”

#define BATTERY_CHARGING_PIN GPIO_NUM_4
#define BATTERY_ADC_PIN GPIO_NUM_2
#define BATTERY_ADC_RESISTOR_V 820 // 分压上臂电阻（靠 Vbat），单位 KΩ
#define BATTERY_ADC_RESISTOR_G 820 // 分压下臂电阻（靠 GND），单位 KΩ
#define BATTERY_REPORT_MS 30000    // 电量测量间隔，30s 一次
#define IDLE_SLEEP_MS 1800000      // 30 分钟无操作后进入浅睡眠（仅限电池供电）
#define SERIAL_ACTIVE_MS 6000      // 最近 6s 串口有数据即视为“上位机正在配置”，不睡眠（上位机心跳 2s 一次）

#define LED_COUNT 3
#define BATTERY_LED_INDEX 0            // ledPins 低电量检测
#define BATTERY_LED_PIN GPIO_NUM_0     // Low Power Indicator
#define CHARGING_LED_INDEX 1           // ledPins 下标：充电状态
#define CHARGING_LED_PIN GPIO_NUM_1    // Charging State Indicator
#define CONNECTION_LED_INDEX 2         // ledPins 下标：BLE 配对状态
#define CONNECTION_LED_PIN GPIO_NUM_12 // Bluetooth Connection Indicator
#define LED_BLINK_MS 500               // 闪烁半周期 0.5s

// ============================ 表 / 实例 ============================

BLEMIDI_CREATE_INSTANCE(POCKET_MASTER_BLE, MIDI);

const uint8_t ledPins[LED_COUNT] = {BATTERY_LED_PIN, CHARGING_LED_PIN, CONNECTION_LED_PIN};

const uint8_t keyPins[KEY_COUNT] = {KEY1_PIN, KEY2_PIN, KEY3_PIN, KEY4_PIN, KEY5_PIN, KEY6_PIN, KEY7_PIN, KEY8_PIN};

// 默认按键映射（value = Keys::kToggleValue 表示“切换”型）
const Keys::Mapping DEFAULT_KEYS[KEY_COUNT] = {
    {24, 0, 1},   // KEY1: Preset -
    {25, 0, 1},   // KEY2: Preset +
    {92, 255, 1}, // KEY3: Drum GUI on/off
    {93, 255, 1}, // KEY4: Drum play/stop
    {22, 0, 1},   // KEY5: Preset Band -
    {23, 0, 1},   // KEY6: Preset Band -
    {58, 255, 1}, // KEY7: Tuner GUI on/off
    {94, 254, 1}, // KEY8: Drum Beat cycle
};

// 需要长按连发的 CC：预设组 -/+、预设 -/+
// 注：“循环”型按键（value=254）不受此表限制，由 Keys 内部识别并天然连发
const uint8_t REPEAT_CCS[] = {22, 23, 24, 25};

// ============================ 运行状态 ============================

uint32_t batteryReportTime = 0;
unsigned long lastKeyActivityMs = 0; // 最近一次按键/充电/串口活动时间，用于空闲进入浅睡眠

// MIDI 发送回调：交给 BleApp 在“已配对”时调用
bool sendMidiCc(uint8_t cc, uint8_t value, uint8_t channel)
{
  MIDI.sendControlChange(cc, value, channel);
  return true;
}

// ============================ 电量状态 ============================

// 电量 / 充电状态 -> LED，并按 BATTERY_REPORT_MS 周期测量电量
void updatePowerStatus()
{
  Leds::setBlink(CHARGING_LED_INDEX, Power::isCharging());

  if (millis() - batteryReportTime < BATTERY_REPORT_MS)
  {
    return;
  }
  batteryReportTime = millis();
  const uint8_t percent = Power::voltageToPercent(Power::readMilliVolts());
  Leds::setBlink(BATTERY_LED_INDEX, percent < 20);
}

// ============================ setup / loop ============================

void setup()
{
  Serial.begin(115200);

  // 固件 banner 最先打印：打开串口会使 ESP32 复位，这些启动日志先于上位机的 ping 校验到达。
  // 放在按键初始化之前，让固件日志本身就是“固件信息 → 按键配置 → BLE”的顺序。
  ConfigSerial::begin(CONFIG_PRODUCT, CONFIG_VERSION, CONFIG_AUTHOR);

  // 先设连发参数再 begin()：begin() 里会按 sRepeatDelayMs 初始化首次连发时刻，
  // 顺序反了会用默认 500ms，而不是 REPEAT_DELAY_MS 的配置值。
  Keys::setRepeat(REPEAT_CCS, (uint8_t)(sizeof(REPEAT_CCS) / sizeof(REPEAT_CCS[0])), REPEAT_DELAY_MS, REPEAT_INTERVAL_MS);
  Keys::begin(DEFAULT_KEYS, KEY_COUNT, keyPins, KEY_DEBOUNCE_MS);
  Keys::setHandler(BleApp::onKeyControlChange);
  lastKeyActivityMs = millis(); // 空闲计时从本次开机算起

  Power::begin(BATTERY_ADC_PIN, BATTERY_CHARGING_PIN, BATTERY_ADC_RESISTOR_V, BATTERY_ADC_RESISTOR_G);
  batteryReportTime = millis() - BATTERY_REPORT_MS; // 让首轮 loop 立即测一次电量

  Leds::begin(ledPins, LED_COUNT, LED_BLINK_MS);
  Leds::setBlink(CONNECTION_LED_INDEX, true); // 未配对前闪烁

  BleApp::begin(sendMidiCc, CONNECTION_LED_INDEX, keyPins, KEY_COUNT, PEER_FALLBACK_MS);

  // 清除引脚（替代原先库里的 BLEMIDI.configErasePin()）
  BlePeer::setErasePin(ERASE_PIN, ERASE_HOLD_MS);

  // 有学习到的地址就按地址精确回配，否则按名称搜索
  String peerAddr = BlePeer::loadAddress();
  if (peerAddr.length() > 0)
  {
    BLEMIDI.setName(peerAddr.c_str());
    BleApp::startPeerWatchdog();
    Serial.printf("[蓝牙] 按已学习地址回配 %s\n", peerAddr.c_str());
  }
  else
  {
    BLEMIDI.setName(POCKET_MASTER_BLE);
    Serial.printf("[蓝牙] 按名称搜索 %s\n", POCKET_MASTER_BLE);
  }

  BLEMIDI.setHandleConnected(BleApp::onConnected);
  BLEMIDI.setHandleDisconnected(BleApp::onDisconnected);
  MIDI.begin();
}

void loop()
{
  MIDI.read();
  ConfigSerial::poll();
  if (Keys::poll())
  {
    lastKeyActivityMs = millis(); // 有按键操作，重置空闲计时
  }
  updatePowerStatus();
  Leds::poll();
  BleApp::poll();

  // 只在电池供电（非充电、且无上位机串口活动）时计空闲睡眠。
  //   - 充电中：MCP73831 STAT 为低，isCharging() 为真 → 不睡。
  //   - 上位机配置：心跳 2s 一次 ping，串口持续有数据 → 不睡。
  //   - 充满电：STAT 高阻被判为非充电；若此时也没连上位机，空闲到了就睡，
  //     纯充电不是正常使用状态，这里静默跳过、不做特殊处理。
  if (Power::isCharging() || ConfigSerial::lastRxAgeMs() < SERIAL_ACTIVE_MS)
  {
    lastKeyActivityMs = millis(); // 充电/配置期间持续刷新，拔掉后重新计 30 分钟
  }
  else if (millis() - lastKeyActivityMs >= IDLE_SLEEP_MS)
  {
    BleApp::enterIdleSleep(); // 唤醒后重启，不会返回这里
  }
  delay(2);
}
