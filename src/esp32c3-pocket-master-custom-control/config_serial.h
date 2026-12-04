// 串口通信：USB 串口上的行式 JSON 配置协议（ping / get / set / reset / reload / verbose / emulate / power / forget / factory / reboot）
//
// 每行一个 JSON，以 '\n' 结束。上位机需校验 ping 响应里的 product，
// 以免误连到其他 ESP32 项目。
// forget 只清除已学习的 BLE 地址；factory 同时清地址并恢复默认按键表；两者都重启。
// reload 只重新载入 NVS 按键表（不重启）；reboot 只重启（不清任何 NVS 数据）。
#pragma once

#include <Arduino.h>

namespace ConfigSerial
{

  // product / version / author 用于 ping 应答，供上位机识别本设备；
  // begin() 同时在串口打印一行版本信息（含编译时间），便于排查固件版本。
  void begin(const char *product, const char *version, const char *author);

  // 每轮 loop() 调用一次：读取串口数据并按协议处理
  void poll();

  // 距最近一次收到串口数据的毫秒数；从未收到过返回 0xFFFFFFFF。
  // 供电判断用：上位机心跳/配置期间串口持续有数据，据此避免进入空闲睡眠。
  uint32_t lastRxAgeMs();

} // namespace ConfigSerial
