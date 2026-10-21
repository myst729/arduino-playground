#include "ble_peer.h"

#include <Preferences.h>

namespace BlePeer
{

  namespace
  {

    // 与按键配置的 "midicfg" 分开存，便于单独清除
    const char *const kNvsNamespace = "blecfg";
    const char *const kNvsKey = "addr";

    Preferences sPrefs;

    uint8_t sErasePin = 0;
    uint32_t sHoldMs = 3000;
    bool sEraseReady = false;  // setErasePin() 是否已调用
    bool sEraseDown = false;   // 引脚当前是否处于按下状态
    uint32_t sEraseDownAt = 0; // 本次按下的起始时间
    bool sEraseDone = false;   // 本次上电是否已触发过，避免重复

  }

  String loadAddress()
  {
    sPrefs.begin(kNvsNamespace, true);
    String addr = sPrefs.getString(kNvsKey, "");
    sPrefs.end();
    return addr;
  }

  void saveAddress(const String &addr)
  {
    if (addr.length() == 0)
    {
      return;
    }
    sPrefs.begin(kNvsNamespace, false);
    sPrefs.putString(kNvsKey, addr);
    sPrefs.end();
  }

  void clearAddress()
  {
    sPrefs.begin(kNvsNamespace, false);
    sPrefs.remove(kNvsKey);
    sPrefs.end();
  }

  void setErasePin(uint8_t pin, uint32_t holdMs)
  {
    sErasePin = pin;
    sHoldMs = holdMs;
    sEraseReady = true;
    sEraseDown = false;
    sEraseDone = false;
    pinMode(sErasePin, INPUT_PULLUP);
  }

  bool pollErasePin()
  {
    if (!sEraseReady || sEraseDone)
    {
      return false;
    }

    if (digitalRead(sErasePin) != LOW)
    { // 未按下 / 已松开
      sEraseDown = false;
      return false;
    }

    if (!sEraseDown)
    { // 按下沿
      sEraseDown = true;
      sEraseDownAt = millis();
      return false;
    }

    if (millis() - sEraseDownAt < sHoldMs)
    {
      return false;
    }

    sEraseDone = true;
    clearAddress();
    Serial.println("[BLE] 已清除学习到的对端地址");
    return true;
  }

}
