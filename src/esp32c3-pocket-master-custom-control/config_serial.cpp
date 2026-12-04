#include "config_serial.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <Arduino_JSON.h>

#include "ble_app.h"
#include "ble_peer.h"
#include "keys.h"
#include "power.h"
#include "scan_log.h"

namespace ConfigSerial
{

  namespace
  {

    const char *sProduct = "";
    const char *sVersion = "";
    const char *sAuthor = "";

    String sRxLine;

    // 最近一次收到串口数据的时间，用于"上位机正在配置时不睡眠"的判断。
    // sHasRx 区分"从未收到数据"与"刚开机"，前者返回一个极大年龄。
    uint32_t sLastRxMs = 0;
    bool sHasRx = false;

    void replyKeys(const char *cmd, const Keys::Mapping *keys, uint8_t count)
    {
      JSONVar root;
      root["ok"] = true;
      root["cmd"] = cmd;

      JSONVar arr;
      for (uint8_t i = 0; i < count; i++)
      {
        JSONVar item;
        item["key"] = i + 1;
        item["cc"] = keys[i].cc;
        item["value"] = keys[i].value;
        item["channel"] = keys[i].channel;
        arr[i] = item;
      }
      root["keys"] = arr;

      Serial.println(JSON.stringify(root));
    }

    void replyError(const char *cmd, const char *error)
    {
      JSONVar root;
      root["ok"] = false;
      root["cmd"] = cmd;
      root["error"] = error;
      Serial.println(JSON.stringify(root));
    }

    void handleCommand(const String &line)
    {
      JSONVar req = JSON.parse(line);
      if (JSON.typeof(req) != "object")
      {
        replyError("", "invalid json");
        return;
      }

      const char *cmd = (const char *)req["cmd"];
      if (cmd == nullptr)
      {
        replyError("", "missing cmd");
        return;
      }

      const uint8_t count = Keys::count();

      if (strcmp(cmd, "ping") == 0)
      {
        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "ping";
        root["product"] = sProduct;
        root["version"] = sVersion;
        root["author"] = sAuthor;
        root["verbose"] = ScanLog::enabled();
        root["emulate"] = BleApp::isEmulate();
        Serial.println(JSON.stringify(root));
        return;
      }

      if (strcmp(cmd, "get") == 0)
      {
        Keys::Mapping tmp[Keys::kMaxCount];
        if (!Keys::readStored(tmp))
        {
          for (uint8_t i = 0; i < count; i++)
            tmp[i] = Keys::mapping(i);
        }
        replyKeys("get", tmp, count);
        return;
      }

      if (strcmp(cmd, "set") == 0)
      {
        if (!req.hasOwnProperty("key") || !req.hasOwnProperty("cc") || !req.hasOwnProperty("value") || !req.hasOwnProperty("channel"))
        {
          replyError("set", "need key,cc,value,channel");
          return;
        }

        const int key = (int)req["key"];
        const int cc = (int)req["cc"];
        const int value = (int)req["value"];
        const int channel = (int)req["channel"];

        if (key < 1 || key > count || cc < 0 ||
            (cc > 127 && cc != Keys::kDisabledCc) || value < 0 ||
            (value > 127 && value != Keys::kCycleValue && value != Keys::kToggleValue) || channel < 1 || channel > 16)
        {
          replyError("set", "out of range");
          return;
        }

        Keys::Mapping tmp[Keys::kMaxCount];
        if (!Keys::readStored(tmp))
        {
          for (uint8_t i = 0; i < count; i++)
            tmp[i] = Keys::mapping(i);
        }
        tmp[key - 1].cc = (uint8_t)cc;
        tmp[key - 1].value = (uint8_t)value;
        tmp[key - 1].channel = (uint8_t)channel;
        Keys::writeStored(tmp);

        Serial.printf("[存储] KEY%d 已写入 NVS\n", key);
        replyKeys("set", tmp, count); // 回显整表，上位机无需再 get
        return;
      }

      if (strcmp(cmd, "reset") == 0)
      {
        Keys::resetStored();
        Serial.println("[存储] 已恢复默认配置（写入 NVS）");

        Keys::Mapping tmp[Keys::kMaxCount];
        Keys::readStored(tmp);
        replyKeys("reset", tmp, count);
        return;
      }

      // 把刚写入 NVS 的按键表重新载入运行时表，无需重启、串口不断连。
      if (strcmp(cmd, "reload") == 0)
      {
        if (!Keys::reload())
        {
          replyError("reload", "no stored config");
          return;
        }
        Serial.println("[存储] 已从 NVS 重新载入按键配置，立即生效");

        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "reload";
        Serial.println(JSON.stringify(root));
        return;
      }

      // 运行时切换 BLE 扫描过程详细日志，无需重刷固件。
      // 只影响高频扫描日志；配对/失败等关键事件始终输出。
      if (strcmp(cmd, "verbose") == 0)
      {
        if (!req.hasOwnProperty("on"))
        {
          replyError("verbose", "need on");
          return;
        }
        const bool on = (bool)req["on"];
        ScanLog::setEnabled(on);
        Serial.printf("[串口] 扫描详细日志已%s\n", on ? "打开" : "关闭");

        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "verbose";
        root["on"] = on;
        Serial.println(JSON.stringify(root));
        return;
      }

      // 模拟模式（运行时，不写 NVS）：未配对时按键仍打印效果日志，
      // 且让“切换/循环”状态继续推进，便于未接 PM 时在上位机验证按键配置。
      // 不传 on 则取反切换，传 on 则显式设置。重启后复位为关闭。
      if (strcmp(cmd, "emulate") == 0)
      {
        const bool on = req.hasOwnProperty("on") ? (bool)req["on"] : !BleApp::isEmulate();
        BleApp::setEmulate(on);
        Serial.printf("[串口] 按键模拟已%s\n", on ? "打开" : "关闭");

        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "emulate";
        root["on"] = on;
        Serial.println(JSON.stringify(root));
        return;
      }

      // 调试用：即时采样电池电压（mV）与电量百分比。只读，不写 NVS、不改运行时状态。
      if (strcmp(cmd, "power") == 0)
      {
        const uint32_t milliVolts = Power::readMilliVolts();
        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "power";
        root["milliVolts"] = (int)milliVolts;
        root["percent"] = (int)Power::voltageToPercent(milliVolts);
        Serial.println(JSON.stringify(root));
        return;
      }

      // 忘记对端：只清除已学习的 BLE 地址（NVS 命名空间 blecfg / 键 addr），
      // 按键配置不动。先回包再重启，让“按名称搜索”生效。
      if (strcmp(cmd, "forget") == 0)
      {
        BlePeer::clearAddress();
        Serial.println("[存储] 已清除学习地址，即将重启");

        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "forget";
        Serial.println(JSON.stringify(root));
        Serial.flush();
        delay(100);
        ESP.restart();
        return;
      }

      // 恢复出厂：清除已学习地址 + 把默认按键表写回 NVS，重启后全部生效。
      if (strcmp(cmd, "factory") == 0)
      {
        BlePeer::clearAddress();
        Keys::resetStored();
        Serial.println("[存储] 已恢复出厂设置（清除学习地址 + 默认按键表），即将重启");

        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "factory";
        Serial.println(JSON.stringify(root));
        Serial.flush();
        delay(100);
        ESP.restart();
        return;
      }

      // 纯重启：不清除任何 NVS 数据。按键配置改由 reload 即时生效，
      // reboot 保留用于需要完整重启的场景（不清学习地址、不重置按键配置）。
      if (strcmp(cmd, "reboot") == 0)
      {
        JSONVar root;
        root["ok"] = true;
        root["cmd"] = "reboot";
        Serial.println(JSON.stringify(root));
        Serial.flush();
        delay(100);
        ESP.restart();
        return;
      }

      replyError(cmd, "unknown cmd");
    }

  } // namespace

