// BLE 对端（Pocket Master）地址学习与持久化 + ERASE_PIN 长按清除
//
// 背景：这两项功能原先是通过直接修改第三方库 BLE-MIDI
//       （src/hardware/BLEMIDI_Client_ESP32.h）实现的，库升级后改动被覆盖。
//       现改为全部实现于本目录，不再改动任何第三方库文件。
//
// 地址学习流程：
//   1) 首次启动：NVS 中没有地址 -> 按名称 "Pocket Master BLE" 搜索；
//      连接成功后把对端 MAC 记进 NVS。
//   2) 之后启动：NVS 中有地址 -> 直接按地址回连（比按名扫描更精确）。
//   3) 按地址回连超时（见 PEER_FALLBACK_MS）：认为地址已失效，
//      清除 NVS 中的地址并重启，退回按名称搜索。
//   4) 长按 ERASE_PIN 可手动清除已学习的地址。
//
// 本模块只负责 NVS 持久化与清除引脚检测，不依赖 BLE-MIDI 库；
// 若要在 MIDI.begin() 之前指定连接目标，请配合 BLEMIDI.setName() 使用。
#pragma once

#include <Arduino.h>

namespace BlePeer
{

  // 读取已学习的对端地址（形如 "aa:bb:cc:dd:ee:ff"）；未学习时返回空串
  String loadAddress();

  // 保存 / 清除已学习的对端地址
  void saveAddress(const String &addr);
  void clearAddress();

  // 配置清除引脚（替代原先库里的 BLEMIDI.configErasePin()）
  void setErasePin(uint8_t pin, uint32_t holdMs);

  // 每轮 loop() 调用一次；长按达到 holdMs 时清除已学习地址并返回 true（只返回一次）
  bool pollErasePin();

} // namespace BlePeer
