#!/usr/bin/env python3
"""Validate catalog/teams.json and generate relay/src/gen/catalog.ts from it.

Usage: python3 tools/catalog/gen_catalog.py [--check]
--check writes nothing and fails when the generated file is missing or out of date.

Plain python3, no packages: text widths come from the glyphs of the panel fonts themselves (tools/mockups/font_big.py),
with the same rule as render.tw (glyph widths plus 1 px between glyphs)."""
import json
import math
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
CATALOG = os.path.join(ROOT, "catalog", "teams.json")
OUTPUT = os.path.join(ROOT, "relay", "src", "gen", "catalog.ts")

sys.path.insert(0, os.path.join(ROOT, "tools", "mockups"))
from font_big import B8  # noqa: E402

HEADER_DIM = 0.35        # header bars are drawn at 35% (SPEC 6)
GO_MAX_PX = 62           # "GO <short>" on the clock card
ABBR_MAX_PX = 20         # header abbreviation
MIN_CONTRAST = 4.5       # WCAG ratio, lettering against its dimmed bar
MIN_LUMA = 45            # celebration colors
MIN_DISTANCE = 90        # RGB distance between the two celebration colors

COMMON_KEYS = ("id", "league", "name", "abbr", "short", "bar", "text", "a", "b", "stripes")
CODE_KEYS = {"nhl": ("nhl", "espn"), "nfl": ("espnId", "espn"), "ahl": ("ht",)}
HEX = re.compile(r"[0-9A-F]{6}")

# Team ids allowed to break a color rule (contrast, luma, distance), each with the reason. None needed today.
COLOR_EXEMPT = {}


class CatalogError(Exception):
    pass


def text_width(s):
    return sum(len(B8[ch][0]) + 1 for ch in s.upper()) - 1


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def luma(c):
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]


def relative_luminance(c):
    def lin(v):
        v /= 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2])


def contrast(c1, c2):
    hi, lo = sorted((relative_luminance(c1), relative_luminance(c2)), reverse=True)
    return (hi + 0.05) / (lo + 0.05)


def dimmed(c):
    return tuple(int(round(v * HEADER_DIM)) for v in c)


def is_hex(v):
    return isinstance(v, str) and HEX.fullmatch(v) is not None


def team_errors(team):
    """Problems with one entry, as short reasons."""
    league = team.get("league")
    if league not in CODE_KEYS:
        return [f"unknown league {league!r}"]
    keys = COMMON_KEYS + CODE_KEYS[league]
    missing = [k for k in keys if not team.get(k)]
    if missing:
        return [f"missing {k}" for k in missing]

    errors = []
    for k in keys:
        if k != "stripes" and not isinstance(team[k], str):
            errors.append(f"{k} must be a string")
    if errors:
        return errors
    if not team["id"].startswith(league + "."):
        errors.append(f"id must start with '{league}.'")

    for k in ("bar", "text", "a", "b"):
        if not is_hex(team[k]):
            errors.append(f"bad hex in {k}: {team[k]!r}")
    stripes = team["stripes"]
    if not isinstance(stripes, list) or not all(is_hex(c) for c in stripes):
        errors.append(f"bad hex in stripes: {stripes!r}")
    pipe = team.get("pipe", [])
    pipe_ok = isinstance(pipe, list) and all(
        isinstance(p, list) and len(p) == 2 and isinstance(p[0], int) and is_hex(p[1]) for p in pipe)
    if not pipe_ok:
        errors.append(f"bad hex or shape in pipe: {pipe!r}")

    unknown = sorted({ch for ch in (team["abbr"] + team["short"]).upper() if ch not in B8})
    if unknown:
        errors.append(f"characters the panel font lacks: {''.join(unknown)!r}")
        return errors
    go = text_width("GO " + team["short"]) + 1
    if go > GO_MAX_PX:
        errors.append(f"'GO {team['short']}' is {go} px, limit {GO_MAX_PX}")
    abbr = text_width(team["abbr"])
    if abbr > ABBR_MAX_PX:
        errors.append(f"abbr '{team['abbr']}' is {abbr} px, limit {ABBR_MAX_PX}")
    if pipe_ok:
        # live header: our bar is x0-31, the abbreviation starts at x2; each pipe is 2 px wide
        first = 2 + abbr + 1
        for x, _ in pipe:
            if not first <= x <= 30:
                errors.append(f"pipe at x{x} overlaps the abbreviation or leaves the bar (allowed x{first}-30)")

    if errors or team["id"] in COLOR_EXEMPT:
        return errors
    bar, text, a, b = (rgb(team[k]) for k in ("bar", "text", "a", "b"))
    ratio = contrast(text, dimmed(bar))
    if ratio < MIN_CONTRAST:
        errors.append(f"text on bar contrast {ratio:.2f}, needs {MIN_CONTRAST}")
    for k, c in (("a", a), ("b", b)):
        if luma(c) < MIN_LUMA:
            errors.append(f"{k} is too dark (luma {luma(c):.0f}, needs {MIN_LUMA})")
    distance = math.dist(a, b)
    if distance < MIN_DISTANCE:
        errors.append(f"a and b are too close (distance {distance:.0f}, needs {MIN_DISTANCE})")
    return errors


