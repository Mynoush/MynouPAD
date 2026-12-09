# Changelog

All notable changes to **MynouPAD S3** are documented in this file.

## [7.3.0] - 2026-12-09
### Added
- **Build setup**: `platformio.ini` with board, 16 MB partition table (`app3M_fat9M_16MB.csv`) and pinned libraries; firmware moved to `src/`; `MynouPAD.ino` stub for the Arduino IDE.
- **CI**: GitHub Actions workflow builds the firmware on every push/PR and publishes the binaries as artifacts.
- **PC volume bridge** (`bridge/sync_volume.py`): now part of the repository, with single-instance guard, `--port`/`--vid`/`--pid` options, default audio device tracking and no crash when the COM port is busy.
- **Optional features** in `secrets.h`: `ENABLE_HOME_ASSISTANT`, `ENABLE_PC_BRIDGE`, `ENABLE_BRIDGE_HOTKEY`, Web Studio login (`SECRET_WEB_USER`/`SECRET_WEB_PASSWORD`) and `KEYBOARD_LAYOUT`.
- **Macro warnings**: unrecognised lines are reported as `WARN: n line(s)` on the OLED and in `/api/status`.
- **README**: parts list, wiring diagrams (key matrix, motor driver), flashing guide, Home Assistant `rest_command` example and troubleshooting.

### Changed
- **Wi-Fi**: the web server always starts and the pad keeps reconnecting in the background if Wi-Fi is not available at boot.
- **API hardening**: `/api/trigger`, `/api/action`, `/save` and `/api/labels` are POST-only and require the `X-MynouPAD` header; wildcard CORS removed; key numbers, labels and action names are validated.
- **Home Assistant calls** use short connect timeouts so an unreachable server doesn't freeze the pad.
- Hard-coded personal key names removed (set names in MynouPAD Studio instead).

### Fixed
- Key labels are HTML-escaped in MynouPAD Studio.
- Saving now reports an error when the FAT partition is missing instead of silently succeeding.

## [7.2.1] - 2026-11-25
### Fixed
- **Global Mascot Icons & Cache Busting**: Added `/favicon.ico` SVG route, `Cache-Control: no-cache, must-revalidate` headers, `?v=7.2` favicon query strings, and an inline `data:image/svg+xml` `shortcut icon` so browsers always render the Frosted Glass `mascot.svg`.
- **Home Assistant Entity Avatar**: Updated `sensor.mynoupad_status` telemetry to embed the Frosted Glass `mascot.svg` directly as an inline `data:image/svg+xml` `entity_picture` (removing the generic `mdi:keyboard-variant` icon override).

## [7.2.0] - 2026-11-25
### Changed
- **Frosted Glass Web Theme**: Matched MynouPAD Studio's visual language to Home Assistant's `Frosted Glass` dark theme (`backdrop-filter: blur(10px) saturate(1.25)`, inset glass edge highlights, translucent keycaps, `#7AA2BE` primary palette, and dark frosted wallpaper with offline gradient fallback).

## [7.1.0] - 2026-11-25
### Added
- **Official Mascot Identity**: Converted the OLED boot `drawFace` pixel-art mascot into a crisp SVG emblem (`assets/mascot.svg` and firmware `/mascot.svg` endpoint).
- **Animated Web Studio Logo & Favicon**: Added `/mascot.svg` as browser favicon and animated blinking mascot header logo in MynouPAD Studio.
- **Home Assistant Avatar Integration**: Added `entity_picture` pointing to `/mascot.svg` in `sensor.mynoupad_status` attributes so Home Assistant cards display the mascot.
- **Privacy Separation**: Moved Home Assistant base URL to `SECRET_HA_URL` in `secrets.h` / `secrets.h.example` and stripped hardcoded LAN details from public source and web UI.

## [7.0.0] - 2026-11-25
### Added
- **Multi-Modifier DuckyScript Engine**: Full support for chained modifiers (`CTRL`, `ALT`, `SHIFT`, `GUI` via spaces or `+`), function keys `F1`–`F24`, navigation keys, media controls (`VOLUME_UP`, `VOLUME_DOWN`, `MUTE`), and `HA_SERVICE <domain>.<service> <entity_id>`.
- **MynouPAD Studio Web UI**: Redesigned dark industrial web console with interactive 3×3 physical key matrix, Normal/Combo mode switch, custom friendly labels (`/labels.json`), quick-insert command chips, remote key testing, and live status telemetry.
- **Bidirectional Home Assistant Integration**: Added REST API (`/api/status`, `/api/trigger`, `/api/action`, `/api/labels`) and non-blocking periodic/event-driven telemetry push to `sensor.mynoupad_status`.

## [6.0.0] - 2026-05-19
### Added
- OLED navigable macro menu via rotary encoder long-press, 5 non-blocking haptic vibration patterns, `HA_TOGGLE` command, and FFat web admin console.
