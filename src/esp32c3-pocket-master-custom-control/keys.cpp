#include "keys.h"

#include <Preferences.h>

namespace Keys
{

  namespace
  {

    const char *const kNvsNamespace = "midicfg";
    const char *const kNvsKey = "keys";

    Preferences sPrefs;

    Mapping sMapping[kMaxCount];
    bool sToggle[kMaxCount] = {false}; // “切换”型按键当前状态
    uint8_t sCount = 0;

    const Mapping *sDefaults = nullptr; // begin() 记录的默认表，resetStored() 用
    const uint8_t *sPins = nullptr;
    uint32_t sDebounceMs = 15;

    bool (*sHandler)(uint8_t, uint8_t, uint8_t) = nullptr;

    const uint8_t *sRepeatCcs = nullptr;
    uint8_t sRepeatCcCount = 0;
    uint32_t sRepeatDelayMs = 500;
    uint32_t sRepeatIntervalMs = 200;

    // 按键去抖 + 边沿检测状态
    struct ScanState
    {
      bool lastRaw;            // 上一次读到的原始电平（按下为 true）
      bool stable;             // 去抖后的稳定电平
      unsigned long changedAt; // lastRaw 最近一次变化的时间
      unsigned long repeatAt;  // 长按连发的下一次触发时间
    };
    ScanState sScan[kMaxCount];

    bool isRepeatable(uint8_t cc)
    {
      for (uint8_t i = 0; i < sRepeatCcCount; i++)
      {
        if (sRepeatCcs[i] == cc)
          return true;
      }
      return false;
    }

    // 触发第 index 个按键：解析“切换”型取值后交给回调；
    // 若回调实际未发送（如 BLE 未配对），回滚“切换”状态，保证与对端所见一致
    void trigger(uint8_t index, bool allowToggle)
    {
      Mapping m = sMapping[index];
      bool flipped = false;
      if (allowToggle && m.value == kToggleValue)
      {
        sToggle[index] = !sToggle[index];
        m.value = sToggle[index] ? 127 : 0;
        flipped = true;
      }

      const bool sent = sHandler && sHandler(m.cc, m.value, m.channel);
      if (flipped && !sent)
      {
        sToggle[index] = !sToggle[index];
      }
    }

  } // namespace

  void begin(const Mapping *defaults, uint8_t count, const uint8_t *pins, uint32_t debounceMs)
  {
    sDefaults = defaults;
    sCount = (count > kMaxCount) ? kMaxCount : count;
    sPins = pins;
    sDebounceMs = debounceMs;

    if (readStored(sMapping))
    {
      Serial.println("[配置] 已从 NVS 读取按键配置");
    }
    else
    {
      memcpy(sMapping, sDefaults, sizeof(Mapping) * sCount);
      writeStored(sMapping);
      Serial.println("[配置] NVS 无有效配置，已写入默认值");
    }

    for (uint8_t i = 0; i < sCount; i++)
    {
      if (sMapping[i].value == kToggleValue)
      {
        Serial.printf("[配置] KEY%u: CC %u = 切换 (CH %u)\n", i + 1, sMapping[i].cc, sMapping[i].channel);
      }
      else
      {
        Serial.printf("[配置] KEY%u: CC %u = %u (CH %u)\n", i + 1, sMapping[i].cc, sMapping[i].value, sMapping[i].channel);
      }
    }

    for (uint8_t i = 0; i < sCount; i++)
    {
      sToggle[i] = false;
      pinMode(sPins[i], INPUT_PULLUP);
      const bool raw = (digitalRead(sPins[i]) == LOW);
      sScan[i].lastRaw = raw;
      sScan[i].stable = raw;
      sScan[i].changedAt = millis();
      sScan[i].repeatAt = millis() + sRepeatDelayMs;
    }
  }

  bool poll()
  {
    bool triggered = false;
    const unsigned long now = millis();
    for (uint8_t i = 0; i < sCount; i++)
    {
      const bool raw = (digitalRead(sPins[i]) == LOW); // 按下 = true

      if (raw != sScan[i].lastRaw)
      {
        sScan[i].lastRaw = raw;
        sScan[i].changedAt = now;
        continue;
      }
      if (now - sScan[i].changedAt < sDebounceMs)
        continue; // 还在抖动窗口内

      if (sScan[i].stable != raw)
      {
        sScan[i].stable = raw;
        if (raw)
        {
          trigger(i, true); // 按下沿立即触发一次
          sScan[i].repeatAt = now + sRepeatDelayMs;
          triggered = true;
        }
        continue;
      }

      // 长按连发：仅对可连发的 CC 生效，且不用于“切换”型按键
      if (!sScan[i].stable || sMapping[i].value == kToggleValue)
        continue;
      if (!isRepeatable(sMapping[i].cc))
        continue;
      if ((long)(now - sScan[i].repeatAt) < 0)
        continue;

      sScan[i].repeatAt = now + sRepeatIntervalMs;
      trigger(i, false);
      triggered = true; // 长按连发也是有效按键活动，需刷新空闲睡眠计时
    }
    return triggered;
  }

  uint8_t count()
  {
    return sCount;
  }

  const Mapping &mapping(uint8_t index)
  {
    return sMapping[index];
  }

  bool readStored(Mapping *out)
  {
    const size_t bytes = sizeof(Mapping) * sCount;
    sPrefs.begin(kNvsNamespace, true);
    const bool ok = (sPrefs.getBytesLength(kNvsKey) == bytes) &&
                    (sPrefs.getBytes(kNvsKey, out, bytes) == bytes);
    sPrefs.end();
    return ok;
  }

  void writeStored(const Mapping *in)
  {
    sPrefs.begin(kNvsNamespace, false);
    sPrefs.putBytes(kNvsKey, in, sizeof(Mapping) * sCount);
    sPrefs.end();
  }

  void resetStored()
  {
    writeStored(sDefaults);
  }

  void eraseStored()
  {
    sPrefs.begin(kNvsNamespace, false);
    sPrefs.remove(kNvsKey);
    sPrefs.end();
  }

  bool reload()
  {
    Mapping tmp[kMaxCount];
    if (!readStored(tmp))
      return false;

    memcpy(sMapping, tmp, sizeof(Mapping) * sCount);
    // “切换”型状态与具体配置绑定，重新载入后回到初始态，与重启后的行为一致。
    // 去抖/长按扫描状态保持不变，避免 reload 瞬间正在按下的键被误判为新的按下沿。
    for (uint8_t i = 0; i < sCount; i++)
      sToggle[i] = false;
    return true;
  }

  void setRepeat(const uint8_t *repeatCcs, uint8_t ccCount, uint32_t delayMs, uint32_t intervalMs)
  {
    sRepeatCcs = repeatCcs;
    sRepeatCcCount = ccCount;
    sRepeatDelayMs = delayMs;
    sRepeatIntervalMs = intervalMs;
  }

  void setHandler(bool (*onControlChange)(uint8_t, uint8_t, uint8_t))
  {
    sHandler = onControlChange;
  }

} // namespace Keys
