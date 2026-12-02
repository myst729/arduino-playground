// 扫描过程详细日志开关（运行时可改，无需重新烧录固件）
//
// 默认关闭，避免每轮 BLE 扫描刷屏；上位机日志区的“详细日志”按钮通过
// 串口命令 {"cmd":"verbose","on":true/false} 切换。
// 配对成功 / 失败 / 达到上限等关键事件不受此开关影响，始终输出。
//
// 如需改默认行为，仍可在编译期定义 BLEMIDI_SCAN_DEBUG=1（构建系统 -D 或 Arduino IDE 菜单），
// 此时开机默认打开，运行时依然可以关闭。
#pragma once

#ifndef BLEMIDI_SCAN_DEBUG
#define BLEMIDI_SCAN_DEBUG 0
#endif

namespace ScanLog
{

  bool enabled();
  void setEnabled(bool value);

} // namespace ScanLog
