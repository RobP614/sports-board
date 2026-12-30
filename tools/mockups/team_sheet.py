"""Color sheet for the team catalog: every team in catalog/teams.json on LED dots, drawn with the real hockey.py /
render.py functions.
Output: assets/mockups/teams/teams_<n>.png (name + live screen, next game, clock card, celebration) and headers.png
(all live headers side by side, for comparing neighbours). Also runs check_bold on every frame drawn.
Run: python3 -B tools/mockups/team_sheet.py
"""
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

import check_bold
import hockey as H
import render as R
from font_big import B8, B12

CATALOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "catalog", "teams.json")
OUT = os.path.join(R.OUT, "teams")
PER_PAGE = 7
CELL = 6                  # sheet pixels per LED on the team pages
HEADER_CELL = 8           # same on the header page
BG, INK, SOFT = (18, 18, 20), (235, 235, 235), (150, 150, 155)


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def style(e):
    """Catalog entry -> the team dict hockey.py draws with."""
    return dict(abbr=e["abbr"], word=e["short"], bar=rgb(e["bar"]), text=rgb(e["text"]),
                pipe=[(x, rgb(c)) for x, c in e.get("pipe", [])], a=rgb(e["a"]), b=rgb(e["b"]),
                stripes=[rgb(c) for c in e["stripes"]])


def check_originals(by_id):
    """The hand-tuned teams must be in the catalog exactly as the mockups have them."""
    assert style(by_id["nhl.buf"]) == H.SABRES, "catalog nhl.buf differs from hockey.SABRES"
    assert style(by_id["ahl.roc"]) == H.AMERKS, "catalog ahl.roc differs from hockey.AMERKS"
    bills = style(by_id["nfl.buf"])
    assert (bills["bar"], bills["text"], bills["a"], bills["b"]) == (R.BLUE, R.WHT, R.RED, R.BLUE)


def opponent(e):
    """The fixed opponent: Seattle, and Buffalo (navy) for Seattle itself."""
    return ("BUF", H.SNAVY) if e["id"] == "nhl.sea" else ("SEA", H.SEA)