def validate(teams):
    """Raise CatalogError listing every problem as '<team id>: <reason>'."""
    if not isinstance(teams, list) or not all(isinstance(t, dict) for t in teams):
        raise CatalogError("catalog must be a list of team objects")
    errors, seen = [], set()
    for i, team in enumerate(teams):
        name = team.get("id") or f"entry {i}"
        if team.get("id") in seen:
            errors.append(f"{name}: id repeats")
        seen.add(team.get("id"))
        errors += [f"{name}: {e}" for e in team_errors(team)]
    if errors:
        raise CatalogError("\n".join(errors))


def render(teams):
    lines = [
        "// GENERATED by tools/catalog/gen_catalog.py from catalog/teams.json -- do not edit.",
        "",
        "export type CatalogTeam =",
        '  | { readonly id: string; readonly league: "nhl"; readonly abbr: string; readonly nhl: string; readonly espn: string }',
        '  | { readonly id: string; readonly league: "nfl"; readonly abbr: string; readonly espnId: string; readonly espn: string }',
        '  | { readonly id: string; readonly league: "ahl"; readonly abbr: string; readonly ht: string };',
        "",
        "export const CATALOG: readonly CatalogTeam[] = [",
    ]
    for team in teams:
        keys = ("id", "league", "abbr") + CODE_KEYS[team["league"]]
        lines.append("  { " + ", ".join(f"{k}: {json.dumps(team[k])}" for k in keys) + " },")
    lines += [
        "];",
        "",
        "// A Map, so that ids such as \"__proto__\" or \"constructor\" are simply unknown.",
        "const BY_ID = new Map<string, CatalogTeam>(CATALOG.map((t) => [t.id, t]));",
        "",
        "export function teamById(id: string): CatalogTeam | undefined {",
        "  return BY_ID.get(id);",
        "}",
        "",
    ]
    return "\n".join(lines)


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def main(argv, catalog=CATALOG, output=OUTPUT):
    if argv not in ([], ["--check"]):
        print("usage: gen_catalog.py [--check]", file=sys.stderr)
        return 2
    try:
        teams = load(catalog)
        validate(teams)
    except (OSError, ValueError, CatalogError) as e:
        print(f"catalog error:\n{e}", file=sys.stderr)
        return 1
    text = render(teams)
    if argv:
        try:
            with open(output, encoding="utf-8") as f:
                current = f.read()
        except OSError:
            current = None
        if current != text:
            print(f"{output} is out of date: run python3 tools/catalog/gen_catalog.py", file=sys.stderr)
            return 1
        print(f"OK: {len(teams)} teams, generated file is current")
        return 0
    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, "w", encoding="utf-8") as f:
        f.write(text)
    print(f"wrote {output} ({len(teams)} teams)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
