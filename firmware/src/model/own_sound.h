#pragma once
// Sounds of the board's own, each for one team: a hockey goal or a football touchdown. They are kept in the `storage`
// partition and not in the app image: put there over USB (tools/make_own_sound.py), left alone by updates. Portable:
// src/sound.cpp reads the flash.
//
// Records one after the other from the start of the partition, each on a 4 KB boundary, little-endian: 64 bytes of header,
// then IMA ADPCM like SOUND_CLIPS. The first place without a good header ends the list.
//   0 "SBSOUND1"   8 team id, NUL-padded (16 bytes)   24 samples   28 data bytes   32 CRC-32 of the data   36 kind   37.. zero
#include <stddef.h>
#include <stdint.h>

#include "../gen/sounds_gen.h"
#include "team_map.h"

constexpr size_t OWN_SOUND_HEADER = 64;
constexpr size_t OWN_SOUND_ALIGN = 4096;
constexpr uint32_t OWN_SOUND_MAX = 1024UL * 1024;   // data bytes of one: 87 s

enum class OwnKind : uint8_t { Goal, Touchdown };
constexpr int OWN_KINDS = 2;   // a board has at most one of each (the first)

struct OwnSoundHeader {
  Team team = Team::None;
  OwnKind kind = OwnKind::Goal;
  uint32_t samples = 0, bytes = 0, crc = 0;
};

// `room` = what is left of the partition from `p`. False: nothing there (erased flash), not a team this version knows with
// a sport that fits the kind, or sizes that do not fit.
bool ownSoundHeader(const uint8_t *p, size_t room, OwnSoundHeader &out);
// The clip behind a good header, if its data is intact. `p` = the start of the header.
bool ownSoundClip(const uint8_t *p, const OwnSoundHeader &h, SoundClip &out);
// From one record to the place of the next.
size_t ownSoundStep(const OwnSoundHeader &h);
