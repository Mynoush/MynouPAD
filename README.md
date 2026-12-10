<p align="center">
  <img src="assets/mascot.svg" alt="MynouPAD Mascot" width="110" />
</p>

<h1 align="center">MynouPAD S3</h1>

<p align="center">
  A DIY macro pad on an ESP32-S3: your keys, your modules, your pins.<br>
  It's a normal USB keyboard to the PC, and you edit the macros from a web page.
</p>

<p align="center">
  <a href="../../actions/workflows/build.yml"><img src="../../actions/workflows/build.yml/badge.svg" alt="Build"></a>
</p>

<p align="center">
  <img src="assets/studio/studio-guide.png" alt="MynouPAD Studio: pick a key, name it, write the macro, save, test" width="100%">
</p>

---

## Contents

1. [Choose your build](#1-choose-your-build)
2. [Flash the bare board first](#2-flash-the-bare-board-first)
3. [Tell the firmware what you built](#3-tell-the-firmware-what-you-built)
4. [Wire it, one module at a time](#4-wire-it-one-module-at-a-time)
5. [Configure it in MynouPAD Studio](#5-configure-it-in-mynoupad-studio)
6. [Using the pad](#using-the-pad) · [Macros](#writing-macros-duckyscript) · [PC volume bridge](#pc-volume-bridge-optional-windows) · [Home Assistant](#home-assistant-optional)
7. [Configuration reference](#configuration-reference) · [REST API](#rest-api) · [Security](#security-notes) · [Troubleshooting](#troubleshooting)

---

## 1. Choose your build

Only the board and some keys are required. Everything else is optional, and the firmware and the web page
adapt to what you install.

| Part | Required? | What it gives you | Without it | Turn off with |
| :--- | :-: | :--- | :--- | :--- |
| **ESP32-S3 board** with native USB (reference: DevKitC-1 **N16R8**) | ✅ | USB keyboard, Wi-Fi, web page | — | — |
| **Key switches** (1–16), as a matrix or wired directly | ✅ | macros | — | — |
| 1N4148 diodes, one per key | matrix only, optional | press 3+ keys at once without ghost keys | rare ghost keys | — |
| **Rotary encoder** (KY-040 module or bare EC11) | optional | volume knob, mute, **combo layer**, on-screen menu | no knob, no combo layer, no menu | `HAS_ENCODER 0` |
| **OLED 0.96" SSD1306 I2C** | optional | volume, last macro, menu, IP address | no screen (the Studio shows everything) | `HAS_OLED 0` |
| **Passive buzzer** + 100 Ω resistor | optional | beeps | silent | `HAS_BUZZER 0` |
| **Coin vibration motor** + NPN transistor + 1 kΩ + diode | optional | haptic feedback | no vibration | `HAS_MOTOR 0` |
| RGB LED | on the board | status colour | — | `HAS_RGB_LED 0` |
| PC volume bridge (Windows program) | optional | the OLED shows the PC volume | OLED shows "Pronto" + IP | `ENABLE_PC_BRIDGE 0` |
| Home Assistant | optional | macros control your smart home | — | `ENABLE_HOME_ASSISTANT 0` |

**Network:** the keys work on any PC, even offline. To edit macros in MynouPAD Studio, the pad needs a
**2.4 GHz Wi-Fi** network, because the ESP32-S3 has no 5 GHz radio.

**Other ESP32-S3 boards** work if they have native USB. Boards with less flash (N8, N8R2…) need a different
`board_build.partitions` / `memory_type` in `platformio.ini`.

---

## 2. Flash the bare board first

Before soldering anything, check that the board, the build and your Wi-Fi work.

**a. Get the code and create your settings file**

```bash
git clone https://github.com/Mynoush/MynouPAD.git
cd MynouPAD
cp src/secrets.h.example src/secrets.h      # Windows: copy src\secrets.h.example src\secrets.h
```

Edit `src/secrets.h`: fill in your Wi-Fi name and password (a 2.4 GHz network) and set
`SECRET_WEB_PASSWORD` (the Studio login; without it Studio stays locked). Turn off
`ENABLE_HOME_ASSISTANT` and `ENABLE_PC_BRIDGE` if you don't want them. `secrets.h` is never committed.

**b. Build and upload.** Pick one of the two options.

<details open>
<summary><b>Option A: PlatformIO (recommended)</b></summary>

1. Install [VS Code](https://code.visualstudio.com/) with the **PlatformIO IDE** extension, or the CLI (`pip install platformio`).
2. Open the `MynouPAD` folder and connect the board through the port marked **USB**.
3. Click **Upload**, or run `pio run -t upload`. The first build downloads the toolchain and takes a few minutes.

Everything else (board, partitions, libraries) is already in `platformio.ini`.
</details>

<details>
<summary><b>Option B: Arduino IDE 2.x</b></summary>

1. In the Boards Manager, install **esp32 by Espressif Systems**, version **3.x**.
2. In the Library Manager, install:
   - *Adafruit GFX Library*
   - *Adafruit SSD1306*
   - *Adafruit NeoPixel*
   - *ESP32Encoder* (**6.x**)
   - *ArduinoJson* (**7.x**)
   - *ESP Async WebServer* and *Async TCP*, both by **ESP32Async**
3. Open `MynouPAD.ino`. The folder must be named `MynouPAD`.
4. Set the **Tools** menu as below and click **Upload**.

| Setting | Value |
| :--- | :--- |
| Board | ESP32S3 Dev Module |
| USB Mode | **USB-OTG (TinyUSB)** |
| USB CDC On Boot | **Enabled** |
| Flash Size | 16MB (128Mb) |
| Partition Scheme | **16M Flash (3MB APP/9.9MB FATFS)** |
| PSRAM | OPI PSRAM |

> If the partition scheme is wrong, macros are never saved and the serial log shows `FFat Error`.
</details>

If the upload fails, hold **BOOT**, tap **RST**, release **BOOT** and try again. Tap **RST** after it finishes.

**c. Check that it worked**

- The RGB LED on the board lights up.
- The PC detects a new keyboard.
- The serial monitor prints `Wi-Fi connected: 192.168.x.x`. Open it with `pio device monitor`, or the Serial
  Monitor in the Arduino IDE at 115200 baud.
- That address, or **`http://mynoupad.local`**, opens MynouPAD Studio. Log in with `SECRET_WEB_USER` /
  `SECRET_WEB_PASSWORD` (a "Studio is locked" page means the password is still empty).

> The binaries attached to the CI runs (Actions → Build) are only build checks. They contain placeholder
> Wi-Fi settings, so build the firmware yourself.

---

## 3. Tell the firmware what you built

Pins and modules are set in `src/config.h`. **Don't edit it.** Instead, create `src/user_config.h` (copy
`src/user_config.h.example`, which is ignored by git) and redefine only what differs from the reference build:

```cpp
// src/user_config.h — example: 4×3 keys, no OLED, no motor
#define MATRIX_ROWS 3
#define MATRIX_COLS 4
#define MATRIX_ROW_PINS { 7, 6, 5 }          // top -> bottom
#define MATRIX_COL_PINS { 15, 16, 17, 11 }   // left -> right
#define HAS_OLED  0
#define HAS_MOTOR 0
```

```cpp
// src/user_config.h — example: 6 keys wired directly (no diodes), no knob
#define KEY_WIRING         KEY_WIRING_DIRECT
#define DIRECT_KEY_PINS    { 5, 6, 7, 15, 16, 17 }   // key 1, key 2, ...
#define DIRECT_LAYOUT_COLS 3
#define HAS_ENCODER 0
```

**Which GPIOs can I use?** Any free pin on the board except these:

| Avoid | Why |
| :--- | :--- |
| 0, 3, 45, 46 | boot strapping pins: the board may not start |
| 19, 20 | USB D− / D+ (the keyboard itself) |
| 26–32 | internal flash |
| 33–37 | octal PSRAM on N16R8/N8R8 boards |
| 43, 44 | UART0 (serial TX/RX) |
| 48 (or 38 on v1.1) | on-board RGB LED, unless `HAS_RGB_LED 0` |

Upload again after changing `user_config.h`. To get wiring diagrams that match **your** pins, create
`user_config.h` first and run `python tools/gen_wiring.py my_diagrams/`. This needs Python 3 and no extra
packages.

---

## 4. Wire it, one module at a time

Add one module, power up, and run its **✓ Check** before adding the next one. Then you always know which wire
is to blame. Each wire is labelled at both ends. Dashed lines are GND, and a dot means two wires are joined.
The diagrams below match the reference build. If you changed pins, regenerate them with
`python tools/gen_wiring.py`.

### Board pinout and power

<img src="assets/wiring/01-board.svg" alt="Board pinout with the pins used by the reference build" width="100%">

The board has two 3V3 pins, but several modules need 3V3 and GND. Use a **bus**: a perfboard strip or a
breadboard rail fed by one 3V3 pin, plus another one for GND.

<img src="assets/wiring/02-power.svg" alt="3V3 and GND bus" width="100%">

### Keys (required)

The **matrix** saves pins (9 keys use 6 GPIOs). Rows and columns can be any size up to 16 keys.

<img src="assets/wiring/03-keys-matrix.svg" alt="Key matrix wiring" width="100%">

**Direct wiring** is the simplest: each key goes between its own GPIO and GND, with no diodes. It suits
builds of up to about 12 keys.

<img src="assets/wiring/03b-keys-direct.svg" alt="Direct key wiring" width="100%">

### OLED (optional)

<img src="assets/wiring/04-oled.svg" alt="OLED wiring" width="100%">

### Rotary encoder (optional)

<img src="assets/wiring/05-encoder.svg" alt="Rotary encoder wiring: KY-040 or bare EC11" width="100%">

### Buzzer (optional)

<img src="assets/wiring/06-buzzer.svg" alt="Buzzer wiring" width="100%">

### Vibration motor (optional)

<img src="assets/wiring/07-motor.svg" alt="Vibration motor driver" width="100%">

**Assembly tips**

- Solder headers to the board and use a perfboard. On a breadboard, the DevKitC-1 covers both rails, so
  run the 3V3 and GND buses on a second breadboard.
- Thin wire (26–30 AWG) is enough for every connection.
- Solder the key switches first, then the diodes. Test the keys (section 2c) before adding the modules.

---

## 5. Configure it in MynouPAD Studio

Open `http://mynoupad.local`, or the IP from the serial monitor, on any device on the same network:

1. Click a key.
2. Give it a name.
3. Write a macro, or tap a ready-made command.
4. Click **Salvar na Flash** (*save*).
5. Click **▶ Testar Agora** (*test now*).

The macro is stored on the pad and works on any PC.

The Studio and the OLED are in Portuguese. *Pronto* means "ready", *Aguardando Python* means "waiting for
the PC bridge" and *Tecla* means "key". The page reads your hardware configuration and shows only what your
build has:

<img src="assets/studio/studio-adapts.png" alt="MynouPAD Studio adapts to each build: reference, minimal and phone" width="100%">

---

## Using the pad

| Action | Result | Needs |
| :--- | :--- | :--- |
| Press a key | Runs its **normal** macro. Keys 1–9 with no macro type their own digit; keys 10–16 do nothing until they have one. | keys |
| Hold the knob + press a key | Runs the key's **combo** macro: a second layer of macros. | encoder |
| Turn the knob | Volume up / down | encoder |
| Tap the knob | Mute / unmute | encoder |
| Hold the knob 0.6 s | **Macro menu** on the OLED: turn to choose, press to run. Closes after 5 s. | encoder + OLED |

**RGB LED:**
- dim yellow: waiting for the PC bridge
- blue: ready
- red: PC muted
- green flash: key pressed

**Vibration:**
- short: key or macro
- double: combo macro or menu opened
- long: macro not found
- tick: knob

---

## Writing macros (DuckyScript)

Write one command per line. Use uppercase for `STRING`, `DELAY`, `REM`, `HA_TOGGLE`, and `HA_SERVICE`.
Named keys, modifiers, and media commands are case-insensitive. Bare letters preserve case: `a` types
a lowercase letter, while `A` adds Shift. The text after `STRING` keeps its original case.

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

**Keyboard layout:** the pad types as a US keyboard by default. With Arduino-ESP32 3.1.0 or later, set
`KEYBOARD_LAYOUT` in `secrets.h` to match your PC layout (for example, `KeyboardLayout_pt_BR` for
Brazilian ABNT2). This maps ASCII symbols such as `/ ; : ' "` to the correct keys for that layout.

Use ASCII text with `STRING`. Selecting `KeyboardLayout_pt_BR` does not add support for accented
characters: the UTF-8 bytes of a character such as `é` may be sent as non-printing keys, even if
the macro reports success. Key combos with letters, digits, and the special keys above work on any layout.

---

## PC volume bridge (optional, Windows)

A small Windows program that sends the PC volume to the pad, so the OLED shows it. Windows notifies it
whenever the volume or mute changes, it follows you when you switch between headphones and speakers, and it
reconnects by itself if you unplug the pad.

**Install once.** It then starts at every logon, with no admin rights needed:

- **With the .exe:** download `mynoupad-bridge-windows` from the latest successful run in
  **Actions → Build**, unzip it, then right-click `install.ps1` → **Run with PowerShell**.
- **With Python:** run the commands below.

  ```powershell
  cd bridge
  pip install -r requirements.txt
  powershell -ExecutionPolicy Bypass -File install.ps1
  ```

To uninstall, run `install.ps1 -Uninstall`. The log is at `%LOCALAPPDATA%\MynouPAD\bridge.log`. If the pad
isn't found automatically, run `python sync_volume.py --list-ports` and then `--port COMx`.

Don't want the bridge? Set `ENABLE_PC_BRIDGE 0`. The pad works the same, and the OLED shows "Pronto" and the IP.

**Protocol**, if you want to write a bridge for macOS or Linux: at 115200 baud on the pad's USB serial port,
send `V<0-100>\n` when the volume changes and `V-1\n` when muted.

> Older builds launched the bridge with a `CTRL+ALT+SHIFT+M` shortcut sent by the pad. That is still
> available as `ENABLE_BRIDGE_HOTKEY 1` but is off by default. Logon start is more reliable.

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

Add the following to `configuration.yaml`, with the Studio login from `secrets.h` in `username:` and
`password:` (replace `admin` if you changed `SECRET_WEB_USER`; keep the password in Home Assistant's
`secrets.yaml`). If your Home Assistant version rejects `authentication: digest`, remove that line:
it then logs in with Basic, which sends the password readable on the network.

**Warning:** The pad serves Studio and the API over plain HTTP. With `authentication: digest` the password
itself never crosses the network, but the rest of the traffic is unencrypted. Use the pad only on a
network where you trust every device.

```yaml
rest_command:
  mynoupad_key:
    url: "http://mynoupad.local/api/trigger"
    method: post
    authentication: digest
    username: "admin"
    password: !secret mynoupad_password
    headers:
      X-MynouPAD: "1"
    content_type: "application/x-www-form-urlencoded"
    payload: "btn={{ btn }}&mode={{ mode | default('macro') }}"
  mynoupad_action:
    url: "http://mynoupad.local/api/action"
    method: post
    authentication: digest
    username: "admin"
    password: !secret mynoupad_password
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

**`src/secrets.h`** holds your network and services (copy it from `secrets.h.example`):

| Option | Default | Meaning |
| :--- | :--- | :--- |
| `SECRET_WIFI_SSID` / `SECRET_WIFI_PASSWORD` | — | 2.4 GHz Wi-Fi network |
| `ENABLE_HOME_ASSISTANT` | `1` | `0` disables all Home Assistant calls |
| `SECRET_HA_URL` / `SECRET_HA_TOKEN` | — | Home Assistant address and `Bearer <token>` |
| `ENABLE_PC_BRIDGE` | `1` | `0` = no PC bridge; the OLED shows "Pronto" + IP |
| `ENABLE_BRIDGE_HOTKEY` | `0` | legacy: send `CTRL+ALT+SHIFT+M` after boot to launch the bridge |
| `SECRET_WEB_USER` / `SECRET_WEB_PASSWORD` | `admin` / empty | login for MynouPAD Studio and the API. **Required**: without a password, Studio and the API stay locked |
| `STUDIO_ALLOW_NO_LOGIN` | `0` | `1` runs Studio **and the API** without a login when `SECRET_WEB_PASSWORD` is empty (anyone on your network can type on your PC). Has no effect once a password is set |
| `STUDIO_EXTRA_HOST` | empty | another name the pad answers to besides its IP and `mynoupad.local`, e.g. `mynoupad.lan` |
| `KEYBOARD_LAYOUT` | US | layout used by `STRING`, e.g. `KeyboardLayout_pt_BR` |

**`src/user_config.h`** holds your hardware. The defaults are in `src/config.h`:

| Option | Default | Meaning |
| :--- | :--- | :--- |
| `KEY_WIRING` | `KEY_WIRING_MATRIX` | or `KEY_WIRING_DIRECT` |
| `MATRIX_ROWS` / `MATRIX_COLS` | `3` / `3` | up to 16 keys |
| `MATRIX_ROW_PINS` / `MATRIX_COL_PINS` | `{7,6,5}` / `{15,16,17}` | rows top → bottom, columns left → right |
| `DIRECT_KEY_PINS` / `DIRECT_LAYOUT_COLS` | `{5,6,7,15,16,17}` / `3` | key 1, key 2, …; keys per row in the Studio |
| `HAS_OLED`, `OLED_I2C_ADDR`, `PIN_I2C_SDA`, `PIN_I2C_SCL` | `1`, `0x3C`, `8`, `9` | OLED |
| `HAS_ENCODER`, `PIN_ENC_CLK`, `PIN_ENC_DT`, `PIN_ENC_SW`, `ENCODER_REVERSE` | `1`, `1`, `2`, `4`, `0` | rotary encoder |
| `HAS_BUZZER`, `PIN_BUZZER` | `1`, `10` | passive buzzer |
| `HAS_MOTOR`, `PIN_MOTOR` | `1`, `18` | vibration motor driver |
| `HAS_RGB_LED`, `PIN_NEO_RGB`, `RGB_BRIGHTNESS` | `1`, `48`, `15` | status LED (`38` on DevKitC-1 v1.1) |

---

## REST API

Endpoints that change something require **POST** and the header **`X-MynouPAD: 1`**.
Parameters are form fields (`application/x-www-form-urlencoded`). Keys are `1`…number of keys; `mode` is `macro` or `combo`.

| Method | Path | Parameters | Description |
| :--- | :--- | :--- | :--- |
| GET | `/` | | MynouPAD Studio |
| GET | `/api/status` | | Telemetry, flash usage, stored macros, labels and hardware (`hw`: keys, layout, modules) |
| GET | `/get_macro` | `btn`, `mode` | Read a macro (204 if empty) |
| POST | `/save` | `btn`, `script`, `isCombo` (optional) | Omit the `isCombo` form field for normal macros; include it with any value for combo macros (the value is ignored). An empty `script` deletes the selected macro. |
| POST | `/api/labels` | `key` (`macro_5`/`combo_5`), `label` | Set a key name (max 20 chars; empty removes) |
| POST | `/api/trigger` | `btn`, `mode` | Run a stored macro |
| POST | `/api/action` | `cmd` = `mute`, `vol_up`, `vol_down`, `beep` | Media key or beep |
| GET | `/mascot.svg` | | Mascot icon |

```bash
curl --digest -u admin:YOUR_PASSWORD -X POST -H "X-MynouPAD: 1" -d "btn=5&mode=macro" http://mynoupad.local/api/trigger
```

---

## Security notes

The pad types on your PC, so anyone who can reach its web page can type on your PC.

- Studio and the API stay locked until you set `SECRET_WEB_PASSWORD`. Browsers log in with Digest, so the password is not sent in reusable form. Basic login (plain `curl -u`, Home Assistant without `authentication: digest`) still works but sends the password readable on the network. Traffic is plain HTTP either way, and a device that captures a request can send it again to repeat that macro, so use the pad only on a network where you trust every device.
- The pad only answers requests addressed to its IP, `mynoupad.local`, `mynoupad` or `STUDIO_EXTRA_HOST` (and old HTTP/1.0 clients that send no host), which blocks DNS-rebinding pages in browsers.
- The `X-MynouPAD` header requirement stops other websites open in your browser from triggering macros.
- Don't expose the pad to the internet (no port forwarding). Use Home Assistant's remote access instead.
- `secrets.h` holds your Wi-Fi password and Home Assistant token — never commit it.

---

## Troubleshooting

| Symptom | Fix |
| :--- | :--- |
| PC doesn't see a keyboard | Use the board's **`USB`** port, not `UART`/`COM`. Check *USB Mode = USB-OTG (TinyUSB)*. |
| Upload fails | Hold BOOT, tap RST, release BOOT, upload again; tap RST afterwards. |
| Macros disappear / Studio says "Erro ao salvar" (*save error*) | Wrong partition scheme. Use *16M Flash (3MB APP/9.9MB FATFS)* (already set in `platformio.ini`). |
| Build error "MATRIX_ROW_PINS must list MATRIX_ROWS pins" | The number of pins in the list doesn't match the rows/cols count in `user_config.h`. |
| A key does nothing, or two keys swap | Check the wire against the ✓ Check of the keys diagram; rows are listed top → bottom, columns left → right. |
| OLED stays black | Check SDA/SCL and 3V3. Some modules use address `0x3D` (`OLED_I2C_ADDR`). 1.3" SH1106 modules are not supported. |
| OLED stuck on "Aguardando Python" (*waiting for the bridge*) | Install the PC bridge, or set `ENABLE_PC_BRIDGE 0`. |
| `mynoupad.local` doesn't open | Use the IP address (serial monitor, OLED with the bridge disabled, or your router). Check the network is 2.4 GHz. |
| Volume knob goes the wrong way | `ENCODER_REVERSE 1`, or swap the CLK and DT wires. |
| Knob does nothing (bare EC11) | Middle pin C must go to GND; A/B to CLK/DT. |
| Wrong symbols typed by `STRING` | Set `KEYBOARD_LAYOUT` to your PC's layout. |
| OLED shows `WARN: n line(s)` | A macro line has a typo or an unsupported key. |
| Home Assistant does nothing | Token must start with `Bearer `; use the HA IP in `SECRET_HA_URL`; check `ENABLE_HOME_ASSISTANT 1`. |
| Pad pauses briefly every 30 s | Home Assistant is unreachable — fix the URL or set `ENABLE_HOME_ASSISTANT 0`. |
| RGB LED never lights | Board v1.1: `PIN_NEO_RGB 38`. |
| Motor doesn't vibrate | It needs the transistor driver; check the transistor legs (E-B-C vs C-B-E) and the diode direction. |
| Buzzer only clicks | It's an *active* buzzer; use a passive one. |

---

## Project layout

```
platformio.ini              build settings (board, partitions, libraries)
MynouPAD.ino                Arduino IDE entry point (code is in src/)
src/MynouPAD.cpp            firmware
src/config.h                hardware defaults (pins, keys, optional modules)
src/user_config.h.example   your hardware overrides -> copy to src/user_config.h
src/secrets.h.example       Wi-Fi / services -> copy to src/secrets.h
bridge/                     Windows volume bridge (sync_volume.py, install.ps1)
tools/gen_wiring.py         generates assets/wiring/*.svg from your config
assets/                     mascot, wiring diagrams, Studio screenshots
```

See [CHANGELOG.md](CHANGELOG.md) for version history.
