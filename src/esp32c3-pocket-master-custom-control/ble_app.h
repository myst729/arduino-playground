// BLE 连接管理与胶水逻辑
//
// 从 .ino 抽出的部分：连接状态、对端地址学习、按地址回连超时、长按清除、
// 以及空闲睡眠的进入流程。这样 .ino 只保留“硬件配置 + setup/loop 骨架”。
//
// 本模块不直接依赖 BLE-MIDI 实例，发送 CC / 连接 LED / 唤醒按键都通过
// begin() 注入，便于单独测试，也避免在 .ino 与各模块间传来传去。
#pragma once

#include <Arduino.h>

namespace BleApp
{

  // 注入依赖：
  //   sendCc      —— 已连接时发送一个 CC（由 .ino 调 MIDI.sendControlChange）
  //   connectionLedIndex —— 连接状态指示灯下标（未连接闪烁、已连接熄灭）
  //   wakePins/wakeCount  —— 空闲睡眠的唤醒按键表
  //   peerFallbackMs      —— 按地址回连超时，超时清除地址并重启
  void begin(bool (*sendCc)(uint8_t cc, uint8_t value, uint8_t channel),
             uint8_t connectionLedIndex,
             const uint8_t *wakePins, uint8_t wakeCount,
             uint32_t peerFallbackMs);

  // 供 BLEMIDI 注册的连接/断开回调；也供 Keys 注册按键触发回调
  void onConnected();
  void onDisconnected();
  bool onKeyControlChange(uint8_t cc, uint8_t value, uint8_t channel);

  // 每轮 loop() 调用一次：地址学习 / 回连超时 / 长按 ERASE_PIN
  void poll();

  // 在 setup() 里根据是否读到已学习地址，启动回连超时监控
  void startPeerWatchdog();

  // 进入空闲睡眠（阻塞，唤醒后重启，不返回）
  void enterIdleSleep();

  bool isConnected();

} // namespace BleApp
