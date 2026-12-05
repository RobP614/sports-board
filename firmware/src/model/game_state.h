#pragma once
// Game phase shared by the Bills and hockey blocks.
#include <stdint.h>

enum class GameState : uint8_t { None, Pre, In, Post };
