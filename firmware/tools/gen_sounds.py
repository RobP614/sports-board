#!/usr/bin/env python3
"""The speaker sounds: assets/sounds/*.wav (24 kHz mono 16-bit) as IMA ADPCM in the app image.

Writes src/gen/sounds_gen.{h,cpp} (4 bits per sample, about 290 KB in flash) and test/gen/sound_cases.h (what the native
tests compare the firmware's decoder with). Each sound gets a gentle 150 Hz high-pass first: the speaker is tiny, and bass
it cannot play only makes it rattle. The generated files are committed; run this by hand after changing a WAV.
Standard library only.

    python3 firmware/tools/gen_sounds.py                  # assets/sounds -> generated files
    python3 firmware/tools/gen_sounds.py --check          # exit 1 if they are missing or stale
    python3 firmware/tools/gen_sounds.py --import DIR     # first resample DIR's 44.1 kHz cuts into assets/sounds
"""
import array
import math
import operator
import os
import sys
import wave
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.normpath(os.path.join(HERE, ".."))
ASSETS = os.path.normpath(os.path.join(FIRMWARE, "..", "assets", "sounds"))
OUT_H = os.path.join(FIRMWARE, "src", "gen", "sounds_gen.h")
OUT_CPP = os.path.join(FIRMWARE, "src", "gen", "sounds_gen.cpp")
OUT_TEST = os.path.join(FIRMWARE, "test", "gen", "sound_cases.h")

RATE = 24000
HIGHPASS_HZ = 150.0
PEAK_MAX = 0.94          # of full scale after the high-pass: room for the coding error and the 48 kHz interpolation
EDGE = RATE // 200       # 5 ms to and from silence
TAIL = 64                # samples of silence at the end, so a clip ends at 0
TEST_EVERY = 101         # the tests get every 101st sample of what was encoded

# Asset name, in the order of Sound (src/model/sound_policy.h) after None; and the cut it is imported from.
SOUNDS = [
    ("touchdown", "touchdown"),
    ("field-goal", "field-goal"),
    ("hockey-goal", "hockey-goal-short"),
    ("win", "win"),
]

STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
         118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
         1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
         6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
         32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]


def clamp16(v):
    return max(-32768, min(32767, v))


def read_wav(path, rate):
    with wave.open(path, "rb") as w:
        if (w.getframerate(), w.getnchannels(), w.getsampwidth()) != (rate, 1, 2):
            sys.exit("gen_sounds: %s is not %d Hz mono 16-bit" % (path, rate))
        pcm = array.array("h")
        pcm.frombytes(w.readframes(w.getnframes()))
    if sys.byteorder == "big":
        pcm.byteswap()
    return pcm


def write_wav(path, pcm):
    out = array.array("h", pcm)
    if sys.byteorder == "big":
        out.byteswap()
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(out.tobytes())


def bessel_i0(x):
    total = term = 1.0
    k = 1
    while term > total * 1e-12:
        term *= (x / (2 * k)) ** 2
        total += term
        k += 1
    return total


