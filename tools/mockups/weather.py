"""Weather and sky cards (SPEC 5.5): weather now, the next 3 days, sun and moon, and weather alerts, between games.
Raw 64x32 frames go to assets/mockups/raw/ (10x previews to led/). The icons are the source of the firmware's table
(firmware/tools/gen_icons.py) and firmware/tools/gen_expected.py checks the board against these frames.
Ported from the sister project's weather screens, with this board's fonts and colors.
Run: python3 -B tools/mockups/weather.py && python3 -B tools/mockups/check_bold.py
"""
import math

from render import Canvas, ctext, dim, group, rtext, tw, save_still, AMB, DGRY, RED, WHT, GRY, YEL
from font_big import B8, B12, B16

TEAL = (0, 170, 200)
MOON = (230, 230, 200)
NAVY = (10, 30, 90)      # header bar of the sun and moon pages

# ---- 14x10 pictograms, every lit shape >= 2 px. Y sun, W cloud, G grey cloud, T rain, M moon. ----
ICOL = {'Y': YEL, 'W': WHT, 'G': GRY, 'T': TEAL, 'M': MOON}
ICON_W, ICON_H = 14, 10
_CLOUD6 = [".......CCCC...",
           "...CC.CCCCCC..",
           "..CCCCCCCCCCC.",
           ".CCCCCCCCCCCCC",
           "CCCCCCCCCCCCCC",
           ".CCCCCCCCCCCC."]


def _cl(c):
    return [r.replace('C', c) for r in _CLOUD6]


ICONS = {
    'clear': ["......YY......",
              "..YY..YY..YY..",
              "..YY......YY..",
              ".....YYYY.....",
              "YY..YYYYYY..YY",
              "YY..YYYYYY..YY",
              ".....YYYY.....",
              "..YY......YY..",
              "..YY..YY..YY..",
              "......YY......"],
    'partly': [".....YY.......",
               ".YY..YY..YY...",
               ".YY......YY...",
               "....YYYY......",
               "YY.YYYYYY.....",
               "YY.YYYYY.WWWW.",
               "....WW.WWWWWW.",
               "...WWWWWWWWWWW",
               "..WWWWWWWWWWWW",
               "...WWWWWWWWWW."],
    'cloudy': ["..............", ".............."] + _cl('W') + ["..............", ".............."],
    'fog': ["..............",
            "..GGGGGGGGGG..",
            "..GGGGGGGGGG..",
            "..............",
            "GGGGGGGGGGGG..",
            "GGGGGGGGGGGG..",
            "..............",
            "..GGGGGGGGGGGG",
            "..GGGGGGGGGGGG",
            ".............."],
    'drizzle': _cl('G') + ["..............",
                           "..TT....TT....",
                           "..TT....TT....",
                           ".............."],
    'rain': _cl('G') + ["..............",
                        "..TT..TT..TT..",
                        ".TT..TT..TT...",
                        "TT..TT..TT...."],
    'snow': _cl('G') + ["..............",
                        ".WW.....WW....",
                        ".WW..WW.WW....",
                        ".....WW......."],
    'thunder': _cl('G')[:5] + [".GGGGG.YYY.GG.",
                               "......YYY.....",
                               ".....YYYYYY...",
                               "........YYY...",
                               ".......YY....."],
    'clear_night': [".....MMMM.....",
                    "...MMMM.......",
                    "..MMMM........",
                    "..MMM.........",
                    "..MMM.........",
                    "..MMM.........",
                    "..MMMM........",
                    "...MMMM...MM..",
                    "....MMMMMMM...",
                    "......MMMM...."],
    'partly_night': ["...MMM........",
                     ".MMMM.........",
                     ".MMM..........",
                     ".MMM..........",
                     ".MMMM....MM...",
                     "..MMMMMM.WWWW.",
                     "....WW.WWWWWW.",
                     "...WWWWWWWWWWW",
                     "..WWWWWWWWWWWW",
                     "...WWWWWWWWWW."],
}
ICON_KINDS = ['clear', 'partly', 'cloudy', 'fog', 'drizzle', 'rain', 'snow', 'thunder', 'clear_night', 'partly_night']


def icon(cv, kind, x, y, scale=1):
    for gy, row in enumerate(ICONS[kind]):
        for gx, ch in enumerate(row):
            if ch != '.':
                cv.rect(x + gx * scale, y + gy * scale, x + gx * scale + scale - 1, y + gy * scale + scale - 1, ICOL[ch])


# ---- weather now ----
FEELS_MIN_DIFF = 3      # feels-like shown when at least this far from the temperature
TEXT_W = 62
WIND_GAP = 3            # between "WIND", the speed and "MPH": with this font's space the line is 65 px


def wind_line(wind):
    """Text, or the words of the full line (drawn with WIND_GAP between them)."""
    if wind is None:
        return "WIND --"
    words = ["WIND", str(wind), "MPH"]
    wide = sum(tw(w) for w in words) + WIND_GAP * 2
    return words if wide <= TEXT_W else f"WIND {wind}"


