"""DRAFT hockey / multi-team mockups for the Sports Board design proposal (not final art).
Reuses the Bills board's render.py helpers (copied next to this file). Output: <repo>/assets/mockups/{raw,led,sheet.png} (paths set in render.py)
Run: python3 -B tools/mockups/hockey.py && python3 -B tools/mockups/check_bold.py
"""
import render as R
from render import (Canvas, ctext, rtext, tw, group, dim, confetti, firework, title_bar,
                    BLK, BLUE, RED, WHT, YEL, AMB, GRY, DGRY, GRN, HEADER_DIM, W, H)
from font_big import B8, B12

# ---- proposed team colors (LED-tuned, to be confirmed on the panel) ----
SGOLD = (255, 180, 0)       # Sabres gold (lettering, piping, stripes): warmer than YELLOW 255,205,0
SNAVY = (0, 45, 200)        # Sabres bar base (drawn at 35% -> 0,16,70): deeper than Bills BLUE 0,72,235
ARED = RED                  # Amerks bar base / lettering
ABLUE = BLUE                # Amerks blue accents
SEA = (0x99, 0xD9, 0xD9)    # sample NHL opponent (Kraken ice blue)
HFD = (30, 90, 200)         # sample AHL opponent (Wolf Pack blue)
BEL = (200, 16, 46)         # sample AHL opponent (Belleville red)

SABRES = dict(abbr="BUF", word="SABRES", bar=SNAVY, text=SGOLD, pipe=[(28, SGOLD)],
              a=SGOLD, b=BLUE, stripes=[BLUE, SGOLD])
AMERKS = dict(abbr="ROC", word="AMERKS", bar=ARED, text=WHT, pipe=[(25, WHT), (28, ABLUE)],
              a=RED, b=WHT, stripes=[RED, WHT, BLUE])


# ---- hockey live pieces ----
def hk_header(cv, t, opp, opp_bg, opp_dim=HEADER_DIM):
    cv.rect(0, 0, 31, 9, dim(t["bar"], HEADER_DIM))
    cv.rect(32, 0, 63, 9, R.opp_dim(opp_bg, opp_dim))
    cv.text(t["abbr"], 2, 1, t["text"], B8)
    for x, c in t["pipe"]:                       # 2-px vertical piping, full height of the bar
        cv.rect(x, 0, x + 1, 9, c)
    cv.text(opp, 34, 1, WHT, B8)


def hk_scores(cv, us, opp, c_us=WHT, c_opp=WHT):
    ctext(cv, str(us), 11, c_us, B12, 1, 16)
    ctext(cv, str(opp), 11, c_opp, B12, 1, 48)


def hk_live(t, opp="SEA", opp_bg=SEA, us=3, them=2, per="2ND", clock="8:42", line="clock", alt="", alt_col=WHT, pp=None,
            sog=None):
    """line="sog": each team's shots (B8 WHT) centred under its score column (x16 us, x48 opp), GRY "SOG" centred on x32."""
    cv = Canvas()
    hk_header(cv, t, opp, opp_bg)
    hk_scores(cv, us, them)
    if t is AMERKS and line == "alt" and amerks_period_fits_between(us, them, per):
        ctext(cv, per, 13, YEL, B8, 1, 32)   # Amerks: the period stays between the scores while an alternate takes the bottom row
    if pp == "us":
        cv.rect(0, 11, 1, 22, YEL)
    elif pp == "opp":
        cv.rect(62, 11, 63, 22, RED)
    if line == "clock":
        cv.text(per, 1, 24, YEL, B8)
        rtext(cv, clock, 62, 24, WHT, B8)
    elif line == "sog":
        ctext(cv, str(sog[0]), 24, WHT, B8, 1, 16)
        ctext(cv, "SOG", 24, GRY, B8)
        ctext(cv, str(sog[1]), 24, WHT, B8, 1, 48)
    else:
        ctext(cv, alt, 24, alt_col, B8)
    return cv


def amerks_period_fits_between(us, them, per):
    """True when the period (B8, centred x32) keeps a gap of at least 2 blank columns to both B12 scores (centred x16 / x48)."""
    pw = tw(per, B8)
    p0, p1 = 32 - pw // 2, 32 - pw // 2 + pw - 1
    lw, rw = tw(str(us), B12), tw(str(them), B12)
    l1 = 16 - lw // 2 + lw - 1
    r0 = 48 - rw // 2
    return p0 - l1 - 1 >= 2 and r0 - p1 - 1 >= 2


