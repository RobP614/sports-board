#pragma once
// When the address screen (screenAddress) is up. It never covers a celebration or the UPDATING screen: a request made
// then waits and gets its full time afterwards. Something that starts while it is up takes the screen, and its time
// runs on. Portable, header-only.
#include <stdint.h>

#include "config.h"

class AddressTimer {
 public:
  void press() {   // short BOOT press: show it, or close it when it is up or waiting
    if (state_ == State::Idle) ask(ADDRESS_PRESS_MS);
    else state_ = State::Idle;
  }
  void joined() { ask(ADDRESS_JOIN_MS); }   // the first join of a WiFi network
  // Every loop pass. `blocked`: something that must not be covered is on the panel. true = draw the address now.
  bool update(bool blocked, uint32_t nowMs) {
    if (state_ == State::Up && (uint32_t)(nowMs - start_) >= length_) state_ = State::Idle;
    if (state_ == State::Idle || blocked) return false;
    if (state_ == State::Waiting) {
      state_ = State::Up;
      start_ = nowMs;
    }
    return true;
  }

 private:
  enum class State : uint8_t { Idle, Waiting, Up };
  void ask(uint32_t length) {
    state_ = State::Waiting;
    length_ = length;
  }
  State state_ = State::Idle;
  uint32_t start_ = 0, length_ = 0;
};
