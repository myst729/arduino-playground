#include "scan_log.h"

namespace ScanLog
{

  static bool sEnabled = (BLEMIDI_SCAN_DEBUG != 0);

  bool enabled()
  {
    return sEnabled;
  }

  void setEnabled(bool value)
  {
    sEnabled = value;
  }

} // namespace ScanLog
