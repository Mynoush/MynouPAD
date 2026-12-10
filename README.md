<p align="center">
  <img src="assets/mascot.svg" alt="MynouPAD Mascot" width="110" />
</p>

<h1 align="center">MynouPAD S3 — Master Console v7.3</h1>

<p align="center">
  ESP32-S3 programmable macro pad: 9 keys + rotary knob + OLED, native USB keyboard/media keys,
  DuckyScript macros edited from a web page, and optional Home Assistant and PC volume integration.
</p>

<p align="center">
  <a href="../../actions/workflows/build.yml"><img src="../../actions/workflows/build.yml/badge.svg" alt="Build firmware"></a>
</p>

---

## Contents

1. [What it does](#what-it-does)
2. [Parts list](#parts-list)
3. [Wiring](#wiring)
4. [Build and flash the firmware](#build-and-flash-the-firmware)
5. [First boot](#first-boot)
6. [Using the pad](#using-the-pad)
7. [Writing macros (DuckyScript)](#writing-macros-duckyscript)
8. [PC volume bridge (optional, Windows)](#pc-volume-bridge-optional-windows)
9. [Home Assistant (optional)](#home-assistant-optional)
10. [Configuration reference](#configuration-reference)
11. [REST API](#rest-api)
12. [Security notes](#security-notes)
13. [Troubleshooting](#troubleshooting)

---

## What it does

- **9 programmable keys** (3×3). Each key has two macros: a *normal* one and a *combo* one (key pressed while holding the knob) — 18 macros in total.
- **Rotary knob**: turn = PC volume, tap = mute, hold 0.6 s = on-screen macro menu.
- **USB keyboard + media keys**: the pad is a normal USB keyboard to the PC. No drivers.
- **MynouPAD Studio** (`http://mynoupad.local`): web page to write macros, name keys and test them.
- **OLED** shows the PC volume (with the PC bridge), the macro that just ran, and the menu.
- **Optional**: Home Assistant control in both directions, vibration motor and buzzer feedback.

```
 ┌──────────── PC ────────────┐        USB (native port)        ┌─────── MynouPAD ───────┐
 │ keyboard / media keys  ◄───┼─────────────────────────────────┼── keys, knob            │
 │ sync_volume.py (optional) ─┼── "V<volume>" over USB serial ─►│ OLED shows volume       │
 └────────────────────────────┘                                 │                         │
 ┌──── Browser / Home Assistant ────┐          Wi-Fi            │ Web Studio + REST API   │
 │ edit macros, trigger keys    ◄───┼──────────────────────────►│ HA_TOGGLE / HA_SERVICE  │
 └──────────────────────────────────┘                           └─────────────────────────┘
```

---

## Parts list

| Qty | Part | Notes |
| :-: | :--- | :--- |
| 1 | **ESP32-S3-DevKitC-1 N16R8** (16 MB flash, 8 MB PSRAM) | Must be an S3 with **native USB**. Clones are fine. |
| 1 | SSD1306 OLED 0.96" 128×64, **I2C** (4 pins) | Address `0x3C` (most modules). |
| 9 | Mechanical key switches + keycaps | Any MX-style switch. |
| 9 | 1N4148 diodes | Optional — only needed if you want to press several keys at once. |
| 1 | Rotary encoder with push button (KY-040 module or bare EC11) | |
| 1 | **Passive** buzzer (or small piezo disc) | Must be *passive*: the firmware plays tones. |
| 1 | Coin vibration motor (3 V) | Optional. **Needs a driver**, see below. |
| 1 | NPN transistor (2N2222, BC337, S8050) + 1 kΩ resistor + 1N4148/1N5819 diode | Motor driver. |
| — | Wires, perfboard or PCB, enclosure | |

The RGB status LED is the one already on the DevKitC-1 board.

---

## Wiring

Everything runs at **3.3 V** from the board's `3V3` pin, except the motor (3V3 or 5V, through the transistor).

| Part | Part pin | ESP32-S3 pin | Notes |
| :--- | :--- | :--- | :--- |
| OLED | VCC / GND | `3V3` / `GND` | |
| OLED | SDA / SCL | `GPIO8` / `GPIO9` | |
| Encoder | CLK / DT | `GPIO1` / `GPIO2` | If the volume goes the wrong way, swap these two wires. |
| Encoder | SW | `GPIO4` | Internal pull-up enabled. |
| Encoder | `+` / GND | `3V3` / `GND` | **KY-040: use 3V3, never 5V** — its pull-ups would put 5 V on the GPIOs. |
| Key matrix | Rows (top → bottom) | `GPIO7`, `GPIO6`, `GPIO5` | |
| Key matrix | Columns (left → right) | `GPIO15`, `GPIO16`, `GPIO17` | Internal pull-ups enabled. |
| Buzzer | `+` / `−` | `GPIO10` / `GND` | Piezo: direct. Magnetic buzzer: use a transistor like the motor. |
| Motor | via driver | `GPIO18` | **Never connect the motor directly to the GPIO.** |
| RGB LED | on-board | `GPIO48` | Board **v1.1** has the LED on `GPIO38`: change `PIN_NEO_RGB` in `src/MynouPAD.cpp`. |

Pins 19/20 (USB), 35–37 (PSRAM) and the strapping pins 0/3/45/46 are deliberately unused.

### Key matrix

Physical layout as seen from the top (like a numeric keypad):

```
            GPIO15  GPIO16  GPIO17
              │       │       │
 GPIO7 ──────[7]─────[8]─────[9]      top row
 GPIO6 ──────[4]─────[5]─────[6]
 GPIO5 ──────[1]─────[2]─────[3]      bottom row
```

Each switch connects its **row** wire to its **column** wire. If you use diodes, put one in series with each
switch with the **band (cathode) on the row side**:

```
 column ──── switch ────|>|──── row        (|>| = 1N4148, band towards the row)
```

### Vibration motor driver

A coin motor draws 60–100 mA; a GPIO pin can safely give about 20 mA.

```
 3V3 (or 5V) ───────┬────────────┐
                    │            │
                 [MOTOR]     1N4148 / 1N5819   (band towards 3V3/5V)
                    │            │
                    ├────────────┘
                    │
                  C │
 GPIO18 ──[1kΩ]── B │  NPN (2N2222 / BC337 / S8050)
                  E │
                    │
 GND ───────────────┘
```

Ready-made "vibration motor modules" already include this circuit: connect their `IN` to `GPIO18`.

---

## Build and flash the firmware

### 1. Get the code and create your settings file

```bash
git clone https://github.com/Mynoush/MynouPAD.git
cd MynouPAD
cp src/secrets.h.example src/secrets.h      # Windows: copy src\secrets.h.example src\secrets.h
```

Edit `src/secrets.h`: Wi-Fi name and password (2.4 GHz network), and turn the optional features on or off
(see [Configuration reference](#configuration-reference)). `secrets.h` is ignored by git.

### 2a. Option A — PlatformIO (recommended)

Everything (board, partition table, libraries) is already in `platformio.ini`.

1. Install [VS Code](https://code.visualstudio.com/) + the **PlatformIO IDE** extension, or the CLI (`pip install platformio`).
2. Open the `MynouPAD` folder.
3. Connect the board and run **Upload** (`pio run -t upload`).

The first build downloads the toolchain and takes several minutes.

### 2b. Option B — Arduino IDE 2.x

1. Install the **esp32 by Espressif Systems** core, version **3.x** (Boards Manager).
2. Install these libraries (Library Manager): *Adafruit GFX Library*, *Adafruit SSD1306*, *Adafruit NeoPixel*,
   *ESP32Encoder* (**6.x**), *ArduinoJson* (**7.x**), *ESP Async WebServer* and *Async TCP* (both by **ESP32Async**).
3. Open `MynouPAD.ino` (the folder must be named `MynouPAD`).
4. **Tools** menu:

| Setting | Value |
| :--- | :--- |
| Board | ESP32S3 Dev Module |
| USB Mode | **USB-OTG (TinyUSB)** |
| USB CDC On Boot | **Enabled** |
| Flash Size | 16MB (128Mb) |
| Partition Scheme | **16M Flash (3MB APP/9.9MB FATFS)** |
| PSRAM | OPI PSRAM |

> If the partition scheme is wrong, the pad works but **macros are never saved** (the serial log shows `FFat Error`).

### Which USB port?

The DevKitC-1 has two USB-C ports. **Always use the one labelled `USB`** (native USB) for normal use — the
keyboard does not exist on the `UART`/`COM` port.

If an upload fails ("no serial port" / "failed to connect"): hold **BOOT**, tap **RST**, release **BOOT**,
then upload again. After uploading, tap **RST** once.

Prebuilt binaries from every commit are available under **Actions → Build firmware → Artifacts**.

---

## First boot

1. The OLED types `MynouPAD`, shows the mascot and the buzzer beeps twice.
2. The pad joins Wi-Fi (up to 8 s; it keeps retrying in the background every 30 s if it fails).
3. Open **`http://mynoupad.local`** in a browser on the same network.
   If `.local` names don't work on your PC (common on Android and some Windows setups), use the IP address:
   it is shown on the OLED when `ENABLE_PC_BRIDGE` is `0`, printed on the serial monitor at 115200 baud, or
   listed in your router.
4. In MynouPAD Studio, click a key, give it a name, write a macro, press **Salvar na Flash**, then **▶ Testar Agora**.

What the OLED shows when idle:

| `ENABLE_PC_BRIDGE` | Bridge running on the PC | OLED |
| :-: | :-: | :--- |
| 1 | no | "Aguardando Python" + spinner |
| 1 | yes | PC volume (number + bar), or MUTE |
| 0 | — | "Pronto" + IP address |

---

## Using the pad

| Action | Result |
| :--- | :--- |
| Press a key | Runs its **normal** macro (`/macro_N.txt`). If the key has no macro, it types its digit (1–9). |
| Hold the knob + press a key | Runs the key's **combo** macro (`/combo_N.txt`). |
| Turn the knob | Volume up / down on the PC. |
| Tap the knob | Mute / unmute. |
| Hold the knob 0.6 s | Opens the **macro menu** on the OLED: turn to choose, press to run. Closes after 5 s or on another long press. |

RGB LED: dim yellow = waiting for the PC bridge · blue = ready · red = PC muted · light green flash = key pressed.

Vibration patterns: short = key/macro · double = combo macro or menu opened · long = macro not found · tick = knob.

---

## Writing macros (DuckyScript)

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:b3636c1bb25c283f9c40a5eb202e204d8ff7e94698e8fd5862b8eb65078f872f -->

Write one command per line. Use uppercase for `STRING`, `DELAY`, `REM`, `HA_TOGGLE`, and `HA_SERVICE`.
Named keys, modifiers, and media commands are case-insensitive. Bare letters preserve case: `a` types
a lowercase letter, while `A` adds Shift. The text after `STRING` keeps its original case.

<!-- /coderabbit-ai-generated:v1 -->

| Command | Example | What it does |
| :--- | :--- | :--- |
| Key combo | `CTRL ALT F12`, `CTRL+SHIFT+ESC`, `GUI r` | Presses all keys together, then releases. Separate with spaces or `+`. |
| Modifiers | `CTRL` `SHIFT` `ALT` `GUI`/`WIN` (`RCTRL` `RSHIFT` `RALT`/`ALTGR`) | Use inside a combo. |
| Special keys | `ENTER` `TAB` `ESC` `SPACE` `BACKSPACE` `DELETE` `INSERT` `HOME` `END` `PAGEUP` `PAGEDOWN` `UP` `DOWN` `LEFT` `RIGHT` `PRINTSCREEN` `PAUSE` `CAPSLOCK` `NUMLOCK` `SCROLLLOCK` `F1`…`F24` | Alone or in a combo. |
| `STRING <text>` | `STRING hello world` | Types the text. |
| `DELAY <ms>` | `DELAY 300` | Waits (e.g. for a window to open). |
| Media | `VOLUME_UP` `VOLUME_DOWN` `MUTE` | Media keys. |
| `HA_TOGGLE <entity_id>` | `HA_TOGGLE light.desk_lamp` | Toggles a Home Assistant entity. |
| `HA_SERVICE <domain>.<service> [entity_id]` | `HA_SERVICE scene.turn_on scene.work` | Calls any Home Assistant service. |
| `REM <comment>` | `REM opens the terminal` | Ignored. |

Example — open the Windows Run box and start a terminal:

```
GUI r
DELAY 300
STRING wt
ENTER
```

If a line is not understood (typo, unsupported key) the macro still runs the other lines and the OLED shows
`Status: WARN: n line(s)`.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:457a391960a5bc1151a1c444127004bdbfca7f4c74f87ccc79ed12c86fdbc565 -->

**Keyboard layout:** the pad types as a US keyboard by default. With Arduino-ESP32 3.1.0 or later, set
`KEYBOARD_LAYOUT` in `secrets.h` to match your PC layout (for example, `KeyboardLayout_pt_BR` for
Brazilian ABNT2). This maps ASCII symbols such as `/ ; : ' "` to the correct keys for that layout.

Use ASCII text with `STRING`. Selecting `KeyboardLayout_pt_BR` does not add support for accented
characters: the UTF-8 bytes of a character such as `é` may be sent as non-printing keys, even if
the macro reports success. Key combos with letters, digits, and the special keys above work on any layout.

<!-- /coderabbit-ai-generated:v1 -->

---

## PC volume bridge (optional, Windows)

`bridge/sync_volume.py` reads the Windows volume and sends it to the pad so the OLED can show it.
It finds the pad automatically by its USB ID and reconnects if you unplug it.

```bash
cd bridge
pip install -r requirements.txt
python sync_volume.py              # or: python sync_volume.py --port COM7
python sync_volume.py --list-ports # if auto-detection fails, find the pad's VID/PID here
```

Run it automatically (pick one):

- **At logon (recommended):** press `Win+R`, type `shell:startup`, and create a shortcut there to
  `pythonw.exe "C:\path\to\MynouPAD\bridge\sync_volume.py"` (`pythonw` runs without a console window).
- **Started by the pad:** build the firmware with `ENABLE_BRIDGE_HOTKEY 1`. After boot the pad presses
  `CTRL+ALT+SHIFT+M` (up to 3 times) until the bridge answers. Create a desktop shortcut to the command above,
  open its **Properties → Shortcut key** and press `Ctrl+Alt+Shift+M`. Only one copy of the bridge runs at a time.

Don't want the bridge? Set `ENABLE_PC_BRIDGE 0` — the pad works the same, the OLED just shows "Pronto" and the IP.

Protocol (for macOS/Linux ports of the bridge): send `V<0-100>\n` when the volume changes and `V-1\n` when muted,
at 115200 baud on the pad's USB serial port.

---

## Home Assistant (optional)

Set `ENABLE_HOME_ASSISTANT 0` in `secrets.h` if you don't use Home Assistant.

### 1. Create a token

In Home Assistant: click your **profile** (bottom left) → **Security** → **Long-lived access tokens** →
**Create token**. In `secrets.h`:

```cpp
#define SECRET_HA_URL   "http://192.168.1.10:8123"   // prefer the IP over homeassistant.local
#define SECRET_HA_TOKEN "Bearer eyJhbGciOi..."       // keep the word "Bearer "
```

### 2. Pad → Home Assistant

- Macros can use `HA_TOGGLE` and `HA_SERVICE` (see above).
- The pad publishes **`sensor.mynoupad_status`** (state = last macro; attributes: IP, Wi-Fi signal, volume,
  mute, firmware, uptime…). It is refreshed after each action and every 30 s. After a Home Assistant restart
  it reappears within 30 s.

### 3. Home Assistant → Pad

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:75dccb9a963d7641b1cbb9048ac69381e867ecf310cff9631bcf92967c6704e6 -->

Add the following to `configuration.yaml`. If you enable the Studio login, add `username:` and `password:` to each command.

**Warning:** The pad serves Studio and the API over plain HTTP, so Studio credentials cross the network
unencrypted. Use a Studio login only on a network where you trust every device.

<!-- /coderabbit-ai-generated:v1 -->

```yaml
rest_command:
  mynoupad_key:
    url: "http://mynoupad.local/api/trigger"
    method: post
    headers:
      X-MynouPAD: "1"
    content_type: "application/x-www-form-urlencoded"
    payload: "btn={{ btn }}&mode={{ mode | default('macro') }}"
  mynoupad_action:
    url: "http://mynoupad.local/api/action"
    method: post
    headers:
      X-MynouPAD: "1"
    content_type: "application/x-www-form-urlencoded"
    payload: "cmd={{ cmd }}"
```

Then call it from any automation, script or dashboard button:

```yaml
action: rest_command.mynoupad_key
data:
  btn: 5
  mode: combo
```

---

## Configuration reference

All options live in `src/secrets.h`:

| Option | Default | Meaning |
| :--- | :--- | :--- |
| `SECRET_WIFI_SSID` / `SECRET_WIFI_PASSWORD` | — | 2.4 GHz Wi-Fi network. |
| `ENABLE_HOME_ASSISTANT` | `1` | `0` disables all Home Assistant calls. |
| `SECRET_HA_URL` / `SECRET_HA_TOKEN` | — | Home Assistant address and `Bearer <token>`. |
| `ENABLE_PC_BRIDGE` | `1` | `0` = don't wait for the PC bridge; OLED shows "Pronto" + IP. |
| `ENABLE_BRIDGE_HOTKEY` | `0` in the example, `1` if missing | Send `CTRL+ALT+SHIFT+M` after boot to launch the bridge. |
| `SECRET_WEB_USER` / `SECRET_WEB_PASSWORD` | empty | Login for MynouPAD Studio and the API. Empty = no login. |
| `KEYBOARD_LAYOUT` | not set (US) | Layout used by `STRING`, e.g. `KeyboardLayout_pt_BR`. |

Hardware pins are at the top of `src/MynouPAD.cpp` (`PIN_*`, `pins_matrix_rows`, `pins_matrix_cols`).

---

## REST API

Endpoints that change something require **POST** and the header **`X-MynouPAD: 1`**.
Parameters are form fields (`application/x-www-form-urlencoded`). Keys are `1`–`9`; `mode` is `macro` or `combo`.

| Method | Path | Parameters | Description |
| :--- | :--- | :--- | :--- |
| GET | `/` | | MynouPAD Studio |
| GET | `/api/status` | | Telemetry, flash usage, stored macros and labels (JSON) |
| GET | `/get_macro` | `btn`, `mode` | Read a macro (204 if empty) |
| POST | `/save` | `btn`, `script`, `isCombo` (optional) | Omit the `isCombo` form field for normal macros; include it with any value for combo macros (the value is ignored). An empty `script` deletes the selected macro. |
| POST | `/api/labels` | `key` (`macro_5`/`combo_5`), `label` | Set a key name (max 20 chars; empty removes) |
| POST | `/api/trigger` | `btn`, `mode` | Run a stored macro |
| POST | `/api/action` | `cmd` = `mute`, `vol_up`, `vol_down`, `beep` | Media key or beep |
| GET | `/mascot.svg` | | Mascot icon |

```bash
curl -X POST -H "X-MynouPAD: 1" -d "btn=5&mode=macro" http://mynoupad.local/api/trigger
```

---

## Security notes

The pad types on your PC, so anyone who can reach its web page can type on your PC.

- Use `SECRET_WEB_USER` / `SECRET_WEB_PASSWORD` only on a network where you trust every device; the login travels over plain HTTP.
- The `X-MynouPAD` header requirement stops other websites open in your browser from triggering macros.
- Don't expose the pad to the internet (no port forwarding). Use Home Assistant's remote access instead.
- `secrets.h` holds your Wi-Fi password and Home Assistant token — never commit it.

---

## Troubleshooting

| Symptom | Fix |
| :--- | :--- |
| PC doesn't see a keyboard | Use the board's **`USB`** port, not `UART`/`COM`. Check *USB Mode = USB-OTG (TinyUSB)*. |
| Upload fails | Hold BOOT, tap RST, release BOOT, upload again; tap RST afterwards. |
| Macros disappear / Studio says "Erro ao salvar" | Wrong partition scheme. Use *16M Flash (3MB APP/9.9MB FATFS)* (already set in `platformio.ini`). |
| OLED stays black | Check SDA=8/SCL=9 and 3V3. Some modules use address `0x3D`: change `OLED_I2C_ADDR`. |
| OLED stuck on "Aguardando Python" | Start `bridge/sync_volume.py`, or set `ENABLE_PC_BRIDGE 0`. |
| `mynoupad.local` doesn't open | Use the IP address (OLED with bridge disabled, serial monitor or router). Check the network is 2.4 GHz. |
| Volume knob goes the wrong way | Swap the encoder CLK and DT wires. |
| Wrong symbols typed by `STRING` | Set `KEYBOARD_LAYOUT` to your PC's layout. |
| OLED shows `WARN: n line(s)` | A macro line has a typo or an unsupported key. |
| Home Assistant does nothing | Token must start with `Bearer `; use the HA IP in `SECRET_HA_URL`; check `ENABLE_HOME_ASSISTANT 1`. |
| Pad pauses briefly every 30 s | Home Assistant is unreachable — fix the URL or set `ENABLE_HOME_ASSISTANT 0`. |
| RGB LED never lights | Board v1.1: set `PIN_NEO_RGB` to `38`. |
| Motor doesn't vibrate | It needs the transistor driver; check the diode direction. |

---

## Project layout

```
platformio.ini            build settings (board, partitions, libraries)
MynouPAD.ino              Arduino IDE entry point (code is in src/)
src/MynouPAD.cpp          firmware
src/secrets.h.example     settings template -> copy to src/secrets.h
bridge/sync_volume.py     Windows volume bridge
assets/mascot.svg         mascot
```

See [CHANGELOG.md](CHANGELOG.md) for version history.
