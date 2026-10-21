// LED 控制：每个指示灯可独立设置“闪烁 / 灭”，并共用同一闪烁相位（同步闪烁）
// 硬件为“高电平点亮”：GPIO 输出高电平时灯亮、低电平时灯灭（见 led.cpp 的 kOnLevel）。
#pragma once

#include <Arduino.h>

namespace Leds
{

  // 配置 LED 引脚表：共 count 个 LED，blinkIntervalMs 为闪烁的半周期（毫秒）
  void begin(const uint8_t *pins, uint8_t count, uint32_t blinkIntervalMs);

  // 第 index 个 LED 是否闪烁（true=闪烁，false=常灭）
  void setBlink(uint8_t index, bool blink);

  // 立即熄灭全部 LED（进入浅睡眠前调用，避免 GPIO 保持电平导致灯常亮耗电）
  void allOff();

  // 每轮 loop() 调用一次（推进闪烁相位）
  void poll();

} // namespace Leds
