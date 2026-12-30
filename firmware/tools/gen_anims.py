"""Generate the animations as compressed frame data:
  src/gen/anims_gen.h/.cpp         from tools/mockups/render.py (Bills) and hockey.py (Sabres / Amerks)
  src/gen/hockey_anims_gen.h/.cpp  goal and win for every hockey team in catalog/teams.json, behind hockeyAnim()

Run:  python firmware/tools/gen_anims.py   (needs Pillow; rerun after editing render.py, hockey.py or the catalog)

Per animation: a palette (<= 256 colors, 0xRRGGBB) and a list of frames {offset, duration ms, size}.
Frame data = RLE of palette indices in raster order (y*64+x): byte pairs (index, run) with run 1..255.
Identical frames share one data block. Decoder: src/render/anim.cpp.

The LAST frame of `touchdown`, `extra_point`, `two_point` (live screen with the new score) and `bills_win` (final screen) is NOT baked:
the firmware draws it from the current BillsState for the same duration (Anim.tail / Anim.tailMs).
The same holds for every hockey animation: goal_* ends on the live screen + scorer, win_* on the final screen,
drawn from the HockeyState (renderHockeyAnimTail).

The Bills part of the output (ANIM_TABLE) is written exactly as before the hockey animations existed; the hockey
animations follow it in HOCKEY_ANIM_TABLE (AnimId GoalSabres = ANIM_TABLE_COUNT, ...).

The other hockey teams are drawn by the same goal_anim / win_anim with a style taken from the catalog
(team_sheet.style). The Sabres and Amerks frames are not stored a second time: hockeyAnim() returns the four
animations of anims_gen for them. The other teams share one data block, in which a frame that is the same for
several teams (the data are palette indices, so this is common) is stored once.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
for tool in ("mockups", "catalog"):
    sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "tools", tool)))

import render as R  # noqa: E402
import hockey as HK  # noqa: E402
import gen_catalog as CAT  # noqa: E402
from team_sheet import style  # noqa: E402

OUT = os.path.normpath(os.path.join(HERE, "..", "src", "gen"))
W, H = R.W, R.H

# (c identifier, frames from render.py, tail kind: None | "Live" | "Final")
ANIMS = [
    ("touchdown", R.touchdown(), "Live"),
    ("field_goal", R.field_goal(), None),
    ("takeaway_int", R.takeaway(R.TAKEAWAY_KINDS["INT"]), None),
    ("takeaway_fumble", R.takeaway(R.TAKEAWAY_KINDS["FUMBLE"]), None),
    ("takeaway_generic", R.takeaway(R.TAKEAWAY_KINDS[None]), None),
    ("safety", R.safety(), None),
    ("bills_win", R.bills_win(), "Final"),
    ("extra_point", R.extra_point(), "Live"),
    ("two_point", R.two_point(), "Live"),
]

# Hockey, in AnimId order from GoalSabres on (same inputs as hockey.py __main__).
HOCKEY_ANIMS = [
    ("goal_sabres", HK.goal_anim(HK.SABRES), "HockeyGoal"),
    ("goal_amerks", HK.goal_anim(HK.AMERKS, "ROSEN", (3, 1), "HFD", HK.HFD), "HockeyGoal"),
    ("win_sabres", HK.win_anim(HK.SABRES), "HockeyWin"),
    ("win_amerks", HK.win_anim(HK.AMERKS), "HockeyWin"),
]
# The hand-tuned teams among them: catalog id -> (goal, win).
ORIGINAL_HOCKEY = {"nhl.buf": ("goal_sabres", "win_sabres"), "ahl.roc": ("goal_amerks", "win_amerks")}


def rle(indices):
    out = bytearray()
    i = 0
    n = len(indices)
    while i < n:
        v = indices[i]
        run = 1
        while i + run < n and indices[i + run] == v and run < 255:
            run += 1
        out += bytes((v, run))
        i += run
    return bytes(out)


def encode(name, frames, tail, blocks=None, offsets=None):
    """Palette, data and frame table of one animation. `blocks` and `offsets` (data -> offset) may be shared between
    animations, so that a frame they have in common is stored once."""
    if tail:
        frames = frames[:-1]          # dynamic last frame: drawn live
    palette, table = [], []
    blocks = bytearray() if blocks is None else blocks
    offsets = {} if offsets is None else offsets
    for cv, ms in frames:
        px = cv.img.convert("RGB")
        data = px.tobytes()
        idx = []
        for i in range(0, len(data), 3):
            c = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2]
            if c not in palette:
                palette.append(c)
            idx.append(palette.index(c))
        assert len(idx) == W * H
        blob = rle(idx)
        assert len(blob) < 65536
        if blob not in offsets:
            offsets[blob] = len(blocks)
            blocks += blob
        table.append((ms, offsets[blob], len(blob)))
    assert len(palette) <= 256, name
    return palette, bytes(blocks), table


def emit(anims, h, c, sizes):
    """Appends one animation per entry to the header / source lines. Returns the flash bytes used."""
    total = 0
    for name, frames, tail in anims:
        palette, blocks, table = encode(name, frames, tail)
        tail_ms = frames[-1][1] if tail else 0
        h.append(f"extern const Anim ANIM_{name};")
        c.append(f"static const uint32_t PAL_{name}[] = {{" + ",".join(f"0x{p:06X}" for p in palette) + "};")
        c.append(f"static const AnimFrame FRAMES_{name}[] = {{")
        for ms, off, size in table:
            c.append(f"  {{{off}, {ms}, {size}}},")
        c.append("};")
        c.append(f"static const uint8_t DATA_{name}[] = {{")
        for i in range(0, len(blocks), 32):
            c.append("  " + ",".join(str(b) for b in blocks[i:i + 32]) + ",")
        c.append("};")
        c.append(f"const Anim ANIM_{name} = {{\"{name}\", PAL_{name}, {len(palette)}, FRAMES_{name}, {len(table)}, "
                 f"DATA_{name}, {len(blocks)}, AnimTail::{tail or 'None'}, {tail_ms}}};")
        c.append("")
        meta = len(palette) * 4 + len(table) * 8   # palette + frame table (sizeof(AnimFrame) = 8)
        sizes.append((name, len(table), len(blocks), meta))
        total += len(blocks) + meta
    return total


def render_team_anims(teams):
    """(header, source, sizes) of hockey_anims_gen: the table behind hockeyAnim(), indexed like the catalog."""
    data, offsets = bytearray(), {}
    encoded, rows, checks = [], [], []
    for i, e in enumerate(teams):
        checks.append(f'static_assert((int)cat::Team::{CAT.cpp_name(e["id"])} == {i}, "catalog changed: run gen_anims.py");')
        if e["league"] not in ("nhl", "ahl"):
            rows.append(("nullptr", "nullptr", e["id"]))
            continue
        if e["id"] in ORIGINAL_HOCKEY:
            rows.append(tuple(f"&ANIM_{n}" for n in ORIGINAL_HOCKEY[e["id"]]) + (e["id"],))
            continue
        t = style(e)
        names = []
        for kind, frames, tail in (("goal", HK.goal_anim(t), "HockeyGoal"), ("win", HK.win_anim(t), "HockeyWin")):
            name = f"{kind}_{e['id'].replace('.', '_')}"
            palette, _, table = encode(name, frames, tail, data, offsets)
            encoded.append((name, palette, table, tail, frames[-1][1]))
            names.append(f"&ANIM_{name}")
        rows.append(tuple(names) + (e["id"],))

    banner = "// GENERATED by firmware/tools/gen_anims.py from tools/mockups/hockey.py and catalog/teams.json -- do not edit."
    h = [banner, "#pragma once", '#include "../render/anim.h"', '#include "catalog_gen.h"', "",
         "// The goal or win animation of a hockey team; nullptr for a team of another league and for Team::None.",
         "const Anim *hockeyAnim(cat::Team t, bool win);"]
    c = [banner, '#include "hockey_anims_gen.h"', '#include "anims_gen.h"', ""] + checks
    c.append(f'static_assert(cat::TEAM_COUNT == {len(teams)}, "catalog changed: run gen_anims.py");')
    c += ["", "// Frame data of all the animations below (RLE, see render/anim.h).",
          "static const uint8_t DATA_teams[] = {"]
    for i in range(0, len(data), 64):
        c.append(",".join(str(b) for b in data[i:i + 64]) + ",")
    c += ["};", ""]
    for name, palette, table, tail, tail_ms in encoded:
        c.append(f"static const uint32_t PAL_{name}[] = {{" + ",".join(f"0x{p:06X}" for p in palette) + "};")
        c.append(f"static const AnimFrame FRAMES_{name}[] = {{" +
                 ",".join(f"{{{off},{ms},{size}}}" for ms, off, size in table) + "};")
        c.append(f'static const Anim ANIM_{name} = {{"{name}", PAL_{name}, {len(palette)}, FRAMES_{name}, {len(table)}, '
                 f"DATA_teams, sizeof DATA_teams, AnimTail::{tail}, {tail_ms}}};")
    c += ["", "// {goal, win}, in catalog order.", "static const Anim *const TEAM_ANIMS[cat::TEAM_COUNT][2] = {"]
    c += [f"    {{{goal}, {win}}},  // {team_id}" for goal, win, team_id in rows]
    c += ["};", "",
          "const Anim *hockeyAnim(cat::Team t, bool win) {",
          "  return (int)t < cat::TEAM_COUNT ? TEAM_ANIMS[(int)t][win] : nullptr;",
          "}"]
    meta = sum(len(palette) * 4 + len(table) * 8 for _, palette, table, _, _ in encoded)
    return "\n".join(h) + "\n", "\n".join(c) + "\n", (len(encoded), len(data), meta)


def main():
    h = ["// GENERATED by firmware/tools/gen_anims.py from tools/mockups/render.py and hockey.py -- do not edit.",
         "#pragma once", '#include "../render/anim.h"', ""]
    c = ["// GENERATED by firmware/tools/gen_anims.py from tools/mockups/render.py and hockey.py -- do not edit.",
         '#include "anims_gen.h"', ""]
    sizes = []
    total = emit(ANIMS, h, c, sizes)
    h.append("")
    h.append("// All animations, in AnimId order (src/model/event_player.h).")
    h.append("extern const Anim *const ANIM_TABLE[];")
    h.append(f"constexpr int ANIM_TABLE_COUNT = {len(ANIMS)};")
    c.append("const Anim *const ANIM_TABLE[] = {" + ", ".join(f"&ANIM_{n}" for n, _, _ in ANIMS) + "};")
    # ---- hockey (tools/mockups/hockey.py), appended so the Bills part above stays byte-identical
    for n, _, tail in HOCKEY_ANIMS:
        assert tail, n                # every hockey animation ends on a dynamic screen
    h.append("")
    h.append("// Hockey animations from tools/mockups/hockey.py, in AnimId order from AnimId::GoalSabres.")
    c.append("")
    c.append("// ---- hockey: generated from tools/mockups/hockey.py")
    total += emit(HOCKEY_ANIMS, h, c, sizes)
    h.append("extern const Anim *const HOCKEY_ANIM_TABLE[];")
    h.append(f"constexpr int HOCKEY_ANIM_TABLE_COUNT = {len(HOCKEY_ANIMS)};")
    c.append("const Anim *const HOCKEY_ANIM_TABLE[] = {" + ", ".join(f"&ANIM_{n}" for n, _, _ in HOCKEY_ANIMS) + "};")
    open(os.path.join(OUT, "anims_gen.h"), "w").write("\n".join(h) + "\n")
    open(os.path.join(OUT, "anims_gen.cpp"), "w").write("\n".join(c) + "\n")
    for name, nf, d, m in sizes:
        print(f"{name:18s} {nf:3d} frames  data {d:6d} B  palette+table {m:5d} B")
    teams = CAT.load(CAT.CATALOG)
    CAT.validate(teams)
    header, source, (count, data_size, meta) = render_team_anims(teams)
    open(os.path.join(OUT, "hockey_anims_gen.h"), "w").write(header)
    open(os.path.join(OUT, "hockey_anims_gen.cpp"), "w").write(source)
    print(f"{count} more team animations: shared data {data_size} B, palette+table {meta} B, "
          f"source {len(source)} characters")
    print(f"total {total + data_size + meta} bytes (flash) -> wrote {OUT}")


if __name__ == "__main__":
    main()
