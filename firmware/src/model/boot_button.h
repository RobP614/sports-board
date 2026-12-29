#pragma once
// The BOOT button (GPIO0, active low), read once per loop pass. Portable: the caller passes the pin and millis().
//   released after BOOT_DEBOUNCE_MS and before BOOT_SHORT_MAX_MS: Short, on the release (the address screen)
//   held BOOT_HOLD_MS: Hold, once, while still down (forget WiFi and restart)
//   anything between: nothing
#include <stdint.h>

class BootButton {
 public:
  enum class Event : uint8_t { None, Short, Hold };
  Event update(bool down, uint32_t nowMs);

 private:
  bool down_ = false;
  bool fired_ = false;     // this press already gave Hold
  uint32_t since_ = 0;     // when this press began
};
