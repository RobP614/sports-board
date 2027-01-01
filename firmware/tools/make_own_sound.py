#!/usr/bin/env python3
"""A board's own goal or touchdown sounds (SPEC 8.9, src/model/own_sound.h), for its `storage` partition.

    python3 firmware/tools/make_own_sound.py OUT.bin TEAM=IN.wav[,times=2][,gap=0.35][,level=-12] ...

The kind follows from the team: nfl.* = touchdown, others = hockey goal; at most one of each. IN.wav: 44.1 or 24 kHz, mono,
16-bit. level = loudness of the loudest second in dB of full scale (peaks are rounded off); without it the level stays.
Write OUT.bin to the storage partition over USB (partitions_32mb.csv: 0x1020000); it replaces everything there.
Recordings that are not free to share stay out of this repository. Standard library only.
"""
import itertools
import math
import struct
import sys
import wave
import zlib

import gen_sounds as g

FADE_OUT = int(0.25 * g.RATE)
MAX_BYTES = 1024 * 1024   # OWN_SOUND_MAX


def leveled(pcm, db):
    total = [0] + list(itertools.accumulate(float(v) * v for v in pcm))
    n = min(g.RATE, len(pcm))
    loudest = math.sqrt(max(b - a for a, b in zip(total, total[n:])) / n) / 32768
    gain, knee = 10 ** (db / 20) / loudest / 32768, 0.7
    out = []
    for v in pcm:
        x = abs(v * gain)
        if x > knee:                                 # soft limit, never past 0.94
            x = knee + 0.24 * math.tanh((x - knee) / 0.24)
        out.append(int(math.copysign(x * 32768, v)))
    return out


def record(spec):
    team, _, rest = spec.partition("=")
    path, *opts = rest.split(",")
    o = dict(x.split("=") for x in opts)
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
    pcm = list(g.read_wav(path, rate))
    if rate != g.RATE:
        pcm = list(g.resample(pcm, rate))
    loud = [i for i, v in enumerate(pcm) if abs(v) > 330]   # -40 dB: silence around the sound goes
    pcm = pcm[loud[0]:loud[-1] + 1]
    if "level" in o:
        pcm = leveled(pcm, float(o["level"]))
    n = len(pcm)
    for i in range(min(FADE_OUT, n)):
        pcm[n - 1 - i] = int(pcm[n - 1 - i] * i / FADE_OUT)
    pcm = (pcm + [0] * int(float(o.get("gap", 0.35)) * g.RATE)) * (int(o.get("times", 1)) - 1) + pcm
    pcm = g.prepare(pcm)
    data, decoded = g.encode(pcm)
    kind = 1 if team.startswith("nfl.") else 0
    assert len(team) < 16 and len(data) <= MAX_BYTES
    head = b"SBSOUND1" + team.encode().ljust(16, b"\0") + struct.pack("<IIIB", len(pcm), len(data), zlib.crc32(data), kind)
    print("%s %s: %.2f s, peak %.2f, coding error %.1f dB below the sound" % (
        team, "touchdown" if kind else "goal", len(pcm) / g.RATE, max(map(abs, decoded)) / 32768, g.snr_db(pcm, decoded)))
    return head.ljust(64, b"\0") + data


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    image = b""
    for spec in sys.argv[2:]:
        image += b"\xff" * (-len(image) % 4096) + record(spec)
    with open(sys.argv[1], "wb") as f:
        f.write(image + b"\xff" * (4096 - len(image) % 4096 + 4096))   # and an empty place that ends the list
    print("%s: %d bytes" % (sys.argv[1], len(image)))


if __name__ == "__main__":
    main()
