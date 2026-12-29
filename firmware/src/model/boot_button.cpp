#include "boot_button.h"

#include "config.h"

BootButton::Event BootButton::update(bool down, uint32_t nowMs) {
  if (down) {
    if (!down_) {
      down_ = true;
      fired_ = false;
      since_ = nowMs;
    }
    if (!fired_ && (uint32_t)(nowMs - since_) >= BOOT_HOLD_MS) {
      fired_ = true;
      return Event::Hold;
    }
    return Event::None;
  }
  if (!down_) return Event::None;
  down_ = false;
  const uint32_t held = nowMs - since_;
  return !fired_ && held >= BOOT_DEBOUNCE_MS && held < BOOT_SHORT_MAX_MS ? Event::Short : Event::None;
}