  void begin(const char *product, const char *version, const char *author)
  {
    sProduct = product;
    sVersion = version;
    sAuthor = author;

    // __DATE__ 形如 "Dec  1 2026"，转成 ISO 格式 "2026-12-01" 更易读
    static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *d = __DATE__;
    char mon[4] = {d[0], d[1], d[2], 0};
    const char *p = strstr(kMonths, mon);
    const int month = p ? static_cast<int>(p - kMonths) / 3 + 1 : 0;
    const int day = atoi(d + 4);
    const int year = atoi(d + 7);

    Serial.printf(
        "[固件] %s %s by %s (built at %04d-%02d-%02d %s)\n",
        sProduct, sVersion, sAuthor, year, month, day, __TIME__);
  }

  void poll()
  {
    if (Serial.available())
    {
      sHasRx = true;
      sLastRxMs = millis();
    }
    while (Serial.available())
    {
      const char c = (char)Serial.read();
      if (c == '\n')
      {
        if (sRxLine.length() > 0)
        {
          handleCommand(sRxLine);
        }
        sRxLine = "";
      }
      else if (c != '\r' && sRxLine.length() < 256)
      {
        sRxLine += c;
      }
    }
  }

  // 距最近一次收到串口数据的毫秒数；从未收到过返回 0xFFFFFFFF。
  // 上位机靠它判断"设备正在被配置"不进入空闲睡眠。
  uint32_t lastRxAgeMs()
  {
    return sHasRx ? (millis() - sLastRxMs) : 0xFFFFFFFFu;
  }

} // namespace ConfigSerial