def resample(pcm, rate):
    """Polyphase windowed-sinc low-pass (Kaiser, flat to about 10 kHz, over 70 dB down from 12 kHz) and rate change."""
    g = math.gcd(rate, RATE)
    up, down = RATE // g, rate // g
    cutoff = 11000.0 / rate                        # cycles per input sample, the middle of the transition band
    half = int(math.ceil(5.0 / (2000.0 / rate) / 2)) + 1
    beta = 7.5
    phases = []
    for p in range(up):
        frac = p / up
        taps = []
        for k in range(-half + 1, half + 1):
            t = k - frac
            x = 2 * cutoff * t
            sinc = 1.0 if x == 0 else math.sin(math.pi * x) / (math.pi * x)
            r = t / half
            taps.append(2 * cutoff * sinc * (bessel_i0(beta * math.sqrt(1 - r * r)) / bessel_i0(beta) if abs(r) < 1 else 0.0))
        gain = sum(taps)
        phases.append([c / gain for c in taps])
    padded = [0] * half + list(pcm) + [0] * (half + 1)
    out = []
    for n in range(len(pcm) * up // down):
        base, phase = divmod(n * down, up)
        seg = padded[base + 1:base + 1 + 2 * half]  # input samples base-half+1 .. base+half
        out.append(clamp16(int(round(sum(map(operator.mul, phases[phase], seg))))))
    return out


def prepare(pcm):
    """High-pass (second-order Butterworth), level, edges to silence."""
    w0 = 2 * math.pi * HIGHPASS_HZ / RATE
    alpha, cos = math.sin(w0) / math.sqrt(2), math.cos(w0)
    a0 = 1 + alpha
    b0, b1 = (1 + cos) / 2 / a0, -(1 + cos) / a0
    a1, a2 = -2 * cos / a0, (1 - alpha) / a0
    x1 = x2 = y1 = y2 = 0.0
    out = []
    for x in pcm:
        y = b0 * (x + x2) + b1 * x1 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, x, y1, y
        out.append(y)
    gain = min(1.0, PEAK_MAX * 32768 / max(abs(y) for y in out))
    n = len(out)
    for i in range(EDGE):
        out[i] *= i / EDGE
        out[n - 1 - i] *= i / EDGE
    return [clamp16(int(round(y * gain))) for y in out] + [0] * TAIL


def step(pred, index, nibble):
    """One IMA ADPCM step, exactly as model/sound_stream.cpp does it."""
    s = STEPS[index]
    diff = s >> 3
    if nibble & 4:
        diff += s
    if nibble & 2:
        diff += s >> 1
    if nibble & 1:
        diff += s >> 2
    pred = clamp16(pred - diff if nibble & 8 else pred + diff)
    return pred, max(0, min(88, index + INDEX[nibble & 7]))


def encode(pcm):
    """Two samples per byte, the first in the low half. Returns the bytes and what a decoder makes of them."""
    pred = index = 0
    data, decoded = bytearray(), array.array("h")
    for i, x in enumerate(pcm):
        d, s = x - pred, STEPS[index]
        nibble = 8 if d < 0 else 0
        d = abs(d)
        for bit, part in ((4, s), (2, s >> 1), (1, s >> 2)):
            if d >= part:
                nibble |= bit
                d -= part
        pred, index = step(pred, index, nibble)
        decoded.append(pred)
        if i & 1:
            data[-1] |= nibble << 4
        else:
            data.append(nibble)
    return bytes(data), decoded


def crc(pcm):
    return zlib.crc32(b"".join(int(v & 0xFFFF).to_bytes(2, "little") for v in pcm))


def snr_db(want, got):
    signal = sum(float(x) * x for x in want)
    noise = sum(float(x - y) ** 2 for x, y in zip(want, got)) or 1.0
    return 10 * math.log10(signal / noise)


HEADER = """#pragma once
// GENERATED by tools/gen_sounds.py from assets/sounds/ -- do not edit.
// The speaker sounds: IMA ADPCM, mono, two samples per byte (low half first), starting from predictor 0 and index 0.
#include <stdint.h>

struct SoundClip {
  const char *name;
  const uint8_t *adpcm;
  uint32_t samples;   // at SOUND_CLIP_RATE
};

constexpr uint32_t SOUND_CLIP_RATE = %d;
constexpr int SOUND_CLIP_COUNT = %d;
extern const SoundClip SOUND_CLIPS[SOUND_CLIP_COUNT];   // in the order of Sound (model/sound_policy.h), without None
""" % (RATE, len(SOUNDS))


def number_rows(values, per_line):
    return ["  " + ",".join(str(v) for v in values[i:i + per_line]) + "," for i in range(0, len(values), per_line)]


def build():
    cpp = ["// GENERATED by tools/gen_sounds.py from assets/sounds/ -- do not edit.", '#include "sounds_gen.h"', ""]
    test = ["#pragma once", "// GENERATED by tools/gen_sounds.py -- do not edit.",
            "// Per sound: the checksum of what it decodes to (little-endian 16-bit), and every SOUND_CASE_EVERY-th sample of what was",
            "// encoded.", "#include <stdint.h>", "", "constexpr int SOUND_CASE_EVERY = %d;" % TEST_EVERY, ""]
    rows, cases, total = [], [], 0
    for i, (name, _) in enumerate(SOUNDS):
        pcm = prepare(read_wav(os.path.join(ASSETS, name + ".wav"), RATE))
        data, decoded = encode(pcm)
        total += len(data)
        cpp += ["// %s: %.2f s" % (name, len(pcm) / RATE), "static const uint8_t S%d[] = {" % i]
        cpp += number_rows(data, 32) + ["};"]
        rows.append('    {"%s", S%d, %d},' % (name, i, len(pcm)))
        picks = pcm[::TEST_EVERY]
        test += ["static const int16_t SOUND_CASE_%d[] = {" % i] + number_rows(picks, 20) + ["};"]
        cases.append("    {%d, 0x%08xu, SOUND_CASE_%d, %d}," % (len(pcm), crc(decoded), i, len(picks)))
        print("gen_sounds: %-12s %5.2f s, %6d bytes, peak %.2f, coding error %.1f dB below the sound"
              % (name, len(pcm) / RATE, len(data), max(map(abs, decoded)) / 32768, snr_db(pcm, decoded)))
    cpp += ["", "const SoundClip SOUND_CLIPS[SOUND_CLIP_COUNT] = {"] + rows + ["};", ""]
    test += ["", "struct SoundCase {", "  uint32_t samples, crc;", "  const int16_t *source;", "  int count;", "};",
             "static const SoundCase SOUND_CASES[] = {"] + cases + ["};", ""]
    print("gen_sounds: %d bytes in all" % total)
    return {OUT_H: HEADER, OUT_CPP: "\n".join(cpp), OUT_TEST: "\n".join(test)}


def main():
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "--import":
        os.makedirs(ASSETS, exist_ok=True)
        for name, cut in SOUNDS:
            write_wav(os.path.join(ASSETS, name + ".wav"), resample(read_wav(os.path.join(args[1], cut + ".wav"), 44100), 44100))
    elif args not in ([], ["--check"]):
        sys.exit(__doc__)
    stale = []
    for path, text in build().items():
        if os.path.exists(path):
            with open(path) as f:
                if f.read() == text:
                    continue
        stale.append(os.path.relpath(path, FIRMWARE))
        if args != ["--check"]:
            with open(path, "w") as f:
                f.write(text)
    if args == ["--check"] and stale:
        sys.exit("gen_sounds: STALE: %s (run tools/gen_sounds.py)" % ", ".join(stale))
    print("gen_sounds: %s" % ("wrote " + ", ".join(stale) if stale else "up to date"))


if __name__ == "__main__":
    main()
