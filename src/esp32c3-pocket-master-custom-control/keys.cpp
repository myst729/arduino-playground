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
    uint8_t sCycleIndex = 0;           // “循环”型按键当前发到节奏型的下标（0..kCycleCount-1），不写 NVS
    uint8_t sCount = 0;

    const Mapping *sDefaults = nullptr; // begin() 记录的默认表，resetStored() 用
    const uint8_t *sPins = nullptr;
    uint32_t sDebounceMs = 15;

    bool (*sHandler)(uint8_t, uint8_t, uint8_t, uint8_t) = nullptr;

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

    // 触发第 index 个按键：解析“切换”/“循环”型取值后交给回调；
    // 若回调返回 false（BLE 未配对且 emulate 关闭），回滚运行时状态，保证与对端所见一致。
    // emulate 开启时回调即使未真正发送也返回 true，让状态照常推进，便于在上位机验证序列。
    // allowToggle 只约束“切换”型（按下沿翻转、连发不翻转）；“循环”型按下沿和连发都推进。
    // “禁用”型（cc=kDisabledCc）在最前面短路，不发送、也不推进任何运行时状态；
    // 但仍过一次回调，让未配对时能在日志里看到这个键被按下（回调不会发送）。
    void trigger(uint8_t index, bool allowToggle)
    {
      const Mapping original = sMapping[index];
      if (original.cc == kDisabledCc)
      {
        if (sHandler)
          sHandler(index + 1, original.cc, original.value, original.channel);
        return;
      }

      Mapping m = original;
      bool flipped = false;
      bool cycled = false;
      const uint8_t prevCycleIndex = sCycleIndex;

      if (allowToggle && original.value == kToggleValue)
      {
        sToggle[index] = !sToggle[index];
        m.value = sToggle[index] ? 127 : 0;
        flipped = true;
      }
      else if (original.value == kCycleValue)
      {
        m.value = sCycleIndex;
        sCycleIndex = (sCycleIndex + 1) % kCycleCount;
        cycled = true;
      }

      const bool sent = sHandler && sHandler(index + 1, m.cc, m.value, m.channel);
      if (!sent)
      {
        if (flipped)
          sToggle[index] = !sToggle[index];
        if (cycled)
          sCycleIndex = prevCycleIndex;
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
      Serial.println("[存储] 已从 NVS 读取按键配置");
    }
    else
    {
      memcpy(sMapping, sDefaults, sizeof(Mapping) * sCount);
      writeStored(sMapping);
      Serial.println("[存储] NVS 无有效配置，已写入默认值");
    }

    for (uint8_t i = 0; i < sCount; i++)
    {
      if (sMapping[i].cc == kDisabledCc)
      {
        Serial.printf("[存储] KEY%u: 禁用 (CH %u)\n", i + 1, sMapping[i].channel);
      }
      else if (sMapping[i].value == kCycleValue)
      {
        Serial.printf("[存储] KEY%u: CC %u = 循环 (CH %u)\n", i + 1, sMapping[i].cc, sMapping[i].channel);
      }
      else if (sMapping[i].value == kToggleValue)
      {
        Serial.printf("[存储] KEY%u: CC %u = 切换 (CH %u)\n", i + 1, sMapping[i].cc, sMapping[i].channel);
      }
      else
      {
        Serial.printf("[存储] KEY%u: CC %u = %u (CH %u)\n", i + 1, sMapping[i].cc, sMapping[i].value, sMapping[i].channel);
      }
    }

    sCycleIndex = 0; // 循环型：开机从第一个节奏型开始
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

      // 长按连发：可连发的 CC 或“循环”型按键才连发；“切换”型与“禁用”型不连发
      if (!sScan[i].stable || sMapping[i].value == kToggleValue || sMapping[i].cc == kDisabledCc)
        continue;
      if (!isRepeatable(sMapping[i].cc) && sMapping[i].value != kCycleValue)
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
    // “循环”型同理归零（配置可能已变），从第一个节奏型重新开始。
    // “切换”型状态与具体配置绑定，重新载入后回到初始态，与重启后的行为一致。
    // 去抖/长按扫描状态保持不变，避免 reload 瞬间正在按下的键被误判为新的按下沿。
    sCycleIndex = 0;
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

  void setHandler(bool (*onControlChange)(uint8_t, uint8_t, uint8_t, uint8_t))
  {
    sHandler = onControlChange;
  }

} // namespace Keys
