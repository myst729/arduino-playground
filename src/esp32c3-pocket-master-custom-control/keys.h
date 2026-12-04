// 自定义按键：映射表（CC / 值 / 通道）持久化到 NVS + 按键扫描 / 去抖 / 长按连发
//
// 每个按键保存 {CC 号, 值, 通道}；
// cc 取 kDisabledCc(255) 表示“禁用”型，按下不发送任何 MIDI（合法 CC 为 0..127，255 是带外标记）；
// 值取 kCycleValue(254) 表示“节奏型循环”型，每次触发依次发 0..kCycleCount-1，当前位置只记在运行时变量。
// 值取 kToggleValue(255) 表示“切换”型，每次按下在 0 / 127 之间翻转；
#pragma once

#include <Arduino.h>

namespace Keys
{

  struct Mapping
  {
    uint8_t cc;      // 0..127；或 kDisabledCc 表示“禁用”型（按下不发送）
    uint8_t value;   // 0..127；或 kToggleValue 表示“切换”型
    uint8_t channel; // 1..16
  };

  // cc 的特殊取值：该键禁用，按下不发送任何 MIDI。
  // 与 value 的 kToggleValue 同为 255 但属于不同字段，互不冲突。
  static const uint8_t kDisabledCc = 255;

  // value 的特殊取值：节奏型循环（上位机 cc=94 的选项），每次触发依次发 0..kCycleCount-1。
  // 当前位置只记在运行时变量，不写 NVS，开机 / reload 后都从第一个（0）重新开始。
  static const uint8_t kCycleValue = 254;
  static const uint8_t kCycleCount = 10;

  // value 的特殊取值：每次触发在 0 / 127 之间切换
  static const uint8_t kToggleValue = 255;

  // 映射表 / 扫描表容量上限
  static const uint8_t kMaxCount = 16;

  // 初始化：载入映射表（NVS 有有效数据则用它，否则把 defaults 写入 NVS 并生效），
  // 并初始化按键扫描（pins 共 count 个，按下为低电平，去抖 debounceMs 毫秒）
  void begin(const Mapping *defaults, uint8_t count, const uint8_t *pins, uint32_t debounceMs);

  // 长按连发：repeatCcs 内的 CC 以及“循环”型按键（value=kCycleValue）会连发
  void setRepeat(const uint8_t *repeatCcs, uint8_t ccCount, uint32_t delayMs, uint32_t intervalMs);

  // 触发回调：按键被触发（按下沿或长按连发）时调用，key 为 1..8 的按键号，
  // 其余参数为解析后的 CC / 值 / 通道（key 供回调写日志用）。
  // “禁用”键（cc=kDisabledCc）也会过一次回调，仅供未配对时打印日志，回调不会发送。
  // 返回 true 表示已实际发送；返回 false（例如 BLE 未配对或 emulate 关闭）时“切换”/“循环”型按键不会推进状态
  void setHandler(bool (*onControlChange)(uint8_t key, uint8_t cc, uint8_t value, uint8_t channel));

  // 每轮 loop() 调用一次；返回 true 表示本次有按键触发（按下沿或长按连发），供空闲睡眠计时
  bool poll();

  // 当前生效的映射
  uint8_t count();
  const Mapping &mapping(uint8_t index);

  // NVS 整表读写（供串口协议 get / set / reset 使用）
  bool readStored(Mapping *out);
  void writeStored(const Mapping *in);
  void resetStored(); // 把默认表写回 NVS
  void eraseStored(); // 清除 NVS 中的映射（长按复位用）

  // 重新从 NVS 载入映射表到运行时表，并复位“切换”型按键状态。
  // 供串口协议 reload 命令使用：set/reset 写完 NVS 后无需重启即可生效。
  bool reload();

} // namespace Keys
