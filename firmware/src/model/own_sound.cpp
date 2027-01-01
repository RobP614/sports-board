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

bool ownSoundHeader(const uint8_t *p, size_t room, OwnSoundHeader &out) {
  out = OwnSoundHeader();
  if (room < OWN_SOUND_HEADER || memcmp(p, "SBSOUND1", 8) != 0 || p[36] >= OWN_KINDS) return false;
  char id[17] = "";
  memcpy(id, p + 8, 16);
  OwnSoundHeader h;
  h.team = teamById(id);
  h.kind = (OwnKind)p[36];
  h.samples = u32(p + 24);
  h.bytes = u32(p + 28);
  h.crc = u32(p + 32);
  if (!(h.kind == OwnKind::Goal ? isHockey(h.team) : isLeague(h.team, League::Nfl))) return false;
  if (!h.samples || h.bytes > OWN_SOUND_MAX || h.samples / 2 + h.samples % 2 != h.bytes) return false;
  if (room - OWN_SOUND_HEADER < h.bytes) return false;
  out = h;
  return true;
}

bool ownSoundClip(const uint8_t *p, const OwnSoundHeader &h, SoundClip &out) {
  if (crc32(p + OWN_SOUND_HEADER, h.bytes) != h.crc) return false;
  out = {"own", p + OWN_SOUND_HEADER, h.samples};
  return true;
}

size_t ownSoundStep(const OwnSoundHeader &h) {
  return (OWN_SOUND_HEADER + h.bytes + OWN_SOUND_ALIGN - 1) / OWN_SOUND_ALIGN * OWN_SOUND_ALIGN;
}
