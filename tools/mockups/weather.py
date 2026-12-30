"""Weather cards (SPEC 5.5): weather now and the next 3 days, between games.
Raw 64x32 frames go to assets/mockups/raw/ (10x previews to led/). The icons are the source of the firmware's table
(firmware/tools/gen_icons.py) and firmware/tools/gen_expected.py checks the board against these frames.
Ported from the sister project's weather screens, with this board's fonts and colors.
Run: python3 -B tools/mockups/weather.py && python3 -B tools/mockups/check_bold.py
"""
from render import Canvas, ctext, group, rtext, tw, save_still, WHT, GRY, YEL
from font_big import B8, B12, B16

TEAL = (0, 170, 200)
MOON = (230, 230, 200)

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
    ]


if __name__ == "__main__":
    for name, cv in stills():
        save_still(name, cv)
    print("wrote", len(stills()), "weather frames")
