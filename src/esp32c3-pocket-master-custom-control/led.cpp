#include "led.h"

namespace Leds
{

  namespace
  {

    const uint8_t kOnLevel = HIGH; // 高电平点亮
    const uint8_t kOffLevel = LOW;

    const uint8_t kMaxLeds = 8; // 引脚表容量上限

    const uint8_t *sPins = nullptr;
    uint8_t sCount = 0;
    bool sBlink[kMaxLeds] = {false};
    uint32_t sBlinkIntervalMs = 500;
    uint32_t sPhaseStartMs = 0; // 本闪烁周期的起点

  } // namespace

  void begin(const uint8_t *pins, uint8_t count, uint32_t blinkIntervalMs)
  {
    sPins = pins;
    sCount = (count > kMaxLeds) ? kMaxLeds : count;
    sBlinkIntervalMs = blinkIntervalMs;
    sPhaseStartMs = millis();

    for (uint8_t i = 0; i < sCount; i++)
    {
      sBlink[i] = false;
      pinMode(sPins[i], OUTPUT);
      digitalWrite(sPins[i], kOffLevel);
    }
  }

  void setBlink(uint8_t index, bool blink)
  {
    if (index < sCount)
    {
      sBlink[index] = blink;
    }
  }

  void allOff()
  {
    for (uint8_t i = 0; i < sCount; i++)
    {
      digitalWrite(sPins[i], kOffLevel);
    }
  }

  void poll()
  {
    const uint32_t elapsed = millis() - sPhaseStartMs;

    if (elapsed < sBlinkIntervalMs)
    {
      return; // 前半周期保持熄灭
    }

    if (elapsed < 2 * sBlinkIntervalMs)
    {
      for (uint8_t i = 0; i < sCount; i++)
      {
        if (sBlink[i])
        {
          digitalWrite(sPins[i], kOnLevel);
        }
      }
      return;
    }

    // 一个完整周期结束：全部熄灭并进入下一周期
    for (uint8_t i = 0; i < sCount; i++)
    {
      digitalWrite(sPins[i], kOffLevel);
    }
    sPhaseStartMs = millis();
  }

} // namespace Leds
