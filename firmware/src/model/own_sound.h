#pragma once
// A hockey goal sound of the board's own, for one team, kept in the `storage` partition and not in the app image: put there
// over USB (tools/make_own_sound.py), left alone by updates. Portable: src/sound.cpp reads the flash.
//
// Layout, little-endian: 64 bytes of header, then IMA ADPCM like SOUND_CLIPS.
//   0 "SBSOUND1"   8 team id, NUL-padded (16 bytes)   24 samples   28 data bytes   32 CRC-32 of the data   36.. zero
#include <stddef.h>
#include <stdint.h>

#include "../gen/sounds_gen.h"
#include "team_map.h"

constexpr size_t OWN_SOUND_HEADER = 64;
constexpr uint32_t OWN_SOUND_MAX = 1024UL * 1024;   // data bytes: 87 s

struct OwnSoundHeader {
  Team team = Team::None;
  uint32_t samples = 0, bytes = 0, crc = 0;
};

// False: nothing there (erased flash), not a hockey team this version knows, or sizes that do not fit.
bool ownSoundHeader(const uint8_t *p, size_t partitionSize, OwnSoundHeader &out);
// The clip behind a good header, if its data is intact. `p` = the start of the header.
bool ownSoundClip(const uint8_t *p, const OwnSoundHeader &h, SoundClip &out);