def hk_live_amerks(opp="HFD", opp_bg=HFD, us=2, them=1, per="3RD", sog=None):
    """Amerks live (Rob 2026-12-11): the period B8 YEL between the scores (centred x32, y13: centred on the B12 rows y11-22),
    the shots on the bottom row as hk_live(line="sog") (blank when sog is None). If a score is wide enough to come within 1 px of the
    period, the period moves back to the bottom row at x1 and the shots go away."""
    cv = Canvas()
    hk_header(cv, AMERKS, opp, opp_bg)
    hk_scores(cv, us, them)
    if amerks_period_fits_between(us, them, per):
        ctext(cv, per, 13, YEL, B8, 1, 32)
        if sog:
            ctext(cv, str(sog[0]), 24, WHT, B8, 1, 16)
            ctext(cv, "SOG", 24, GRY, B8)
            ctext(cv, str(sog[1]), 24, WHT, B8, 1, 48)
    else:
        cv.text(per, 1, 24, YEL, B8)
    return cv


def hk_intermission(t, clock=None, per="1ST"):
    cv = Canvas()
    hk_header(cv, t, "SEA", SEA)
    hk_scores(cv, 1, 0)
    if clock:
        cv.text("INT", 1, 24, YEL, B8)
        rtext(cv, clock, 62, 24, WHT, B8)
    else:
        ctext(cv, "END " + per, 24, YEL, B8)
    return cv


def hk_shootout(t):
    cv = Canvas()
    hk_header(cv, t, "SEA", SEA)
    hk_scores(cv, 2, 2)
    x = 32 - tw("SO 1-0") // 2
    x = cv.text("SO ", x, 24, YEL, B8)
    cv.text("1-0", x, 24, WHT, B8)
    return cv


def hk_final(t, us, them, line, col, opp="SEA", opp_bg=SEA):
    win = us > them
    cv = Canvas()
    hk_header(cv, t, opp, opp_bg, 0.105 if win else HEADER_DIM)   # Bills WIN_OPP_DIM: 0.30 x 0.35
    hk_scores(cv, us, them, WHT if win else GRY, GRY if win else WHT)
    ctext(cv, line, 24, col, B8)
    return cv


# ---- idle cards ----
def hk_next_header(cv, t, opp, away, opp_bg):
    cv.rect(0, 0, 20, 9, dim(t["bar"], HEADER_DIM))
    cv.rect(21, 0, 63, 9, R.opp_dim(opp_bg, HEADER_DIM))
    cv.text(t["abbr"], 2, 1, t["text"], B8)
    ctext(cv, ("AT " if away else "VS ") + opp, 1, WHT, B8, 1, 42)


def hk_next(t, opp, away, opp_bg, days=None, hms=None, line="SAT 12/6", col=WHT):
    cv = Canvas()
    hk_next_header(cv, t, opp, away, opp_bg)
    if days:
        group(cv, [(str(days), B12, YEL, 0), ("DAY" if days == 1 else "DAYS", B8, YEL, 3)], 22)
    else:
        group(cv, [(hms, B12, YEL, 0)], 22)
    ctext(cv, line, 24, col, B8)
    return cv


def at_game(t, opp, opp_bg, away=False):
    cv = Canvas()
    hk_next_header(cv, t, opp, away, opp_bg)
    ctext(cv, "AWAY GAME" if away else "HOME GAME", 12, WHT, B8)
    ctext(cv, "UNDERWAY", 22, YEL, B8)
    return cv


def clock_card(go_col, word, word_col, divider, hour=7, minute=42, pm=True):
    cv = Canvas()
    s = "GO " + word
    x0 = W // 2 - tw(s) // 2
    cv.text("GO", x0, 3, go_col)
    cv.text(word, x0 + tw("GO ") + 1, 3, word_col)
    for x_a, x_b, c in divider:
        cv.rect(x_a, 13, x_b, 14, c)
    group(cv, [(f"{hour}:{minute:02d}", B12, WHT, 0), ("PM" if pm else "AM", B8, YEL, 3)], 29)
    return cv


def clock_none(hour=7, minute=42, pm=True):
    """The clock card of a board without teams."""
    cv = Canvas()
    ctext(cv, "SPORTS", 0, YEL, B8)
    ctext(cv, "BOARD", 9, WHT, B8)
    group(cv, [(f"{hour}:{minute:02d}", B12, WHT, 0), ("PM" if pm else "AM", B8, YEL, 3)], 31)
    return cv


