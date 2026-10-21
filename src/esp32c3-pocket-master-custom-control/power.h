// 电源管理：电池电压 / 电量换算、充电状态、空闲浅睡眠
#pragma once

#include <Arduino.h>

namespace Power
{

  // adcPin 接电池分压中点；chargingPin 接 MCP73831 的 STAT（充电中为低电平）
  // resistorVK / resistorGK 为分压上臂（靠 Vbat）/ 下臂（靠 GND）电阻，单位 KΩ。
  // 还原公式：Vbat = Vadc * (resistorVK + resistorGK) / resistorGK。
  void begin(uint8_t adcPin, uint8_t chargingPin, uint32_t resistorVK, uint32_t resistorGK);

  // 采样电池分压并还原为实际电压（毫伏）
  uint32_t readMilliVolts();

  // 18650 (Li-ion) 电压 -> 电量百分比
  uint8_t voltageToPercent(uint32_t milliVolts);

  // 是否正在充电（STAT 引脚为低电平）。
  // 注意：MCP73831 在“充满”和“未接电源”时 STAT 都是高阻态，此处无法区分，
  // 二者都会返回 false；完整处理见 loop() 中结合串口活动的睡眠判断。
  bool isCharging();

  // 进入浅睡眠，直到 wakePins 中任一引脚被拉低；唤醒后自动重启（不返回）
  void sleepUntilKeyPress(const uint8_t *wakePins, uint8_t wakeCount);

} // namespace Power
