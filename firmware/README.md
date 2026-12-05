# Sports Board firmware

ESP32-S3 firmware for the 64x32 Sports Board. It started as a copy of the Bills Board firmware
(renamed: WiFi SSID `SPORTS-BOARD`, hostname `sports-board`, relay `sports-board-relay`); the Bills
screens, event animations, OTA, watchdog and safe mode are unchanged for now. Later tasks move the
relay polling to `/board` and add the hockey screens.

## Environments
| Env | Purpose |
| --- | --- |
| `dev` | Bench board: OTA channel `beta`, serial dev tools (`BB_DEV_TOOLS=1`) |
| `rob` | Rob's board: OTA channel `stable` |
| `demo` | Boots straight into the demo loop (every screen and animation, no network) |
| `native` | Host unit tests (portable renderer, fonts, parser, policies) |
| `mockview` | Phase 0 panel mock viewer (builds only `src/mockview.cpp`) |

## Build, test, flash
    cd firmware
    pio test -e native          # host tests, no hardware
    pio run -e dev              # build
    pio run -e dev -t upload    # flash (USB data port; if not found: hold BOOT, tap RESET, release BOOT)

`BB_VERSION=1.2.3 pio run -e dev` sets the firmware version (`tools/version.py`); otherwise `LOCAL_VERSION` is used.

## Generated files (run with Pillow, from the repo root or anywhere)
- `python3 firmware/tools/gen_fonts.py`    -> `src/gen/fonts_gen.*` (from `tools/mockups/font_big.py`, `fonts.py`)
- `python3 firmware/tools/gen_anims.py`    -> `src/gen/anims_gen.*` (from `tools/mockups/render.py`)
- `python3 firmware/tools/gen_expected.py` -> `test/gen/*` (golden frames from `assets/mockups/raw/`: Bills in `bills/`,
  system screens from `sys_wifi.png` / `sys_safe.png`; parser cases from `relay/test/fixtures/cases`)
- `src/gen/mock_frames.h` is produced by `tools/mockups/export_frames.py` for the `mockview` env.

## Mock viewer (`pio run -e mockview -t upload`)
Open `pio device monitor` (115200). Frames auto-advance every 4 s.
- BOOT button: next frame; `n` / `p`: next / previous; number + Enter: jump (1-based); `h`: toggle hold.