def second_line(temp, feels, humid):
    """Page 2's bottom line, None when there is nothing to say (page 1 stays)."""
    if feels is not None and abs(feels - temp) >= FEELS_MIN_DIFF:
        return f"FEELS {feels}"
    return None if humid is None else f"HUMID {humid}%"


def weather_now(kind, temp, line):
    """Icon at 2x; the temperature in B16 (B12 when wider than 23 px); degree and F in grey when they fit."""
    cv = Canvas()
    icon(cv, kind, 1, 1, 2)
    s = str(temp)
    big = tw(s, B16, spacing=2) <= 23
    font, sp = (B16, 2) if big else (B12, 1)
    wt = tw(s, font, spacing=sp) + 2 + 2 + 1 + 5
    with_unit = wt <= 34
    if not with_unit:
        wt = tw(s, font, spacing=sp)
    x = cv.text(s, 30 + (34 - wt) // 2, 2, WHT, font, spacing=sp)
    if with_unit:
        cv.text("*F", x, 2, GRY)
    if isinstance(line, list):
        group(cv, [(w, B8, WHT, WIND_GAP if i else 0) for i, w in enumerate(line)], 30)
    else:
        ctext(cv, line, 23, WHT)
    return cv


# ---- the next 3 days ----
FC_ICON_X, FC_HI_R, FC_LO_R = 22, 48, 62


def forecast(days):
    """One row per day: day (grey), icon, high (white, right edge x48), low (teal, right edge x62). A wide low ("-12")
    pushes the high left; a high that then comes too close to the icon drops the row's icon."""
    cv = Canvas()
    for i, (dow, hi, lo, kind, _) in enumerate(days):
        y = 1 + i * 11
        hi, lo = ("--" if hi is None else str(hi)), ("--" if lo is None else str(lo))
        hi_r = min(FC_HI_R, FC_LO_R + 1 - tw(lo) - 3)
        cv.text(dow, 1, y, GRY)
        if hi_r + 1 - tw(hi) >= FC_ICON_X + ICON_W + 1:
            icon(cv, kind, FC_ICON_X, y - 1)
        rtext(cv, hi, hi_r, y, WHT)
        rtext(cv, lo, FC_LO_R, y, TEAL)
    return cv


def chances(days):
    """Page 2: the rain icon (snow on a snow day) and the chance of precipitation, "--" when unknown."""
    cv = Canvas()
    for i, (dow, _, _, kind, pop) in enumerate(days):
        y = 1 + i * 11
        cv.text(dow, 1, y, GRY)
        icon(cv, 'snow' if kind == 'snow' else 'rain', FC_ICON_X, y - 1)
        rtext(cv, "--" if pop is None else f"{pop}%", FC_LO_R, y, WHT)
    return cv


# ---- sun and moon ----
SKY_VALUE_R = 62
MOON_X, MOON_Y, MOON_D = 3, 12, 18


def sun(rise, set_):
    """Navy bar SUN, then RISE and SET with the time at the right; a time that would touch its label loses the space and
    the M ("10:46 PM" -> "10:46P")."""
    cv = Canvas()
    cv.rect(0, 0, 63, 9, NAVY)
    ctext(cv, "SUN", 1, YEL)
    for y, label, color, value in ((12, "RISE", YEL, rise), (23, "SET", AMB, set_)):
        cv.text(label, 1, y, color)
        if SKY_VALUE_R + 1 - tw(value) < 1 + tw(label) + 1:
            value = value.replace(" AM", "A").replace(" PM", "P")
        rtext(cv, value, SKY_VALUE_R, y, WHT)
    return cv


def moon_disc(cv, x, y, d, pct, waxing):
    """d x d, lit on the right while it grows (as seen from the north), the unlit part dark grey. Under 4 % nothing is
    lit, over 97 % everything; a crescent is never thinner than 2 px."""
    r = d / 2
    k = 1 - 2 * (pct / 100)
    for j in range(d):
        yy = j + 0.5 - r
        hw = math.sqrt(max(0.0, r * r - yy * yy))
        edge = min(k * hw, hw - 2)
        for i in range(d):
            xx = i + 0.5 - r
            if abs(xx) > hw + 0.15:
                continue
            lit = pct > 3 and (pct > 97 or (xx if waxing else -xx) > edge)
            cv.set(x + i, y + j, MOON if lit else DGRY)


def moon(pct, waxing=True):
    """Navy bar MOON, the disc, the percentage and WAXING / WANING; at 100 % and 0 % one word, FULL or NEW."""
    cv = Canvas()
    cv.rect(0, 0, 63, 9, NAVY)
    ctext(cv, "MOON", 1, MOON)
    moon_disc(cv, MOON_X, MOON_Y, MOON_D, pct, waxing)
    if pct in (0, 100):
        word = "FULL" if pct else "NEW"
        cv.text(word, 24 + (39 - tw(word)) // 2, 17, WHT)
        return cv
    s = f"{pct}%"
    cv.text(s, 26 + (36 - tw(s)) // 2, 12, WHT)
    word = "WAXING" if waxing else "WANING"
    cv.text(word, 24 + (39 - tw(word)) // 2, 23, GRY)
    return cv


# ---- weather alerts ----
ALERT_ROW_W = 58        # between the rails
# Every word of the National Weather Service's event names wider than that, and its short form.
NWS_SHORT = {"THUNDERSTORM": "T-STORM", "TEMPERATURE": "TEMP", "CONDITIONS": "CONDX", "ADMINISTRATIVE": "ADMIN",
             "ENFORCEMENT": "ENFORCE", "RADIOLOGICAL": "RADIATION", "STAGNATION": "STAGNANT", "EARTHQUAKE": "QUAKE",
             "EVACUATION": "EVACUATE", "HYDROLOGIC": "HYDRO", "DEPRESSION": "DEPRESSN", "STATEMENT": "STATEMNT"}


def event_rows(event):
    """At most three rows of words. A word that is still too wide is cut. Of more than three rows the first two and the
    last, which has WARNING / WATCH / ADVISORY, stay."""
    rows = []
    for word in event.upper().split():
        word = NWS_SHORT.get(word, word)
        while tw(word) > ALERT_ROW_W:
            word = word[:-1]
        if rows and tw(rows[-1] + " " + word) <= ALERT_ROW_W:
            rows[-1] += " " + word
        else:
            rows.append(word)
    return rows if len(rows) <= 3 else rows[:2] + [rows[-1]]


def _rails(lines, colors, rail):
    cv = Canvas()
    cv.rect(0, 0, 1, 31, rail)
    cv.rect(62, 0, 63, 31, rail)
    y0 = 1 + (3 - len(lines)) * 5
    for i, line in enumerate(lines):
        ctext(cv, line, y0 + i * 11, colors[i])
    return cv


def alert_event(event, color, bright=True):
    """Page 1: the event, the last row in the level's color (warning red, watch amber, advisory yellow)."""
    rows = event_rows(event)
    return _rails(rows, [WHT] * (len(rows) - 1) + [color], color if bright else dim(color, 0.35))


def alert_when(lines, color):
    """Page 2: UNTIL (or FROM) in grey, then the time and the day."""
    return _rails(lines, [GRY, WHT, WHT], color)


# The frames the firmware is held to (firmware/tools/gen_expected.py lists the same names).
WEEK = [("THU", 31, 22, 'snow', 70), ("FRI", 36, 27, 'cloudy', 20), ("SAT", 41, 30, 'rain', 80)]
COLD = [("SUN", -2, -12, 'snow', 100), ("MON", None, 5, 'clear', None), ("WED", 101, 78, 'thunder', 5)]


def stills():
    return [
        ("weather_snow", weather_now('snow', 28, wind_line(14))),
        ("weather_snow_p2", weather_now('snow', 28, second_line(28, 17, 71))),
        ("weather_rain", weather_now('rain', 45, wind_line(None))),
        ("weather_rain_p2", weather_now('rain', 45, second_line(45, 44, 100))),
        ("weather_sunny", weather_now('clear', 77, wind_line(100))),
        ("weather_3digit", weather_now('partly', 103, wind_line(8))),
        ("weather_negative", weather_now('clear_night', -12, second_line(-12, -31, 60))),
        ("weather_negative1", weather_now('partly_night', -5, wind_line(3))),
        ("weather_wide", weather_now('fog', -103, wind_line(0))),
        ("forecast", forecast(WEEK)),
        ("forecast_p2", chances(WEEK)),
        ("forecast_cold", forecast(COLD)),
        ("forecast_cold_p2", chances(COLD)),
        ("forecast_one", forecast(WEEK[:1])),
        ("sun", sun("7:46 AM", "4:49 PM")),
        ("sun_wide", sun("11:02 AM", "10:46 PM")),
        ("sun_none", sun("--", "--")),
        ("moon_crescent", moon(5)),
        ("moon_quarter", moon(50)),
        ("moon_waning", moon(62, False)),
        ("moon_gibbous", moon(97)),
        ("moon_full", moon(100)),
        ("moon_new", moon(0)),
        ("alert_lake", alert_event("LAKE EFFECT SNOW WARNING", RED)),
        ("alert_watch", alert_event("WINTER STORM WATCH", AMB)),
        ("alert_wind", alert_event("WIND ADVISORY", YEL)),
        ("alert_tstorm", alert_event("SEVERE THUNDERSTORM WARNING", RED)),
        ("alert_dim", alert_event("LAKE EFFECT SNOW WARNING", RED, bright=False)),
        ("alert_until", alert_when(["UNTIL", "11:00 PM", "TODAY"], RED)),
        ("alert_until_day", alert_when(["UNTIL", "7:00 AM", "THU"], AMB)),
        ("alert_until_date", alert_when(["UNTIL", "12:00 PM", "12/15"], YEL)),
        ("alert_further", alert_when(["UNTIL", "FURTHER", "NOTICE"], YEL)),
        ("alert_from", alert_when(["FROM", "6:00 AM", "MON"], AMB)),
    ]


if __name__ == "__main__":
    for name, cv in stills():
        save_still(name, cv)
    print("wrote", len(stills()), "weather, sky and alert frames")