def next_card(t, opp, opp_bg, days, line):
    """hk_next, except that an abbreviation wider than 17 px gets a wider team bar (ending at 2 + width + 1) and the
    opponent label centres in what is left."""
    cv = H.hk_next(t, opp, True, opp_bg, days=days, line=line)
    bar_end = 2 + R.tw(t["abbr"]) + 1
    if bar_end <= 20:
        return cv
    cv.rect(0, 0, 63, 9, R.BLK)
    cv.rect(0, 0, bar_end, 9, R.dim(t["bar"], R.HEADER_DIM))
    cv.rect(bar_end + 1, 0, 63, 9, R.opp_dim(opp_bg, R.HEADER_DIM))
    cv.text(t["abbr"], 2, 1, t["text"], B8)
    label = "AT " + opp
    if R.tw(label) > 63 - bar_end - 2:
        label = opp
    R.ctext(cv, label, 1, R.WHT, B8, 1, (bar_end + 1 + 63) // 2)
    return cv


def clock(e, t):
    """Sabres and Amerks: their hand-made cards. Every other team: GO in colour a, the name in colour b, and a
    divider split evenly into the stripe colours."""
    if e["id"] == "nfl.buf":
        return R.offseason()
    if e["id"] == "nhl.buf":
        return H.clock_card(H.SGOLD, "SABRES", R.BLUE, [(0, 31, R.BLUE), (32, 63, H.SGOLD)])
    if e["id"] == "ahl.roc":
        return H.clock_card(R.WHT, "AMERKS", R.RED, [(0, 20, R.RED), (21, 42, R.WHT), (43, 63, R.BLUE)])
    n = len(t["stripes"])
    edges = [round(i * R.W / n) for i in range(n + 1)]
    return H.clock_card(t["a"], t["word"], t["b"], [(edges[i], edges[i + 1] - 1, c) for i, c in enumerate(t["stripes"])])


def screens(e):
    """(live, next game, clock card, celebration) for one team."""
    t = style(e)
    if e["id"] == "nfl.buf":     # the Bills keep their own screens
        upcoming = R.next_game(days=2, day="SAT 1/9")
        return R.live(), upcoming, clock(e, t), R.touchdown()[10][0]
    opp, opp_bg = opponent(e)
    if e["id"] == "ahl.roc":
        live = H.hk_live_amerks(opp, opp_bg, us=3, them=2, per="2ND", sog=(24, 17))
        t = H.AMERKS
    else:
        live = H.hk_live(t, opp, opp_bg)
    # frame 16 of the goal animation: the first TEAM / GOAL! frame
    return live, next_card(t, opp, opp_bg, 2, "SAT 1/9"), clock(e, t), H.goal_anim(t, opp=opp, opp_bg=opp_bg)[16][0]


def leds(img, cell):
    """Round LED dots, drawn at twice the size and scaled down for smooth edges."""
    s = cell * 2
    big = Image.new("RGB", (img.width * s, img.height * s), (4, 4, 4))
    d = ImageDraw.Draw(big)
    px = img.load()
    for y in range(img.height):
        for x in range(img.width):
            c = px[x, y] if px[x, y] != R.BLK else (20, 20, 22)
            d.ellipse([x * s + 1, y * s + 1, x * s + s - 2, y * s + s - 2], fill=c)
    return big.resize((img.width * cell, img.height * cell), Image.LANCZOS)


def font(size):
    return ImageFont.load_default(size=size)


def team_page(teams, number, total):
    label_w, pad, head = 290, 14, 80
    fw, fh = R.W * CELL, R.H * CELL
    sheet = Image.new("RGB", (label_w + 4 * (fw + pad) + pad, head + len(teams) * (fh + pad) + pad), BG)
    d = ImageDraw.Draw(sheet)
    d.text((pad, 12), f"Team colors, page {number} of {total}", fill=INK, font=font(30))
    for i, title in enumerate(("LIVE GAME", "NEXT GAME", "CLOCK", "THEY SCORE")):
        d.text((label_w + i * (fw + pad), 50), title, fill=SOFT, font=font(20))
    for row, (e, frames) in enumerate(teams):
        y = head + row * (fh + pad)
        city, _, last = e["name"].rpartition(" ")
        for two in ("Maple Leafs", "Red Wings", "Blue Jackets", "Golden Knights"):
            if e["name"].endswith(two):
                city, last = e["name"][:-len(two) - 1], two
        d.text((pad, y + 40), city, fill=INK, font=font(28))
        d.text((pad, y + 74), last, fill=INK, font=font(28))
        d.text((pad, y + 122), f'on the board: {e["short"]}', fill=SOFT, font=font(20))
        for i, cv in enumerate(frames):
            sheet.paste(leds(cv.img, CELL), (label_w + i * (fw + pad), y))
    return sheet


def header_page(teams):
    label_w, pad, head = 250, 12, 60
    fw, fh = R.W * HEADER_CELL, 10 * HEADER_CELL
    rows = (len(teams) + 1) // 2
    sheet = Image.new("RGB", (2 * (label_w + fw + pad) + pad, head + rows * (fh + pad) + pad), BG)
    d = ImageDraw.Draw(sheet)
    d.text((pad, 14), f"All {len(teams)} live game headers (our team is on the left)", fill=INK, font=font(30))
    for i, (e, frames) in enumerate(teams):
        x = pad + (i // rows) * (label_w + fw + pad)
        y = head + (i % rows) * (fh + pad)
        d.text((x, y + fh // 2), e["name"], fill=INK, font=font(21), anchor="lm")
        sheet.paste(leds(frames[0].img.crop((0, 0, R.W, 10)), HEADER_CELL), (x + label_w, y))
    return sheet


def main():
    with open(CATALOG, encoding="utf-8") as f:
        catalog = json.load(f)
    check_originals({e["id"]: e for e in catalog})
    drawn = [(e, screens(e)) for e in catalog]

    bad = 0
    for e, frames in drawn:
        for name, cv in zip(("live", "next", "clock", "goal"), frames):
            for x, y, why in check_bold.check_frame(cv.img):
                bad += 1
                print(f"BOLD FAIL {e['id']} {name} at x={x},y={y}: {why}")

    os.makedirs(OUT, exist_ok=True)
    pages = [drawn[i:i + PER_PAGE] for i in range(0, len(drawn), PER_PAGE)]
    for i, page in enumerate(pages, 1):
        team_page(page, i, len(pages)).save(f"{OUT}/teams_{i}.png", optimize=True)
    header_page(drawn).save(f"{OUT}/headers.png", optimize=True)
    print(f"wrote {len(pages)} team pages and headers.png to {os.path.normpath(OUT)}; "
          f"check_bold: {len(drawn) * 4} frames, {bad} violations")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
