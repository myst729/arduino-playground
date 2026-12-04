#include "led.h"

#include <Ticker.h>

namespace Leds
{

  namespace
  {

    const uint8_t kOnLevel = HIGH; // 高电平点亮
    const uint8_t kOffLevel = LOW;

    const uint8_t kMaxLeds = 8; // 引脚表容量上限

    const uint8_t *sPins = nullptr;
    uint8_t sCount = 0;
    volatile bool sBlink[kMaxLeds] = {false};
    volatile bool sOn = false; // 当前半周期是否为“亮”（所有灯共用）

    Ticker sBlinkTicker;
    portMUX_TYPE sLedMux = portMUX_INITIALIZER_UNLOCKED;

    // 按当前相位立即把单个引脚写到应有的电平
    void applyLevel(uint8_t index)
    {
      const bool on = sBlink[index] && sOn;
      digitalWrite(sPins[index], on ? kOnLevel : kOffLevel);
    }

    // esp_timer 任务回调：翻转共享相位并一次性更新所有灯，保证相对同步
    void onTick()
    {
      portENTER_CRITICAL(&sLedMux);
      sOn = !sOn;
      for (uint8_t i = 0; i < sCount; i++)
      {
        applyLevel(i);
      }
      portEXIT_CRITICAL(&sLedMux);
    }

  } // namespace

  void begin(const uint8_t *pins, uint8_t count, uint32_t blinkIntervalMs)
  {
    sBlinkTicker.detach(); // 防止重复 begin() 时旧定时器仍在跑

    sPins = pins;
    sCount = (count > kMaxLeds) ? kMaxLeds : count;

    for (uint8_t i = 0; i < sCount; i++)
    {
      sBlink[i] = false;
      pinMode(sPins[i], OUTPUT);
      digitalWrite(sPins[i], kOffLevel);
    }

    portENTER_CRITICAL(&sLedMux);
    sOn = false;
    portEXIT_CRITICAL(&sLedMux);

    // 半周期翻转一次：首次回调点亮，第二次熄灭，所有灯共用同一相位
    sBlinkTicker.attach_ms(blinkIntervalMs, onTick);
  }

  void setBlink(uint8_t index, bool blink)
  {
    if (index >= sCount)
    {
      return;
    }

    // 标志与电平一起更新，避免“等到下一半周期才亮 / 关闭后还多亮半周期”
    portENTER_CRITICAL(&sLedMux);
    sBlink[index] = blink;
    applyLevel(index);
    portEXIT_CRITICAL(&sLedMux);
  }

  void allOff()
  {
    sBlinkTicker.detach(); // 浅睡前停掉定时器，避免唤醒后补触发

    portENTER_CRITICAL(&sLedMux);
    sOn = false;
    for (uint8_t i = 0; i < sCount; i++)
    {
      digitalWrite(sPins[i], kOffLevel);
    }
    portEXIT_CRITICAL(&sLedMux);
  }

} // namespace Leds