def hk_summary(t, scope, goals, sog=None, opp="SEA", opp_bg=SEA):
    """Intermission period summary (SPEC 5.2): a two-team table on black.
    Header y1: scope (1ST/2ND/3RD/OT or GAME) YEL at x2; column heads GRY B8, G right-aligned to x40, SOG to x62.
    Rows y11-20 (us) / y22-31 (opponent): the 35% team bar x0-20 with the abbreviation centred on it (x2 for 3 letters) in
    the live header's lettering (ours: team text colour; theirs: WHT), numbers WHT right-aligned under their heads.
    goals / sog are (us, opp) or None when unknown: a lone known column collapses to x62 with its full name
    (GOALS, or SOG), so there is never a blank column and never a 0 for missing data."""
    cv = Canvas()
    cols = [c for c in (("G", "GOALS", goals), ("SOG", "SOG", sog)) if c[2] is not None]
    xs = [40, 62] if len(cols) == 2 else [62]
    cv.text(scope, 2, 1, YEL, B8)
    for (short, full, _), x in zip(cols, xs):
        rtext(cv, short if len(cols) == 2 else full, x, 1, GRY, B8)
    rows = [(11, dim(t["bar"], HEADER_DIM), t["abbr"], t["text"]), (22, R.opp_dim(opp_bg, HEADER_DIM), opp, WHT)]
    for i, (y, bar, abbr, col) in enumerate(rows):
        cv.rect(0, y, 20, y + 9, bar)
        cv.text(abbr, max(0, (21 - tw(abbr)) // 2), y + 1, col, B8)
        for (_, _, vals), x in zip(cols, xs):
            rtext(cv, str(vals[i]), x, y + 1, WHT, B8)
    return cv


def rows_card(rows):
    """Three B8 rows (y2, y12, y22): team word left (x1, team color), value right-aligned (x62)."""
    cv = Canvas()
    for i, (word, wc, val, vc) in enumerate(rows):
        y = 2 + i * 10
        cv.text(word, 1, y, wc, B8)
        rtext(cv, val, 62, y, vc, B8)
    return cv


# ---- animations (key frames) ----
def stripes(cols, phase, w=4):
    cv = Canvas()
    for y in range(H):
        for x in range(W):
            cv.set(x, y, cols[((x + y + phase) // w) % len(cols)])
    return cv


def tconfetti(cv, t, n, seed):
    import random
    rnd = random.Random(seed)
    cols = t["stripes"] + [WHT]
    placed = 0
    for _ in range(800):
        if placed >= n:
            break
        x, y = rnd.randrange(0, W - 1), rnd.randrange(0, H - 1)
        free = all(cv.px[xx, yy] == BLK for yy in range(max(0, y - 4), min(H, y + 6)) for xx in range(max(0, x - 4), min(W, x + 6)))
        if free:
            cv.dot(x, y, rnd.choice(cols))
            placed += 1


def goal_anim(t, scorer="THOMPSON", score=(4, 2), opp="SEA", opp_bg=SEA):
    frames = []
    for i in range(8):                               # team-color barber pole
        frames.append((stripes(t["stripes"], i * 2), 70))
    for i in range(8):                               # goal lamp: red / black flash
        lamp = i % 2 == 0
        cv = Canvas(RED if lamp else BLK)
        ctext(cv, "GOAL!", 8, WHT if lamp else t["a"], B8, 2)
        frames.append((cv, 110))
    for i in range(12):                              # TEAM / GOAL!
        cv = Canvas()
        a, b = (t["a"], t["b"]) if (i // 2) % 2 == 0 else (t["b"], t["a"])
        ctext(cv, t["word"], 2, a, B8)
        ctext(cv, "GOAL!", 13, b, B8, 2)
        tconfetti(cv, t, 6, i)
        frames.append((cv, 130))
    tail = hk_live(t, opp, opp_bg, score[0], score[1], line="alt", alt=scorer, alt_col=t["text"])
    frames.append((tail, 3000))
    return frames


def win_anim(t):
    frames = []
    bursts = [(12, 9, t["a"]), (50, 10, t["b"]), (32, 22, YEL), (10, 24, t["b"]), (54, 23, t["a"])]
    for i in range(12):
        cv = Canvas()
        for j, (cx, cy, col) in enumerate(bursts):
            r = i - j * 2
            if 0 < r < 9:
                firework(cv, cx, cy, r, col)
        frames.append((cv, 80))
    for i in range(12):
        cv = Canvas()
        a, b = (t["a"], t["b"]) if i % 2 == 0 else (t["b"], t["a"])
        ctext(cv, t["word"], 2, a, B8)
        ctext(cv, "WIN!", 13, b, B8, 2)
        tconfetti(cv, t, 6, 200 + i)
        frames.append((cv, 130))
    frames.append((hk_final(t, 4, 2, "W 15-9-3", GRN), 2000))
    return frames


def sys_two_line(a, b, ca=BLUE, cb=WHT, bar=None):
    cv = Canvas()
    if bar:
        title_bar(cv, bar)
        ctext(cv, a, 12, ca, B8)
        ctext(cv, b, 22, cb, B8)
    else:
        ctext(cv, a, 4, ca, B8)
        cv.rect(0, 15, 20, 16, BLUE)
        cv.rect(21, 15, 42, 16, SGOLD)
        cv.rect(43, 15, 63, 16, RED)
        ctext(cv, b, 20, cb, B8)
    return cv


def sys_address(ip):
    """Short BOOT press: where to find the settings page. The address splits after its second dot."""
    cv = Canvas()
    title_bar(cv, "SETUP AT")
    if ip:
        a, b, c = ip.split(".", 2)
        ctext(cv, f"{a}.{b}.", 12, YEL, B8)
        ctext(cv, c, 22, YEL, B8)
    else:
        ctext(cv, "NO WIFI", 17, YEL, B8)
    return cv


def _band(cv, oy, t_bar, abbr, text, pipe, opp_bg, dots=False):
    cv.rect(0, oy, 31, oy + 9, dim(t_bar, HEADER_DIM))
    cv.rect(32, oy, 63, oy + 9, R.opp_dim(opp_bg, HEADER_DIM))
    cv.text(abbr, 2, oy + 1, text, B8)
    for x, c in pipe:
        cv.rect(x, oy, x + 1, oy + 9, c)
    cv.text("SEA", 34, oy + 1, WHT, B8)
    if dots:                                     # timeouts as in bills_live_ref (2 left / 3 left)
        for i in range(3):
            cv.dot(23 + i * 3, oy + 4, YEL if i < 2 else R.DBLUE)
            cv.dot(55 + i * 3, oy + 4, YEL)


def cmp_headers():
    """Three header bands for the on-panel team-color check: Bills / Sabres / Amerks."""
    cv = Canvas()
    _band(cv, 0, BLUE, "BUF", WHT, [], R.OPP, dots=True)
    _band(cv, 11, SNAVY, "BUF", SGOLD, SABRES["pipe"], SEA)
    _band(cv, 22, ARED, "ROC", WHT, AMERKS["pipe"], SEA)
    return cv


def cmp_golds():
    """Left: GOLD lettering in three candidate golds; right: candidate bar fills."""
    cv = Canvas()
    for y, c in ((1, YEL), (12, SGOLD), (23, AMB)):
        cv.text("GOLD", 2, y, c, B8)
    cv.rect(32, 0, 63, 9, dim(BLUE, HEADER_DIM))
    cv.rect(32, 11, 63, 20, dim(SNAVY, HEADER_DIM))
    cv.rect(32, 22, 63, 31, SNAVY)
    return cv


if __name__ == "__main__":
    stills = [
        ("hk_live_sabres", hk_live(SABRES)),
        ("hk_live_amerks", hk_live_amerks(us=2, them=1, per="3RD", sog=(24, 17))),   # period between the scores, shots on the bottom row
        ("hk_live_amerks_worst", hk_live_amerks(us=2, them=1, per="2ND", sog=(38, 41))),
        ("hk_live_amerks_2digit", hk_live_amerks(us=10, them=2, per="3RD", sog=(24, 17))),   # collision: period back to the bottom row
        ("bills_live_ref", R.live()),
        ("cmp_headers", cmp_headers()),
        ("cmp_golds", cmp_golds()),
        ("hk_pp_us_clock", hk_live(SABRES, pp="us")),
        ("hk_pp_us_alt", hk_live(SABRES, pp="us", line="alt", alt="PP 1:32", alt_col=YEL)),
        ("hk_pk_alt", hk_live(AMERKS, "HFD", HFD, 2, 1, pp="opp", line="alt", alt="PK 0:48", alt_col=RED)),
        ("hk_pp_amerks_alt", hk_live(AMERKS, "HFD", HFD, 2, 1, "3RD", pp="us", line="alt", alt="POWER PLAY", alt_col=YEL)),
        ("hk_pp_noclock", hk_live(SABRES, pp="us", line="alt", alt="POWER PLAY", alt_col=YEL)),
        ("hk_sog", hk_live(SABRES, line="sog", sog=(25, 19))),
        ("hk_int_end", hk_intermission(SABRES)),
        ("hk_int_clock", hk_intermission(SABRES, "12:45")),
        ("hk_sum_period", hk_summary(SABRES, "2ND", (1, 0), (12, 8))),
        ("hk_sum_game", hk_summary(SABRES, "GAME", (2, 1), (25, 19))),
        ("hk_sum_period_goals", hk_summary(SABRES, "2ND", (1, 0))),
        ("hk_sum_game_roc", hk_summary(AMERKS, "GAME", (2, 1), (24, 17), "HFD", HFD)),
        ("hk_shootout", hk_shootout(SABRES)),
        ("hk_ot", hk_live_amerks(us=2, them=2, per="OT", sog=(31, 29))),
        ("hk_scorer", hk_live(SABRES, us=4, line="alt", alt="THOMPSON", alt_col=SGOLD)),
        ("hk_scorer_long", hk_live(SABRES, us=4, line="alt", alt="SAMUELSSON", alt_col=SGOLD)),
        ("hk_opp_goal", hk_live(SABRES, them=3, line="alt", alt="SEA GOAL", alt_col=GRY)),
        ("hk_final_a", hk_final(SABRES, 4, 3, "FINAL OT", WHT)),
        ("hk_final_w", hk_final(SABRES, 4, 3, "W 15-9-3", GRN)),
        ("hk_final_l", hk_final(AMERKS, 1, 4, "L 12-7-3", GRY, "HFD", HFD)),
        ("hk_final_otl", hk_final(SABRES, 2, 3, "OTL 14-10-4", AMB)),
        ("hk_next_sabres", hk_next(SABRES, "SEA", True, SEA, days=1, line="SUN 12/6")),
        ("hk_next_sabres_worst", hk_next(SABRES, "MTL", True, (175, 30, 45), days=12, line="WED 12/16")),
        ("hk_next_amerks_away", hk_next(AMERKS, "HFD", True, HFD, days=6, line="AWAY")),
        ("hk_next_amerks_home", hk_next(AMERKS, "BEL", False, BEL, hms="3:22:10", line="HOME")),
        ("hk_gameday_sabres", hk_next(SABRES, "SEA", True, SEA, hms="5:14:09", line="GAME DAY", col=YEL)),
        ("roc_at_game", at_game(AMERKS, "BEL", BEL)),
        ("roc_away_nofeed", at_game(AMERKS, "HFD", HFD, True)),
        ("clock_sabres", clock_card(SGOLD, "SABRES", BLUE, [(0, 31, BLUE), (32, 63, SGOLD)])),
        ("clock_amerks", clock_card(WHT, "AMERKS", RED, [(0, 20, RED), (21, 42, WHT), (43, 63, BLUE)])),
        ("clock_none", clock_none()),
        ("clock_bills_ref", R.offseason()),
        ("card_lineup", rows_card([("AMERKS", RED, "7:05", YEL), ("SABRES", SGOLD, "SUN", WHT), ("BILLS", BLUE, "SUN", WHT)])),
        ("card_scores", rows_card([("AMERKS", RED, "2-1", WHT), ("BILLS", BLUE, "21-17", WHT), ("SABRES", SGOLD, "3-2", GRN)])),
        ("sys_wifi", sys_two_line("SPORTS-", "BOARD", YEL, YEL, "JOIN WIFI")),
        ("sys_safe", sys_two_line("SPORTS", "BOARD", WHT, WHT)),
        ("sys_address", sys_address("10.0.0.7")),
        ("sys_address_long", sys_address("192.168.100.100")),
        ("sys_address_nowifi", sys_address(None)),
    ]
    for n, cv in stills:
        R.save_still(n, cv)
    anims = [("goal_sabres", goal_anim(SABRES)), ("goal_amerks", goal_anim(AMERKS, "ROSEN", (3, 1), "HFD", HFD)),
             ("win_sabres", win_anim(SABRES)), ("win_amerks", win_anim(AMERKS))]
    for n, fr in anims:
        R.save_anim(n, fr)
    keys = {"goal_sabres": [2, 8, 9, 16, 18, 28], "goal_amerks": [2, 9, 16, 18, 28], "win_sabres": [6, 14], "win_amerks": [15]}
    R.make_sheet(stills, anims, keys)
    print("done", len(stills), "stills")
