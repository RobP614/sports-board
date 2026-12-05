# Sports Board firmware (Phase 0: panel mock viewer)

Shows the pixel-exact mockups on the real panel so colors can be judged. Later phases replace `src/`.

## Build
    cd firmware && pio run -e mockview

## Flash
Plug the board's USB (data) port into the Mac and POWER into the charger, then:

    pio run -e mockview -t upload

If the port is not found: hold BOOT, tap RESET, release BOOT (download mode), then retry.

## Use
Open `pio device monitor` (115200). Frames auto-advance every 4 s.
- BOOT button: next frame
- `n` / `p`: next / previous
- number + Enter: jump to that frame (1-based, as printed)
- `h`: toggle hold (stops auto-advance)

Regenerate frames: see `tools/mockups/export_frames.py` (output `src/gen/mock_frames.h`).
