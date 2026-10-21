#include "power.h"

#include <esp_sleep.h>
#include <driver/gpio.h>

namespace Power
{

  namespace
  {

    const uint8_t kSampleCount = 10; // 多次采样平均，抑制高阻分压噪声

    // 18650 (Li-ion) 电压-电量对照表，电压从低到高
    struct BatPoint
    {
      uint32_t voltage;
      uint8_t percent;
    };
    const BatPoint kBatTable[] = {
        {3000, 0}, {3300, 4}, {3400, 8}, {3500, 15}, {3600, 25}, {3700, 40}, {3850, 60}, {4000, 80}, {4150, 95}, {4200, 100}};
    const uint8_t kBatPointCount = sizeof(kBatTable) / sizeof(kBatTable[0]);

    uint8_t sAdcPin = 0;
    uint8_t sChargingPin = 0;
    uint32_t sResistorVK = 1; // 分压上臂（靠 Vbat），KΩ
    uint32_t sResistorGK = 1; // 分压下臂（靠 GND），KΩ

  } // namespace

  void begin(uint8_t adcPin, uint8_t chargingPin, uint32_t resistorVK, uint32_t resistorGK)
  {
    sAdcPin = adcPin;
    sChargingPin = chargingPin;
    sResistorVK = resistorVK;
    sResistorGK = resistorGK;

    analogReadResolution(12);
    analogSetPinAttenuation(sAdcPin, ADC_11db); // 量程 0~2500mV
    delay(1000);                                // 上电后等分压中点 1uF 电容充满

    pinMode(sChargingPin, INPUT_PULLUP);
  }

  uint32_t readMilliVolts()
  {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < kSampleCount; i++)
    {
      sum += analogReadMilliVolts(sAdcPin);
      delay(2);
    }
    // Vbat = Vadc * (R上 + R下) / R下；电阻同单位即可，比值抵消
    return sum * (sResistorVK + sResistorGK) / (sResistorGK * kSampleCount);
  }

  uint8_t voltageToPercent(uint32_t milliVolts)
  {
    if (milliVolts <= kBatTable[0].voltage)
    {
      return 0;
    }
    if (milliVolts >= kBatTable[kBatPointCount - 1].voltage)
    {
      return 100;
    }

    for (uint8_t i = 1; i < kBatPointCount; i++)
    {
      if (milliVolts <= kBatTable[i].voltage)
      {
        const BatPoint &lo = kBatTable[i - 1];
        const BatPoint &hi = kBatTable[i];
        return (uint8_t)(lo.percent + (hi.percent - lo.percent) * (milliVolts - lo.voltage) / (hi.voltage - lo.voltage));
      }
    }
    return 100;
  }

  // 说明：MCP73831 的 STAT 只有两种可辨状态——充电中拉低，充满/未接电源均为高阻态。
  // 因此本函数只能识别"正在充电"，无法区分"已充满仍插着 USB"与"完全没插电"。
  // 充满场景按"电池供电"处理（空闲到了就睡），这是可接受的，见 loop() 的睡眠判断。
  bool isCharging()
  {
    return digitalRead(sChargingPin) == LOW;
  }

  void sleepUntilKeyPress(const uint8_t *wakePins, uint8_t wakeCount)
  {
    for (uint8_t i = 0; i < wakeCount; i++)
    {
      gpio_wakeup_enable((gpio_num_t)wakePins[i], GPIO_INTR_LOW_LEVEL);
    }
    esp_sleep_enable_gpio_wakeup();

    esp_light_sleep_start(); // 阻塞，直到有按键被按下

    esp_restart(); // 唤醒后重启，由 setup() 重新初始化并重连 BLE
  }

} // namespace Power
