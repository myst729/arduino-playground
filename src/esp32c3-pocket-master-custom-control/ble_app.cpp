#include "ble_app.h"

// 本模块只用 NimBLEDevice 的静态方法（取已配对客户端、deinit 关射频）。
// 必须与 ble_midi_client.h 一样直接包含 NimBLEDevice.h：
// BLEMIDI_Transport.h 是纯模板、不会引入 NimBLE 声明。
#include <NimBLEDevice.h>

#include "ble_peer.h"
#include "keys.h"
#include "led.h"
#include "power.h"

namespace BleApp
{

  namespace
  {

    bool sConnected = false;
    bool (*sSendCc)(uint8_t, uint8_t, uint8_t) = nullptr;

    uint8_t sConnectionLedIndex = 2;
    const uint8_t *sWakePins = nullptr;
    uint8_t sWakeCount = 0;

    uint32_t sPeerFallbackMs = 30000;
    bool sPeerArmed = false;
    unsigned long sPeerDeadlineMs = 0;
    bool sPendingPeerLearn = false;

  } // namespace

  void begin(bool (*sendCc)(uint8_t cc, uint8_t value, uint8_t channel),
             uint8_t connectionLedIndex,
             const uint8_t *wakePins, uint8_t wakeCount,
             uint32_t peerFallbackMs)
  {
    sSendCc = sendCc;
    sConnectionLedIndex = connectionLedIndex;
    sWakePins = wakePins;
    sWakeCount = wakeCount;
    sPeerFallbackMs = peerFallbackMs;
  }

  bool isConnected()
  {
    return sConnected;
  }

  bool onKeyControlChange(uint8_t cc, uint8_t value, uint8_t channel)
  {
    if (!sConnected || !sSendCc)
    {
      return false; // 让 Keys 回滚“切换”型状态
    }
    return sSendCc(cc, value, channel);
  }

  void onConnected()
  {
    sConnected = true;
    Leds::setBlink(sConnectionLedIndex, false); // 已配对：熄灭，省电
    sPendingPeerLearn = true;                   // 交给 poll() 写 NVS，回调里不做重活
  }

  void onDisconnected()
  {
    sConnected = false;
    Leds::setBlink(sConnectionLedIndex, true); // 未配对：闪烁提示
  }

  void startPeerWatchdog()
  {
    sPeerArmed = true;
    sPeerDeadlineMs = millis() + sPeerFallbackMs;
  }

  void poll()
  {
    // 配对成功：把对端 MAC 记到 NVS，下次启动即可按地址精确回配
    if (sPendingPeerLearn)
    {
      sPendingPeerLearn = false;
      auto clients = NimBLEDevice::getConnectedClients();
      if (!clients.empty())
      {
        String addr = clients[0]->getPeerAddress().toString().c_str();
        if (addr.length() > 0 && addr != BlePeer::loadAddress())
        {
          BlePeer::saveAddress(addr);
          Serial.printf("[BLE] 已学习对端地址 %s\n", addr.c_str());
        }
      }
    }

    // 已配对则解除超时监控
    if (sPeerArmed && sConnected)
    {
      sPeerArmed = false;
    }

    // 长按 ERASE_PIN：清除已学习的对端地址 + 重置按键配置，重启后按名称重新搜索
    if (BlePeer::pollErasePin())
    {
      Serial.println("[配置] 长按复位：已清除对端地址并重置按键配置，重启后生效");
      Keys::eraseStored();
      ESP.restart();
    }

    // 按地址回配超时：地址可能已失效，清除后重启，退回按名称搜索
    if (sPeerArmed && !sConnected && (long)(millis() - sPeerDeadlineMs) >= 0)
    {
      Serial.println("[BLE] 按地址回配超时，清除地址并重启");
      BlePeer::clearAddress();
      ESP.restart();
    }
  }

  void enterIdleSleep()
  {
    Serial.println("[电源] 长时间无操作，进入浅睡眠，按任意键唤醒");
    Serial.flush();

    Leds::allOff();                                   // 浅睡眠期间 GPIO 电平保持，先熄灯避免耗电
    NimBLEDevice::deinit(true);                       // 睡眠会切断射频，配对本就保不住；显式关闭更省电
    Power::sleepUntilKeyPress(sWakePins, sWakeCount); // 阻塞直到按键，唤醒后重启（不返回）
  }

} // namespace BleApp
