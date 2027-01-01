#include "own_sound.h"

#include <string.h>

static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint32_t crc32(const uint8_t *p, size_t n) {
  uint32_t c = 0xFFFFFFFF;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
  }
  return ~c;
}

bool ownSoundHeader(const uint8_t *p, size_t partitionSize, OwnSoundHeader &out) {
  out = OwnSoundHeader();
  if (memcmp(p, "SBSOUND1", 8) != 0) return false;
  char id[17] = "";
  memcpy(id, p + 8, 16);
  OwnSoundHeader h;
  h.team = teamById(id);
  h.samples = u32(p + 24);
  h.bytes = u32(p + 28);
  h.crc = u32(p + 32);
  if (!isHockey(h.team) || !h.samples || !h.bytes || h.bytes > OWN_SOUND_MAX) return false;
  if (h.samples / 2 + h.samples % 2 != h.bytes || partitionSize < OWN_SOUND_HEADER + h.bytes) return false;
  out = h;
  return true;
}

bool ownSoundClip(const uint8_t *p, const OwnSoundHeader &h, SoundClip &out) {
  if (crc32(p + OWN_SOUND_HEADER, h.bytes) != h.crc) return false;
  out = {"own", p + OWN_SOUND_HEADER, h.samples};
  return true;
}
