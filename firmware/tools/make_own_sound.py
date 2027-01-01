#!/usr/bin/env python3
"""A hockey goal sound of one board's own (SPEC 8.9, src/model/own_sound.h), for its `storage` partition.

    python3 firmware/tools/make_own_sound.py IN.wav TEAM OUT.bin [--times 2] [--gap 0.35]

IN.wav: 44.1 or 24 kHz, mono, 16-bit. Write OUT.bin to the storage partition over USB (partitions_32mb.csv: 0x1020000).
Recordings that are not free to share stay out of this repository. Standard library only.
"""
import argparse
import struct
import wave
import zlib

import gen_sounds as g

FADE_OUT = int(0.25 * g.RATE)
MAX_BYTES = 1024 * 1024   # OWN_SOUND_MAX


def main():
    a = argparse.ArgumentParser()
    a.add_argument("wav")
    a.add_argument("team")
    a.add_argument("out")
    a.add_argument("--times", type=int, default=1)
    a.add_argument("--gap", type=float, default=0.35)
    a = a.parse_args()
    with wave.open(a.wav, "rb") as w:
        rate = w.getframerate()
    pcm = list(g.read_wav(a.wav, rate))
    if rate != g.RATE:
        pcm = list(g.resample(pcm, rate))
    loud = [i for i, v in enumerate(pcm) if abs(v) > 330]   # -40 dB: silence around the sound goes
    pcm = pcm[loud[0]:loud[-1] + 1]
    n = len(pcm)
    for i in range(min(FADE_OUT, n)):
        pcm[n - 1 - i] = int(pcm[n - 1 - i] * i / FADE_OUT)
    pcm = (pcm + [0] * int(a.gap * g.RATE)) * (a.times - 1) + pcm
    pcm = g.prepare(pcm)
    data, decoded = g.encode(pcm)
    team = a.team.encode()
    assert len(team) < 16 and len(data) <= MAX_BYTES
    head = b"SBSOUND1" + team.ljust(16, b"\0") + struct.pack("<III", len(pcm), len(data), zlib.crc32(data))
    with open(a.out, "wb") as f:
        f.write(head.ljust(64, b"\0") + data)
    print("%s: %s, %.2f s, %d bytes, coding error %.1f dB below the sound"
          % (a.out, a.team, len(pcm) / g.RATE, 64 + len(data), g.snr_db(pcm, decoded)))


if __name__ == "__main__":
    main()
