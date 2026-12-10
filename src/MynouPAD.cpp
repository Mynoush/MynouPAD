/**
 * ======================================================================================
 * MYNOUPAD S3 — MASTER CONSOLE v7.3
 * ======================================================================================
 * Hardware: ESP32-S3 Dual Core @ 240MHz
 * Flash: 16MB (9.9MB FFat partition for DuckyScripts & labels)
 * USB: TinyUSB Stack (HID + CDC) for simultaneous keyboard and media emulation
 * Display: SSD1306 OLED (128x64) via I2C bus
 *
 * Build: see platformio.ini (PlatformIO) or README "Option B: Arduino IDE".
 * Configuration: src/secrets.h (copy from src/secrets.h.example).
 * ======================================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Encoder.h>
#include <Adafruit_NeoPixel.h>
#include "USB.h"
#include "USBHIDConsumerControl.h"
#include "USBHIDKeyboard.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <FFat.h>
#include <ESPAsyncWebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "mbedtls/base64.h"
#include <map>
#include <vector>
#include "secrets.h"
#include "config.h"   // hardware: keys, pins and optional modules (override in user_config.h)

#define OLED_W       128
#define OLED_H       64
#define OLED_RST     -1

#define FIRMWARE_VERSION "7.3"

// Optional features (override in secrets.h). Defaults keep the v7.2 behaviour.
#ifndef ENABLE_HOME_ASSISTANT
#define ENABLE_HOME_ASSISTANT 1
#endif
#ifndef ENABLE_PC_BRIDGE
#define ENABLE_PC_BRIDGE 1
#endif
#ifndef ENABLE_BRIDGE_HOTKEY
#define ENABLE_BRIDGE_HOTKEY 0   // legacy: the bridge now starts at logon (bridge/install.ps1)
#endif
#ifndef SECRET_HA_URL
#define SECRET_HA_URL    "http://homeassistant.local:8123"
#endif
#ifndef SECRET_HA_TOKEN
#define SECRET_HA_TOKEN  ""
#endif
#ifndef SECRET_WEB_USER
#define SECRET_WEB_USER  "admin"
#endif
#ifndef SECRET_WEB_PASSWORD
#define SECRET_WEB_PASSWORD ""
#endif
// The pad types on your PC, so Studio and the API stay locked until a password is
// set. Set this to 1 in secrets.h only if you accept that anyone on your network
// can run keystrokes on your PC.
#ifndef STUDIO_ALLOW_NO_LOGIN
#define STUDIO_ALLOW_NO_LOGIN 0
#endif
// Studio answers only on its IP and mynoupad.local. If you reach the pad by another
// name (e.g. one your router gives it), add it here: "mynoupad.lan".
#ifndef STUDIO_EXTRA_HOST
#define STUDIO_EXTRA_HOST ""
#endif
#define HA_BASE_URL      SECRET_HA_URL

// Web requests that change state must carry this header. Browsers cannot add it
// cross-site without a CORS preflight (which this device does not answer), so a
// random web page cannot trigger macros on the pad.
#define API_GUARD_HEADER "X-MynouPAD"
#define LABEL_MAX_LEN    20

// Global objects
#if HAS_RGB_LED
Adafruit_NeoPixel pixels(1, PIN_NEO_RGB, NEO_GRB + NEO_KHZ800);
#endif
USBHIDConsumerControl ConsumerControl;
USBHIDKeyboard Keyboard;
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, OLED_RST);
ESP32Encoder encoder;
AsyncWebServer server(80);

const char* wifi_ssid     = SECRET_WIFI_SSID;
const char* wifi_password = SECRET_WIFI_PASSWORD;

bool wifiConnected        = false;
bool ffAtMounted          = false;

int volumeAtual           = 0;
bool isMuteActive         = false;
bool pythonBridgeActive   = false;
int vuBarsLevel           = 0;
int frameCounter          = 0;

String traceMacroFile     = "System Idle";
String traceMacroResult   = "Ready";
String lastFriendlyMacro  = "Pronto";
unsigned long traceTimer  = 0;

// Pending actions queued from AsyncWebServer to run safely on loop()
String pendingTriggerPath = "";
String pendingActionCmd   = "";
bool pendingHaSync        = false;
unsigned long lastHaSyncMs = 0;
const unsigned long HA_SYNC_INTERVAL_MS = 30000;

// Friendly label cache (key = "macro_9" / "combo_9")
std::map<String, String> labelOverrides;

// Keys (see config.h). Key numbers are 1..KEY_COUNT.
#if KEY_WIRING == KEY_WIRING_MATRIX
const int pins_matrix_rows[] = MATRIX_ROW_PINS;   // top -> bottom
const int pins_matrix_cols[] = MATRIX_COL_PINS;   // left -> right
static_assert(sizeof(pins_matrix_rows) / sizeof(int) == MATRIX_ROWS, "MATRIX_ROW_PINS must list MATRIX_ROWS pins");
static_assert(sizeof(pins_matrix_cols) / sizeof(int) == MATRIX_COLS, "MATRIX_COL_PINS must list MATRIX_COLS pins");
const int KEY_COUNT = MATRIX_ROWS * MATRIX_COLS;
// Numeric-keypad numbering: bottom-left = 1
inline int matrixKeyNumber(int r, int c) { return (MATRIX_ROWS - 1 - r) * MATRIX_COLS + c + 1; }
#else
const int pins_direct_keys[] = DIRECT_KEY_PINS;   // key 1, key 2, ...
const int KEY_COUNT = sizeof(pins_direct_keys) / sizeof(int);
static_assert(sizeof(pins_direct_keys) / sizeof(int) <= MAX_KEYS, "Too many keys: max 16");
#endif

bool state_lastKeys[MAX_KEYS + 1]           = { false };   // index = key number
unsigned long time_lastDebounce[MAX_KEYS + 1] = { 0 };
const int DEBOUNCE_MS = 35;

bool mdnsStarted              = false;
unsigned long lastWifiRetryMs = 0;
const unsigned long WIFI_RETRY_INTERVAL_MS = 30000;

long lastEncoderValue     = 0;
bool isComboModeActive    = false;
bool knobStateHistory     = false;

unsigned long timer_ledFlash  = 0;
unsigned long timer_volFlash  = 0;
unsigned long timer_vibration = 0;
int state_vibration           = 0;

int attempts_autoStart    = 0;
const int MAX_RETRY_AUTO  = 3;
unsigned long bootTimerTimestamp = 0;
unsigned long lastRetryTimestamp = 0;

// OLED Menu & Long Press
bool isMenuMode           = false;
int menuSelectedIndex     = 0;
int menuScrollOffset      = 0;
String menuItems[MAX_KEYS * 2];
int menuCount             = 0;
unsigned long menuTimeoutTimer = 0;
bool ignoreNextKnobRelease     = false;
unsigned long timer_knobPress  = 0;
bool isKnobBeingLongPressed    = false;
const int KNOB_LONG_PRESS_MS   = 600;

// --------------------------------------------------------------------------------------
// Optional-module helpers: calls become no-ops when a module is disabled in config.h
// --------------------------------------------------------------------------------------
void ledSet(uint8_t r, uint8_t g, uint8_t b) {
#if HAS_RGB_LED
    pixels.setPixelColor(0, r, g, b);
    pixels.show();
#endif
}
void buzz(unsigned int freq, unsigned long ms) {
#if HAS_BUZZER
    tone(PIN_BUZZER, freq, ms);
#endif
}
void buzzBlocking(unsigned int freq, unsigned long ms) {
#if HAS_BUZZER
    tone(PIN_BUZZER, freq); delay(ms); noTone(PIN_BUZZER);
#endif
}
void motorSet(bool on) {
#if HAS_MOTOR
    digitalWrite(PIN_MOTOR, on ? HIGH : LOW);
#endif
}

// --------------------------------------------------------------------------------------
// Official Mascot SVG (pixel-perfect match of drawFace() OLED boot animation)
// --------------------------------------------------------------------------------------
const char mascot_svg[] PROGMEM = R"rawliteral(<svg xmlns="http://www.w3.org/2000/svg" viewBox="27.5 -0.5 72 72" width="128" height="128"><rect x="28.5" y="0.5" width="70" height="70" rx="18" fill="#0c141e" fill-opacity="0.78" stroke="#eaecee" stroke-opacity="0.28" stroke-width="1.5"/><rect x="41" y="19" width="12" height="12" rx="1.5" fill="#7aa2be"/><rect x="74" y="19" width="12" height="12" rx="1.5" fill="#7aa2be"/><rect x="52" y="48" width="25" height="4" fill="#eaecee"/><polygon points="43,40 47,40 56,52 52,52" fill="#eaecee"/><polygon points="81,40 85,40 76,52 72,52" fill="#eaecee"/></svg>)rawliteral";

// --------------------------------------------------------------------------------------
// MynouPAD Studio v7.3 Web UI — Home Assistant Frosted Glass Dark Theme
// --------------------------------------------------------------------------------------
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>MynouPAD Studio v7.3</title>
<link rel="icon" type="image/svg+xml" href="/mascot.svg?v=7.3">
<link rel="shortcut icon" type="image/svg+xml" href="data:image/svg+xml;utf8,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='27.5 -0.5 72 72'%3E%3Crect x='28.5' y='0.5' width='70' height='70' rx='18' fill='%230c141e' fill-opacity='0.78' stroke='%23eaecee' stroke-opacity='0.28' stroke-width='1.5'/%3E%3Crect x='41' y='19' width='12' height='12' rx='1.5' fill='%237aa2be'/%3E%3Crect x='74' y='19' width='12' height='12' rx='1.5' fill='%237aa2be'/%3E%3Crect x='52' y='48' width='25' height='4' fill='%23eaecee'/%3E%3Cpolygon points='43,40 47,40 56,52 52,52' fill='%23eaecee'/%3E%3Cpolygon points='81,40 85,40 76,52 72,52' fill='%23eaecee'/%3E%3C/svg%3E">
<link rel="apple-touch-icon" href="/mascot.svg?v=7.3">
<style>
:root{
  --bg-fallback:radial-gradient(1100px 620px at 14% 8%,rgba(122,162,190,.24),transparent 60%),radial-gradient(900px 540px at 88% 12%,rgba(41,66,84,.38),transparent 62%),linear-gradient(155deg,#02060b 0%,#0b1520 52%,#040a11 100%);
  --glass-bg:rgba(2,6,11,.18);
  --glass-ctrl:rgba(12,20,30,.38);
  --glass-ctrl-hover:rgba(12,20,30,.54);
  --glass-blur:blur(10px) saturate(1.25);
  --bar-blur:blur(20px) saturate(1.3);
  --glass-border:0.5px solid rgba(234,235,238,.22);
  --glass-inset:3px 3px 0.5px -3.5px rgba(255,255,255,.30) inset,-2px -2px 0.5px -2px rgba(255,255,255,.20) inset,0 0 8px 1px rgba(255,255,255,.06) inset,0 0 2px 0 rgba(0,0,0,.18);
  --glass-shadow:var(--glass-inset),0 14px 38px rgba(0,0,0,.34),0 2px 10px rgba(0,0,0,.24);
  --badge-shadow:var(--glass-inset),0 3px 10px rgba(0,0,0,.22);
  --text:rgba(234,235,238,.98);--muted:rgba(234,235,238,.72);
  --accent:rgb(122,162,190);--accent-light:rgb(172,196,212);
  --ok:rgb(118,214,152);--warn:rgb(255,219,117);--err:rgb(234,114,135);--combo:#ffab40;
  --radius:18px;--mono:ui-monospace,SFMono-Regular,Menlo,Monaco,Consolas,monospace;
}
*{box-sizing:border-box;margin:0;padding:0}
body{
  background:url('https://cdn.jsdelivr.net/gh/wessamlauf/homeassistant-frosted-glass-themes@refs/heads/main/themes/frosted-glass-dark-background.jpg') center/cover no-repeat fixed,var(--bg-fallback);
  background-color:#02060b;color:var(--text);
  font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Helvetica,Arial,sans-serif;
  -webkit-font-smoothing:antialiased;min-height:100vh;padding:24px
}
.shell{max-width:1180px;margin:0 auto;display:flex;flex-direction:column;gap:18px}
.topbar{
  display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:14px;
  background:rgba(2,6,11,.14);backdrop-filter:var(--bar-blur);-webkit-backdrop-filter:var(--bar-blur);
  border:var(--glass-border);box-shadow:var(--glass-shadow);border-radius:var(--radius);padding:16px 22px
}
.brand{display:flex;align-items:center;gap:13px}
.mascot-logo{width:46px;height:46px;flex-shrink:0;filter:drop-shadow(0 6px 14px rgba(0,0,0,.45))}
.mascot-logo .eye-l{transform-box:fill-box;transform-origin:center;animation:blinkEye 4.2s infinite}
@keyframes blinkEye{0%,45%,51%,100%{transform:scaleY(1)}48%{transform:scaleY(.16)}}
.brand h1{font-size:19px;font-weight:500;letter-spacing:.3px}
.brand small{display:block;color:var(--muted);font-size:12px}
.pills{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
.pill{
  display:inline-flex;align-items:center;gap:7px;background:rgba(255,255,255,.06);
  backdrop-filter:var(--glass-blur);-webkit-backdrop-filter:var(--glass-blur);
  border:var(--glass-border);box-shadow:var(--badge-shadow);border-radius:999px;padding:7px 13px;font-size:12px;color:var(--text)
}
.dot{width:8px;height:8px;border-radius:50%;background:var(--muted)}
.dot.ok{background:var(--ok);box-shadow:0 0 8px var(--ok)}
.dot.warn{background:var(--warn);box-shadow:0 0 8px var(--warn)}
.ha-link{text-decoration:none;color:var(--text);background:rgba(122,162,190,.28);font-weight:600;transition:.15s}
.ha-link:hover{background:rgba(122,162,190,.42)}
.grid-main{display:grid;grid-template-columns:420px 1fr;gap:18px}
@media(max-width:960px){.grid-main{grid-template-columns:1fr}}
.card{
  background:var(--glass-bg);backdrop-filter:var(--glass-blur);-webkit-backdrop-filter:var(--glass-blur);
  border:var(--glass-border);box-shadow:var(--glass-shadow);border-radius:var(--radius);
  padding:20px;display:flex;flex-direction:column;gap:16px
}
.card-title{display:flex;justify-content:space-between;align-items:center;font-size:12px;text-transform:uppercase;letter-spacing:1.3px;color:var(--muted);font-weight:600}
.mode-switch{
  display:grid;grid-template-columns:1fr 1fr;gap:8px;background:var(--glass-ctrl);
  padding:5px;border-radius:14px;border:var(--glass-border);box-shadow:var(--glass-inset)
}
.mode-btn{border:none;background:transparent;color:var(--muted);padding:9px;border-radius:10px;font-weight:600;font-size:12px;cursor:pointer;text-transform:uppercase;letter-spacing:.7px;transition:.15s}
.mode-btn.active-macro{background:rgba(122,162,190,.26);color:var(--text);box-shadow:var(--badge-shadow);border:var(--glass-border)}
.mode-btn.active-combo{background:rgba(255,171,64,.22);color:var(--combo);box-shadow:var(--badge-shadow);border:0.5px solid rgba(255,171,64,.42)}
.pad-wrap{display:flex;flex-direction:column;gap:12px}
.knob-row{
  display:flex;align-items:center;justify-content:space-between;gap:12px;
  background:rgba(255,255,255,.06);border:var(--glass-border);box-shadow:var(--glass-inset);
  border-radius:14px;padding:12px 14px
}
.knob-dial{
  width:44px;height:44px;border-radius:50%;background:rgba(12,20,30,.55);
  border:var(--glass-border);box-shadow:var(--badge-shadow);
  display:grid;place-items:center;font-size:11px;font-weight:700;color:var(--accent-light);flex-shrink:0
}
.media-btns{display:flex;gap:6px}
.mini-btn{
  background:rgba(255,255,255,.08);border:var(--glass-border);box-shadow:var(--glass-inset);
  color:var(--text);padding:7px 10px;border-radius:10px;font-size:12px;font-weight:600;cursor:pointer;transition:.15s
}
.mini-btn:hover{background:rgba(122,162,190,.24);border-color:rgba(172,196,212,.45)}
.matrix{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}
.keycap{
  position:relative;background:rgba(255,255,255,.07);border:var(--glass-border);box-shadow:var(--badge-shadow);
  border-radius:14px;padding:12px 10px;min-height:88px;display:flex;flex-direction:column;justify-content:space-between;
  cursor:pointer;text-align:left;color:var(--text);transition:.15s
}
.keycap:hover{background:rgba(255,255,255,.12);transform:translateY(-1px)}
.keycap.selected{background:rgba(122,162,190,.24);border-color:rgba(172,196,212,.58);box-shadow:var(--glass-inset),0 0 18px rgba(122,162,190,.26)}
.keycap.combo-mode.selected{background:rgba(255,171,64,.18);border-color:rgba(255,171,64,.55);box-shadow:var(--glass-inset),0 0 18px rgba(255,171,64,.22)}
.keycap.has-file::after{content:'';position:absolute;top:10px;right:10px;width:7px;height:7px;border-radius:50%;background:var(--ok);box-shadow:0 0 6px var(--ok)}
.keycap.combo-mode.has-file::after{background:var(--combo);box-shadow:0 0 6px var(--combo)}
.key-num{font-family:var(--mono);font-size:10px;color:var(--muted);font-weight:700}
.key-lbl{font-size:12px;font-weight:600;line-height:1.25;word-break:break-word;margin-top:4px}
.key-sz{font-family:var(--mono);font-size:10px;color:var(--muted);margin-top:6px}
.field{display:flex;flex-direction:column;gap:6px}
.field label{font-size:12px;color:var(--muted);font-weight:500}
.input{
  background:var(--glass-ctrl);border:var(--glass-border);box-shadow:var(--glass-inset);
  color:var(--text);border-radius:12px;padding:11px 13px;font-size:14px;outline:none;width:100%;transition:.15s
}
.input:hover{background:var(--glass-ctrl-hover)}
.input:focus,textarea:focus{border-color:var(--accent)}
.chips{display:flex;flex-wrap:wrap;gap:6px}
.chip{
  background:rgba(255,255,255,.08);border:var(--glass-border);box-shadow:var(--glass-inset);
  color:var(--muted);padding:5px 10px;border-radius:999px;font-family:var(--mono);font-size:11px;cursor:pointer;transition:.15s
}
.chip:hover{color:var(--text);background:rgba(122,162,190,.24)}
textarea.editor{
  width:100%;min-height:240px;background:rgba(2,6,11,.56);border:var(--glass-border);
  border-left:3px solid var(--accent);box-shadow:var(--glass-inset);border-radius:12px;
  padding:14px;color:rgb(164,209,255);font-family:var(--mono);font-size:13.5px;line-height:1.6;resize:vertical;outline:none
}
.actions{display:flex;flex-wrap:wrap;gap:10px}
.btn{
  border:var(--glass-border);box-shadow:var(--badge-shadow);border-radius:12px;padding:12px 18px;
  font-weight:600;font-size:13px;cursor:pointer;display:inline-flex;align-items:center;gap:8px;transition:.15s
}
.btn-primary{background:rgba(122,162,190,.34);color:var(--text);flex:1;justify-content:center}
.btn-run{background:rgba(118,214,152,.18);color:var(--ok);border-color:rgba(118,214,152,.35)}
.btn-del{background:rgba(234,114,135,.16);color:var(--err);border-color:rgba(234,114,135,.32)}
.btn:hover{filter:brightness(1.15);transform:translateY(-1px)}
.statusbar{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}
@media(max-width:800px){.statusbar{grid-template-columns:repeat(2,1fr)}}
.stat{
  background:var(--glass-bg);backdrop-filter:var(--glass-blur);-webkit-backdrop-filter:var(--glass-blur);
  border:var(--glass-border);box-shadow:var(--glass-shadow);border-radius:16px;padding:13px 16px
}
.stat small{display:block;color:var(--muted);font-size:11px;text-transform:uppercase;letter-spacing:.7px}
.stat strong{display:block;margin-top:4px;font-size:15px;font-family:var(--mono);font-weight:600}
.toast{
  position:fixed;bottom:20px;right:20px;background:rgba(2,6,11,.86);
  backdrop-filter:blur(18px) saturate(1.2);-webkit-backdrop-filter:blur(18px) saturate(1.2);
  border:var(--glass-border);box-shadow:var(--glass-shadow);color:var(--text);
  padding:11px 16px;border-radius:14px;font-size:13px;font-weight:600;opacity:0;transform:translateY(10px);transition:.2s;pointer-events:none
}
.toast.show{opacity:1;transform:translateY(0)}
</style>
</head>
<body>
<div class="shell">
  <header class="topbar">
    <div class="brand">
      <svg class="mascot-logo" viewBox="27.5 -0.5 72 72" aria-label="MynouPAD Mascot">
        <rect x="28.5" y="0.5" width="70" height="70" rx="18" fill="#0c141e" fill-opacity="0.78" stroke="#eaecee" stroke-opacity="0.28" stroke-width="1.5"/>
        <rect class="eye-l" x="41" y="19" width="12" height="12" rx="1.5" fill="#7aa2be"/>
        <rect x="74" y="19" width="12" height="12" rx="1.5" fill="#7aa2be"/>
        <rect x="52" y="48" width="25" height="4" fill="#eaecee"/>
        <polygon points="43,40 47,40 56,52 52,52" fill="#eaecee"/>
        <polygon points="81,40 85,40 76,52 72,52" fill="#eaecee"/>
      </svg>
      <div>
        <h1>MynouPAD Studio <span style="color:var(--accent-light)">v7.3</span></h1>
        <small id="subline">ESP32-S3 TinyUSB HID + Home Assistant Frosted Glass Console</small>
      </div>
    </div>
    <div class="pills">
      <span class="pill"><span class="dot" id="dot-wifi"></span><span id="pill-wifi">Wi-Fi...</span></span>
      <span class="pill" id="pill-bridge"><span class="dot" id="dot-py"></span><span id="pill-py">Python Bridge...</span></span>
      <span class="pill" id="pill-vol">Vol: --%</span>
      <a class="pill ha-link" id="ha-link" href="#" target="_blank">Home Assistant ↗</a>
    </div>
  </header>

  <section class="statusbar">
    <div class="stat"><small>Última Ação</small><strong id="st-macro">--</strong></div>
    <div class="stat"><small>Resultado</small><strong id="st-result">--</strong></div>
    <div class="stat"><small>Flash FFat</small><strong id="st-ffat">--</strong></div>
    <div class="stat"><small>Uptime</small><strong id="st-up">--</strong></div>
  </section>

  <main class="grid-main">
    <section class="card">
      <div class="card-title">
        <span id="keys-title">Teclas</span>
        <span id="mode-badge" style="color:var(--accent)">MACRO NORMAL</span>
      </div>
      <div class="mode-switch" id="mode-switch">
        <button type="button" id="m-macro" class="mode-btn active-macro" onclick="setMode('macro')">Normal</button>
        <button type="button" id="m-combo" class="mode-btn" onclick="setMode('combo')">Combo (Knob)</button>
      </div>
      <div class="knob-row" id="knob-row">
        <div style="display:flex;align-items:center;gap:10px">
          <div class="knob-dial" id="knob-vol">--%</div>
          <div>
            <div style="font-size:13px;font-weight:700">Rotary Encoder</div>
            <div style="font-size:11px;color:var(--muted)">Volume / Mute / Long-press Menu</div>
          </div>
        </div>
        <div class="media-btns">
          <button type="button" class="mini-btn" onclick="sendAction('vol_down')">Vol-</button>
          <button type="button" class="mini-btn" onclick="sendAction('mute')">Mute</button>
          <button type="button" class="mini-btn" onclick="sendAction('vol_up')">Vol+</button>
          <button type="button" class="mini-btn" onclick="sendAction('beep')">Beep</button>
        </div>
      </div>
      <div class="pad-wrap">
        <div class="matrix" id="matrix"></div>
      </div>
    </section>

    <section class="card">
      <div class="card-title">
        <span id="editor-title">Editor • Tecla 9 (Macro)</span>
        <span id="file-badge" style="font-family:var(--mono);font-size:11px">/macro_9.txt</span>
      </div>
      <div class="field">
        <label for="label-input">Nome Amigável (OLED + Painel)</label>
        <input id="label-input" class="input" placeholder="Ex: Alternar Monitor">
      </div>
      <div class="field">
        <label>Inserir Comando Rápido</label>
        <div class="chips">
          <button type="button" class="chip" onclick="ins('CTRL ALT F12')">CTRL ALT F12</button>
          <button type="button" class="chip" onclick="ins('GUI r')">GUI r</button>
          <button type="button" class="chip" onclick="ins('HA_TOGGLE light.desk_lamp')">HA_TOGGLE</button>
          <button type="button" class="chip" onclick="ins('HA_SERVICE scene.turn_on scene.work')">HA_SERVICE</button>
          <button type="button" class="chip" onclick="ins('DELAY 150')">DELAY 150</button>
          <button type="button" class="chip" onclick="ins('STRING ')">STRING</button>
          <button type="button" class="chip" onclick="ins('ENTER')">ENTER</button>
        </div>
      </div>
      <div class="field">
        <label for="editor">Script DuckyScript</label>
        <textarea id="editor" class="editor" spellcheck="false" placeholder="Digite os comandos (1 por linha)...&#10;Ex: CTRL ALT F12"></textarea>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-primary" onclick="saveCurrent()">Salvar na Flash</button>
        <button type="button" class="btn btn-run" onclick="triggerCurrent()">▶ Testar Agora</button>
        <button type="button" class="btn btn-del" onclick="clearCurrent()">Limpar</button>
      </div>
    </section>
  </main>
</div>
<div class="toast" id="toast"></div>
<script>
let LAYOUT=[[7,8,9],[4,5,6],[1,2,3]];
let curBtn='1', curMode='macro', statusData={macros:{},labels:{}};
function applyHardware(hw){
  if(!hw) return;
  if(Array.isArray(hw.layout)&&hw.layout.length) LAYOUT=hw.layout;
  const keys=LAYOUT.flat().map(String);
  if(!keys.includes(curBtn)){ curBtn=keys[0]; loadEditor(); }
  const cols=Math.max(...LAYOUT.map(r=>r.length));
  const box=document.getElementById('matrix');
  box.style.gridTemplateColumns=`repeat(${cols},1fr)`;
  document.getElementById('keys-title').textContent=
    `Teclas (${keys.length}) • ${hw.wiring==='direct'?'ligação direta':`matriz ${LAYOUT.length}×${cols}`}`;
  const enc=hw.encoder!==false;
  document.getElementById('mode-switch').style.display=enc?'':'none';
  document.getElementById('knob-vol').parentElement.style.display=enc?'':'none';
  if(!enc&&curMode==='combo') setMode('macro');
  document.getElementById('pill-bridge').style.display=hw.pc_bridge===false?'none':'';
  document.getElementById('ha-link').style.display=hw.home_assistant===false?'none':'';
}

const API_HDR={'X-MynouPAD':'1'};
function esc(s){
  return String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}
function apiPost(url,params){
  return fetch(url,{method:'POST',headers:API_HDR,body:new URLSearchParams(params)});
}
function toast(msg){
  const t=document.getElementById('toast');
  t.textContent=msg; t.classList.add('show');
  setTimeout(()=>t.classList.remove('show'),2200);
}
function fmtUptime(s){
  const h=Math.floor(s/3600), m=Math.floor((s%3600)/60), sec=s%60;
  return h>0 ? `${h}h ${m}m` : `${m}m ${sec}s`;
}
function renderMatrix(){
  const box=document.getElementById('matrix');
  box.innerHTML='';
  LAYOUT.flat().map(String).forEach(k=>{
    const id=`${curMode}_${k}`;
    const sz=(statusData.macros||{})[id]||0;
    const lbl=(statusData.labels||{})[id]||(sz>0?id:'Livre');
    const b=document.createElement('button');
    b.type='button';
    b.className=`keycap ${curMode==='combo'?'combo-mode':''} ${k===curBtn?'selected':''} ${sz>0?'has-file':''}`;
    b.onclick=()=>selectKey(k);
    b.innerHTML=`<div class="key-num">TECLA ${k}</div><div class="key-lbl">${esc(lbl)}</div><div class="key-sz">${sz>0?sz+' B':'vazio'}</div>`;
    box.appendChild(b);
  });
}
async function fetchStatus(){
  try{
    const r=await fetch('/api/status');
    if(!r.ok) return;
    statusData=await r.json();
    applyHardware(statusData.hw);
    if(statusData.ha_url) document.getElementById('ha-link').href=statusData.ha_url;
    document.getElementById('dot-wifi').className='dot ok';
    document.getElementById('pill-wifi').textContent=`${statusData.ip} (${statusData.rssi} dBm)`;
    document.getElementById('dot-py').className='dot '+(statusData.python_bridge?'ok':'warn');
    document.getElementById('pill-py').textContent=statusData.python_bridge?'Python Bridge ON':'Aguardando Bridge';
    const vText=statusData.muted?'MUTE':`${statusData.volume}%`;
    document.getElementById('pill-vol').textContent=`Vol: ${vText}`;
    document.getElementById('knob-vol').textContent=vText;
    document.getElementById('st-macro').textContent=statusData.last_macro||'--';
    document.getElementById('st-result').textContent=statusData.last_result||'--';
    const kb=((statusData.ffat_used||0)/1024).toFixed(1), totMb=((statusData.ffat_total||0)/1048576).toFixed(1);
    document.getElementById('st-ffat').textContent=`${kb} KB / ${totMb} MB`;
    document.getElementById('st-up').textContent=fmtUptime(statusData.uptime_s||0);
    renderMatrix();
  }catch(e){}
}
async function loadEditor(){
  const id=`${curMode}_${curBtn}`;
  document.getElementById('editor-title').textContent=`Editor • Tecla ${curBtn} (${curMode==='combo'?'Combo':'Macro'})`;
  document.getElementById('file-badge').textContent=`/${id}.txt`;
  document.getElementById('label-input').value=(statusData.labels||{})[id]||'';
  const ed=document.getElementById('editor');
  try{
    const r=await fetch(`/get_macro?btn=${curBtn}&mode=${curMode}`);
    ed.value=(r.status===200)?await r.text():'';
  }catch(e){ ed.value=''; }
}
function selectKey(k){ curBtn=k; renderMatrix(); loadEditor(); }
function setMode(m){
  curMode=m;
  document.getElementById('m-macro').className='mode-btn '+(m==='macro'?'active-macro':'');
  document.getElementById('m-combo').className='mode-btn '+(m==='combo'?'active-combo':'');
  const mb=document.getElementById('mode-badge');
  mb.textContent=m==='combo'?'MODO COMBO (KNOB)':'MACRO NORMAL';
  mb.style.color=m==='combo'?'var(--combo)':'var(--accent)';
  renderMatrix(); loadEditor();
}
function ins(txt){
  const ed=document.getElementById('editor');
  const val=ed.value.trim();
  ed.value=val ? val+'\n'+txt : txt;
  ed.focus();
}
async function saveCurrent(){
  const script=document.getElementById('editor').value;
  const label=document.getElementById('label-input').value.trim();
  const params={btn:curBtn,script};
  if(curMode==='combo') params.isCombo='true';
  const r1=await apiPost('/save',params);
  const r2=await apiPost('/api/labels',{key:`${curMode}_${curBtn}`,label});
  await fetchStatus();
  toast(r1.ok&&r2.ok ? `Salvo: ${curMode}_${curBtn}` : 'Erro ao salvar (flash indisponível?)');
}
async function clearCurrent(){
  document.getElementById('editor').value='';
  await saveCurrent();
}
async function triggerCurrent(){
  const r=await apiPost('/api/trigger',{btn:curBtn,mode:curMode});
  if(r.ok) toast(`Executado: ${curMode}_${curBtn}`);
  setTimeout(fetchStatus,300);
}
async function sendAction(cmd){
  await apiPost('/api/action',{cmd});
  setTimeout(fetchStatus,250);
}
document.getElementById('label-input').addEventListener('input', ({target}) => {
  const chars = Array.from(target.value);
  if (chars.length > 20) target.value = chars.slice(0, 20).join('');
});
window.onload=async()=>{ await fetchStatus(); await loadEditor(); setInterval(fetchStatus,3000); };
</script>
</body>
</html>
)rawliteral";

// --------------------------------------------------------------------------------------
// Friendly Labels & Flash Persistence
// --------------------------------------------------------------------------------------
// Return the byte length of the first 20 complete Unicode code points.
static size_t labelPrefixBytes(const String& label) {
    size_t offset = 0;
    for (size_t chars = 0; chars < LABEL_MAX_LEN && offset < label.length(); ++chars) {
        const uint8_t lead = label[offset];
        size_t width;
        if (lead < 0x80) width = 1;
        else if (lead >= 0xC2 && lead <= 0xDF) width = 2;
        else if (lead >= 0xE0 && lead <= 0xEF) width = 3;
        else if (lead >= 0xF0 && lead <= 0xF4) width = 4;
        else break;
        if (width > label.length() - offset) break;

        for (size_t i = 1; i < width; ++i) {
            const uint8_t next = label[offset + i];
            if (next < 0x80 || next > 0xBF) return offset;
            // Exclude overlong encodings, surrogates and values above U+10FFFF.
            if (i == 1 && ((lead == 0xE0 && next < 0xA0) || (lead == 0xED && next >= 0xA0) ||
                           (lead == 0xF0 && next < 0x90) || (lead == 0xF4 && next > 0x8F))) return offset;
        }
        offset += width;
    }
    return offset;
}

void loadLabelsFromFFat() {
    labelOverrides.clear();
    if (!ffAtMounted || !FFat.exists("/labels.json")) return;
    File f = FFat.open("/labels.json", "r");
    if (!f) return;
    JsonDocument doc;
    if (!deserializeJson(doc, f)) {
        for (JsonPair kv : doc.as<JsonObject>()) {
            String val = kv.value().as<String>();
            val.trim();
            if (val.length() > 0) labelOverrides[String(kv.key().c_str())] = val;
        }
    }
    f.close();
}

void saveLabelsToFFat() {
    if (!ffAtMounted) return;
    JsonDocument doc;
    for (const auto& kv : labelOverrides) {
        doc[kv.first] = kv.second;
    }
    File f = FFat.open("/labels.json", "w");
    if (f) {
        serializeJson(doc, f);
        f.close();
    }
}

String traduzirNome(String fileName) {
    fileName.replace(".txt", "");
    if (fileName.startsWith("/")) fileName = fileName.substring(1);

    auto it = labelOverrides.find(fileName);
    if (it != labelOverrides.end() && it->second.length() > 0) {
        return it->second;
    }

    return fileName;
}

// --------------------------------------------------------------------------------------
// Multi-Modifier DuckyScript Engine
// --------------------------------------------------------------------------------------
uint8_t mapSpecialKey(const String& tok) {
    if (tok == "ENTER" || tok == "RETURN") return KEY_RETURN;
    if (tok == "TAB")   return KEY_TAB;
    if (tok == "ESC" || tok == "ESCAPE") return KEY_ESC;
    if (tok == "SPACE") return KEY_SPACE;
    if (tok == "BACKSPACE" || tok == "BKSP") return KEY_BACKSPACE;
    if (tok == "DELETE" || tok == "DEL") return KEY_DELETE;
    if (tok == "INSERT" || tok == "INS") return KEY_INSERT;
    if (tok == "HOME")  return KEY_HOME;
    if (tok == "END")   return KEY_END;
    if (tok == "PAGEUP" || tok == "PGUP") return KEY_PAGE_UP;
    if (tok == "PAGEDOWN" || tok == "PGDN") return KEY_PAGE_DOWN;
    if (tok == "UP" || tok == "UPARROW") return KEY_UP_ARROW;
    if (tok == "DOWN" || tok == "DOWNARROW") return KEY_DOWN_ARROW;
    if (tok == "LEFT" || tok == "LEFTARROW") return KEY_LEFT_ARROW;
    if (tok == "RIGHT" || tok == "RIGHTARROW") return KEY_RIGHT_ARROW;
    if (tok == "PRINTSCREEN" || tok == "PRTSC") return KEY_PRINT_SCREEN;
    if (tok == "PAUSE" || tok == "BREAK") return KEY_PAUSE;
    if (tok == "CAPSLOCK") return KEY_CAPS_LOCK;
    if (tok == "NUMLOCK") return KEY_NUM_LOCK;
    if (tok == "SCROLLLOCK") return KEY_SCROLL_LOCK;

    if (tok.startsWith("F") && tok.length() >= 2 && tok.length() <= 3) {
        int fn = tok.substring(1).toInt();
        if (fn >= 1 && fn <= 12) return KEY_F1 + (fn - 1);
        if (fn >= 13 && fn <= 24) return KEY_F13 + (fn - 13);
    }
    return 0;
}

bool callHomeAssistantService(const String& servicePath, const String& entityId) {
    if (!ENABLE_HOME_ASSISTANT) return false;
    if (WiFi.status() != WL_CONNECTED) return false;
    HTTPClient http;
    http.setConnectTimeout(1500);
    http.setTimeout(1500);
    String url = String(HA_BASE_URL) + "/api/services/" + servicePath;
    if (!http.begin(url)) return false;
    http.addHeader("Authorization", SECRET_HA_TOKEN);
    http.addHeader("Content-Type", "application/json");
    String payload = entityId.length() > 0 ? ("{\"entity_id\": \"" + entityId + "\"}") : "{}";
    int code = http.POST(payload);
    http.end();
    return (code >= 200 && code < 300);
}

// Returns false when the line was not recognised or a Home Assistant call failed.
bool processarLinhaDucky(String linha) {
    linha.trim();
    if (linha.length() == 0 || linha == "REM" || linha.startsWith("REM ")) return true;

    if (linha.startsWith("HA_TOGGLE ")) {
        String entity = linha.substring(10);
        entity.trim();
        return callHomeAssistantService("homeassistant/toggle", entity);
    }

    if (linha.startsWith("HA_SERVICE ")) {
        String rest = linha.substring(11);
        rest.trim();
        int sp = rest.indexOf(' ');
        String svc = (sp > 0) ? rest.substring(0, sp) : rest;
        String ent = (sp > 0) ? rest.substring(sp + 1) : "";
        ent.trim();
        svc.replace(".", "/");
        return callHomeAssistantService(svc, ent);
    }

    if (linha.startsWith("STRING ")) {
        Keyboard.print(linha.substring(7));
        return true;
    }

    if (linha.startsWith("DELAY ")) {
        delay(linha.substring(6).toInt());
        return true;
    }

    String upperLine = linha;
    upperLine.toUpperCase();
    if (upperLine == "VOLUME_UP" || upperLine == "VOL_UP") {
        ConsumerControl.press(CONSUMER_CONTROL_VOLUME_INCREMENT);
        ConsumerControl.release();
        return true;
    }
    if (upperLine == "VOLUME_DOWN" || upperLine == "VOL_DOWN") {
        ConsumerControl.press(CONSUMER_CONTROL_VOLUME_DECREMENT);
        ConsumerControl.release();
        return true;
    }
    if (upperLine == "MUTE" || upperLine == "VOLUME_MUTE") {
        ConsumerControl.press(CONSUMER_CONTROL_MUTE);
        ConsumerControl.release();
        return true;
    }

    // Tokenize combo/key sequence separated by spaces or '+'
    String norm = linha;
    norm.replace("+", " ");
    bool hasModifier = false;
    bool pressedAny  = false;
    bool unknownTok  = false;

    int start = 0;
    while (start < (int)norm.length()) {
        while (start < (int)norm.length() && norm[start] == ' ') start++;
        if (start >= (int)norm.length()) break;
        int end = norm.indexOf(' ', start);
        if (end < 0) end = norm.length();
        String rawTok = norm.substring(start, end);
        String tok = rawTok;
        tok.toUpperCase();
        start = end + 1;

        if (tok == "CTRL" || tok == "CONTROL" || tok == "LCTRL") {
            Keyboard.press(KEY_LEFT_CTRL);
            hasModifier = true; pressedAny = true;
        } else if (tok == "RCTRL") {
            Keyboard.press(KEY_RIGHT_CTRL);
            hasModifier = true; pressedAny = true;
        } else if (tok == "ALT" || tok == "LALT") {
            Keyboard.press(KEY_LEFT_ALT);
            hasModifier = true; pressedAny = true;
        } else if (tok == "RALT" || tok == "ALTGR") {
            Keyboard.press(KEY_RIGHT_ALT);
            hasModifier = true; pressedAny = true;
        } else if (tok == "SHIFT" || tok == "LSHIFT") {
            Keyboard.press(KEY_LEFT_SHIFT);
            hasModifier = true; pressedAny = true;
        } else if (tok == "RSHIFT") {
            Keyboard.press(KEY_RIGHT_SHIFT);
            hasModifier = true; pressedAny = true;
        } else if (tok == "GUI" || tok == "WIN" || tok == "WINDOWS" || tok == "SUPER") {
            Keyboard.press(KEY_LEFT_GUI);
            hasModifier = true; pressedAny = true;
        } else {
            uint8_t special = mapSpecialKey(tok);
            if (special != 0) {
                Keyboard.press(special);
                pressedAny = true;
            } else if (rawTok.length() == 1) {
                char ch = hasModifier ? (char)tolower(rawTok[0]) : rawTok[0];
                Keyboard.press((uint8_t)ch);
                pressedAny = true;
            } else {
                unknownTok = true;
            }
        }
    }

    if (pressedAny) {
        delay(95);
        Keyboard.releaseAll();
    }
    return pressedAny && !unknownTok;
}

bool executarArquivoDucky(String fileName) {
    String fullPath = fileName.startsWith("/") ? fileName : "/" + fileName;
    File scriptFile = FFat.open(fullPath, "r");

    if (!scriptFile || scriptFile.size() == 0) {
        if (scriptFile) scriptFile.close();
        traceMacroResult = "NOT FOUND/EMPTY";
        traceMacroFile = fullPath;
        traceTimer = millis();
        return false;
    }

    traceMacroResult = "EXECUTING...";
    traceMacroFile = fullPath;
    lastFriendlyMacro = traduzirNome(fullPath);
    traceTimer = millis();
    int failedLines = 0;
    while (scriptFile.available()) {
        if (!processarLinhaDucky(scriptFile.readStringUntil('\n'))) failedLines++;
    }
    scriptFile.close();
    traceMacroResult = (failedLines == 0) ? "SUCCESS" : ("WARN: " + String(failedLines) + " line(s)");
    pendingHaSync = true;
    return true;
}

// --------------------------------------------------------------------------------------
// Home Assistant Telemetry Sync (Executed asynchronously in loop)
// --------------------------------------------------------------------------------------
void syncHomeAssistantStatus() {
    if (!ENABLE_HOME_ASSISTANT) return;
    if (WiFi.status() != WL_CONNECTED) return;

    JsonDocument doc;
    doc["state"] = lastFriendlyMacro;
    JsonObject attrs = doc["attributes"].to<JsonObject>();
    attrs["friendly_name"]  = "MynouPAD S3 Console";
    attrs["entity_picture"] = "data:image/svg+xml;utf8,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='27.5 -0.5 72 72'%3E%3Crect x='28.5' y='0.5' width='70' height='70' rx='18' fill='%230c141e' fill-opacity='0.78' stroke='%23eaecee' stroke-opacity='0.28' stroke-width='1.5'/%3E%3Crect x='41' y='19' width='12' height='12' rx='1.5' fill='%237aa2be'/%3E%3Crect x='74' y='19' width='12' height='12' rx='1.5' fill='%237aa2be'/%3E%3Crect x='52' y='48' width='25' height='4' fill='%23eaecee'/%3E%3Cpolygon points='43,40 47,40 56,52 52,52' fill='%23eaecee'/%3E%3Cpolygon points='81,40 85,40 76,52 72,52' fill='%23eaecee'/%3E%3C/svg%3E";
    attrs["firmware"]       = FIRMWARE_VERSION;
    attrs["ip"]             = WiFi.localIP().toString();
    attrs["rssi"]           = WiFi.RSSI();
    attrs["volume"]         = isMuteActive ? 0 : volumeAtual;
    attrs["muted"]          = isMuteActive;
    attrs["python_bridge"]  = pythonBridgeActive;
    attrs["last_macro"]     = lastFriendlyMacro;
    attrs["last_file"]      = traceMacroFile;
    attrs["last_result"]    = traceMacroResult;
    attrs["uptime_s"]       = millis() / 1000;

    String body;
    serializeJson(doc, body);

    HTTPClient http;
    http.setConnectTimeout(800);
    http.setTimeout(800);
    if (http.begin(String(HA_BASE_URL) + "/api/states/sensor.mynoupad_status")) {
        http.addHeader("Authorization", SECRET_HA_TOKEN);
        http.addHeader("Content-Type", "application/json");
        http.POST(body);
        http.end();
    }
}

String buildStatusJson() {
    JsonDocument doc;
    doc["version"]       = FIRMWARE_VERSION;
    doc["ha_url"]        = HA_BASE_URL;
    doc["ip"]            = wifiConnected ? WiFi.localIP().toString() : "0.0.0.0";
    doc["rssi"]          = wifiConnected ? WiFi.RSSI() : 0;
    doc["uptime_s"]      = millis() / 1000;
    doc["volume"]        = volumeAtual;
    doc["muted"]         = isMuteActive;
    doc["python_bridge"] = pythonBridgeActive;
    doc["last_macro"]    = lastFriendlyMacro;
    doc["last_file"]     = traceMacroFile;
    doc["last_result"]   = traceMacroResult;
    doc["ffat_total"]    = ffAtMounted ? (uint32_t)FFat.totalBytes() : 0;
    doc["ffat_used"]     = ffAtMounted ? (uint32_t)FFat.usedBytes() : 0;

    // Hardware description so MynouPAD Studio adapts to each build
    JsonObject hw = doc["hw"].to<JsonObject>();
    hw["keys"]    = KEY_COUNT;
    hw["wiring"]  = (KEY_WIRING == KEY_WIRING_MATRIX) ? "matrix" : "direct";
    hw["oled"]    = (bool)HAS_OLED;
    hw["encoder"] = (bool)HAS_ENCODER;
    hw["buzzer"]  = (bool)HAS_BUZZER;
    hw["motor"]   = (bool)HAS_MOTOR;
    hw["rgb_led"] = (bool)HAS_RGB_LED;
    hw["pc_bridge"] = (bool)ENABLE_PC_BRIDGE;
    hw["home_assistant"] = (bool)ENABLE_HOME_ASSISTANT;
    JsonArray layout = hw["layout"].to<JsonArray>();   // rows as shown, top first
#if KEY_WIRING == KEY_WIRING_MATRIX
    for (int r = 0; r < MATRIX_ROWS; r++) {
        JsonArray row = layout.add<JsonArray>();
        for (int c = 0; c < MATRIX_COLS; c++) row.add(matrixKeyNumber(r, c));
    }
#else
    for (int i = 0; i < KEY_COUNT; i += DIRECT_LAYOUT_COLS) {
        JsonArray row = layout.add<JsonArray>();
        for (int j = i; j < i + DIRECT_LAYOUT_COLS && j < KEY_COUNT; j++) row.add(j + 1);
    }
#endif

    JsonObject macrosObj = doc["macros"].to<JsonObject>();
    JsonObject labelsObj = doc["labels"].to<JsonObject>();

    const char* modes[2] = {"macro", "combo"};
    for (int m = 0; m < 2; m++) {
        for (int b = 1; b <= KEY_COUNT; b++) {
            String key = String(modes[m]) + "_" + String(b);
            String path = "/" + key + ".txt";
            size_t sz = 0;
            if (ffAtMounted && FFat.exists(path)) {
                File f = FFat.open(path, "r");
                if (f) { sz = f.size(); f.close(); }
            }
            if (sz > 0) macrosObj[key] = (uint32_t)sz;
            String lbl = traduzirNome(key);
            if (lbl != key) labelsObj[key] = lbl;
        }
    }

    String out;
    serializeJson(doc, out);
    return out;
}

// --------------------------------------------------------------------------------------
// OLED Interface & Haptics
// --------------------------------------------------------------------------------------
void drawFace(bool isBlinking) {
    if (!HAS_OLED) return;
    display.clearDisplay();
    if (isBlinking) display.fillRect(41, 24, 12, 2, SSD1306_WHITE);
    else            display.fillRect(41, 19, 12, 12, SSD1306_WHITE);
    display.fillRect(74, 19, 12, 12, SSD1306_WHITE);
    display.fillRect(52, 48, 25, 4, SSD1306_WHITE);
    for (int i = 0; i < 4; i++) {
        display.drawLine(43 + i, 40, 52 + i, 51, SSD1306_WHITE);
        display.drawLine(85 - i, 40, 76 - i, 51, SSD1306_WHITE);
    }
    display.display();
}

void showSplash() {
    if (!HAS_OLED) return;
    display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
    String b = "MynouPAD"; display.setTextSize(2);
    for (int i = 0; i <= (int)b.length(); i++) {
        display.clearDisplay(); display.setCursor(18, 25);
        display.print(b.substring(0, i)); display.display(); delay(110);
    }
    delay(500); drawFace(false); delay(800); drawFace(true); delay(200); drawFace(false); delay(600);
}

void drawHeader() {
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 3);
    display.print("MynouPAD v7");

    if (wifiConnected) {
        int x = 120, y = 9;
        display.drawCircleHelper(x, y, 4, 1, SSD1306_WHITE);
        display.drawCircleHelper(x, y, 7, 1, SSD1306_WHITE);
        display.drawPixel(x, y, SSD1306_WHITE);
    }

    display.drawFastHLine((frameCounter * 3) % 128, 13, 15, SSD1306_WHITE);
    display.drawFastHLine(0, 15, 128, SSD1306_WHITE);
}

void atualizaDisplay() {
    if (!HAS_OLED) return;
    display.clearDisplay();
    drawHeader();

    if (traceTimer > 0 && millis() - traceTimer < 3000) {
        if (traceMacroResult == "NOT FOUND/EMPTY") {
            String keyNum = "";
            for (int i = 0; i < (int)traceMacroFile.length(); i++) {
                if (isDigit(traceMacroFile[i])) keyNum += traceMacroFile[i];
            }
            display.setTextSize(5);
            display.setTextColor(SSD1306_WHITE);
            display.setCursor(keyNum.length() > 1 ? 34 : 51, 24);
            display.print(keyNum);
        } else {
            String friendlyName = traduzirNome(traceMacroFile);
            display.setCursor(0, 24);
            display.print("Acao disparada:");
            display.fillRect(0, 35, 128, 15, SSD1306_WHITE);
            display.setTextColor(SSD1306_BLACK);
            display.setCursor(4, 39);
            display.print(friendlyName);
            display.setTextColor(SSD1306_WHITE);
            display.setCursor(0, 54);
            display.print("Status: ");
            display.print(traceMacroResult);
        }
    } else if (!ENABLE_PC_BRIDGE) {
        display.setCursor(0, 24);
        display.print("Pronto");
        display.setCursor(0, 40);
        display.print(wifiConnected ? WiFi.localIP().toString() : String("Sem Wi-Fi"));
    } else if (!pythonBridgeActive) {
        display.setCursor(18, 28); display.print("Aguardando Python");
        int cX = 64, cY = 48;
        for (int i = 0; i < 8; i++) {
            float rad = i * (PI / 4);
            int px = cX + cos(rad) * 8, py = cY + sin(rad) * 8;
            if (i == ((frameCounter / 2) % 8)) display.fillCircle(px, py, 2, SSD1306_WHITE);
            else display.drawPixel(px, py, SSD1306_WHITE);
        }
    } else {
        if (isMuteActive) {
            display.setTextSize(2);
            display.setCursor(40, 32);
            display.print("MUTE");
        } else {
            int dCount = (volumeAtual < 10) ? 1 : (volumeAtual < 100) ? 2 : 3;
            int sX = (128 - (40 + (dCount * 18))) / 2;
            display.setTextSize(4);
            display.setCursor(sX + 35, 24);
            display.print(volumeAtual);
            display.setTextSize(1);
            display.print("%");
        }
        display.drawFastHLine(9, 60, 110, SSD1306_WHITE);
        if (!isMuteActive && volumeAtual > 0) {
            display.fillRoundRect(9, 58, map(volumeAtual, 0, 100, 0, 110), 4, 1, SSD1306_WHITE);
        }
    }

    display.display();
}

void populateMenu() {
    menuCount = 0;
    File rootDir = FFat.open("/");
    if (!rootDir) return;
    File fileEntry = rootDir.openNextFile();
    while (fileEntry && menuCount < MAX_KEYS * 2) {
        if (fileEntry.size() > 0) {
            String fName = String(fileEntry.name());
            if (fName.indexOf("macro_") != -1 || fName.indexOf("combo_") != -1) {
                menuItems[menuCount++] = fName;
            }
        }
        fileEntry = rootDir.openNextFile();
    }
}

void drawMenu() {
    if (!HAS_OLED) return;
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print("--- MENU DE MACROS ---");

    if (menuCount == 0) {
        display.setCursor(10, 25);
        display.print("Nenhuma macro salva.");
        display.display();
        return;
    }

    int visibleItems = 4;
    for (int i = 0; i < visibleItems; i++) {
        int itemIndex = menuScrollOffset + i;
        if (itemIndex >= menuCount) break;
        int yPos = 14 + (i * 13);
        if (itemIndex == menuSelectedIndex) {
            display.fillRect(0, yPos - 1, 128, 13, SSD1306_WHITE);
            display.setTextColor(SSD1306_BLACK);
        } else {
            display.setTextColor(SSD1306_WHITE);
        }
        display.setCursor(2, yPos + 2);
        display.print(traduzirNome(menuItems[itemIndex]));
    }
    display.display();
}

void triggerHaptic(int pattern) {
    if (pattern == 1) {
        motorSet(true); timer_vibration = millis() + 85;  state_vibration = 1;
    } else if (pattern == 2) {
        motorSet(true); timer_vibration = millis() + 150; state_vibration = 1;
    } else if (pattern == 3) {
        motorSet(true); timer_vibration = millis() + 85;  state_vibration = 2;
    } else if (pattern == 4) {
        motorSet(true); timer_vibration = millis() + 300; state_vibration = 1;
    } else if (pattern == 5) {
        motorSet(true); timer_vibration = millis() + 25;  state_vibration = 1;
    }
}

// --------------------------------------------------------------------------------------
// Setup
// --------------------------------------------------------------------------------------
// --------------------------------------------------------------------------------------
// Web server helpers
// --------------------------------------------------------------------------------------
// Login user; an empty SECRET_WEB_USER (older secrets.h files) falls back to "admin".
static const char *studioUser() {
    return strlen(SECRET_WEB_USER) > 0 ? SECRET_WEB_USER : "admin";
}

// Only answer requests addressed to this pad (its IP, mynoupad.local or
// STUDIO_EXTRA_HOST). This stops DNS-rebinding pages, which reach the pad under
// their own host name.
bool isAllowedHost(AsyncWebServerRequest *r) {
    const AsyncWebHeader *hd = r->getHeader("Host");
    if (!hd) return true;                       // HTTP/1.0 clients send no Host
    String h = hd->value();
    h.toLowerCase();
    int colon = h.indexOf(':');
    if (colon >= 0) h = h.substring(0, colon);
    if (h == WiFi.localIP().toString() || h == "mynoupad.local" || h == "mynoupad") return true;
    String extra = STUDIO_EXTRA_HOST;
    extra.toLowerCase();
    return extra.length() > 0 && h == extra;
}

// Expected "Authorization: Basic <token>" value for the Studio login, built once.
static const String &expectedBasicToken() {
    static String token;
    if (token.length() == 0) {
        String cred = String(studioUser()) + ":" + SECRET_WEB_PASSWORD;
        std::vector<unsigned char> buf(4 * ((cred.length() + 2) / 3) + 1);
        size_t olen = 0;
        if (mbedtls_base64_encode(buf.data(), buf.size(), &olen,
                                  (const unsigned char *)cred.c_str(), cred.length()) == 0) {
            buf[olen] = 0;
            token = String((const char *)buf.data());
        }
    }
    return token;
}

// Case-sensitive, constant-time Basic credential check. The web server library's own
// check compares the Base64 token without regard to case, which accepts wrong passwords.
static bool basicAuthOk(AsyncWebServerRequest *r) {
    const AsyncWebHeader *hd = r->getHeader("Authorization");
    if (!hd) return false;
    String v = hd->value();
    v.trim();
    if (v.length() < 7 || !v.substring(0, 6).equalsIgnoreCase("Basic ")) return false;
    String got = v.substring(6);
    got.trim();
    const String &exp = expectedBasicToken();
    if (exp.length() == 0 || got.length() != exp.length()) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < exp.length(); i++) diff |= (uint8_t)(got[i] ^ exp[i]);
    return diff == 0;
}

// HTTP login (SECRET_WEB_USER / SECRET_WEB_PASSWORD). Without a password the Studio
// and the API stay locked, unless STUDIO_ALLOW_NO_LOGIN is 1. Returns false and
// answers the request when access is refused.
bool checkAuth(AsyncWebServerRequest *r) {
    if (!isAllowedHost(r)) {
        r->send(421, "text/plain; charset=utf-8",
                "Open the pad by its IP or http://mynoupad.local, or add this name as STUDIO_EXTRA_HOST in src/secrets.h.\n");
        return false;
    }
    if (strlen(SECRET_WEB_PASSWORD) == 0) {
#if STUDIO_ALLOW_NO_LOGIN
        return true;
#else
        r->send(403, "text/plain; charset=utf-8",
                "MynouPAD Studio is locked: set SECRET_WEB_PASSWORD in src/secrets.h and flash the pad again.\n"
                "(Or set STUDIO_ALLOW_NO_LOGIN to 1 to run without a login - not recommended.)\n");
        return false;
#endif
    }
    // Basic replies go through our case-sensitive check only (the library's Basic check
    // ignores case). Digest replies use the library, so the password never crosses the
    // network in reusable form; browsers get a Digest challenge.
    const AsyncWebHeader *hd = nullptr;
    size_t authFields = 0;
    for (const auto &header : r->getHeaders()) {
        if (!header.name().equalsIgnoreCase("Authorization")) continue;
        if (++authFields > 1) break;
        hd = &header;
    }
    if (authFields == 1) {
        String v = hd->value();
        v.trim();
        if (v.length() >= 6 && v.substring(0, 6).equalsIgnoreCase("Basic ")) {
            if (basicAuthOk(r)) return true;
        } else if (v.length() >= 7 && v.substring(0, 7).equalsIgnoreCase("Digest ")) {
            if (r->authenticate(studioUser(), SECRET_WEB_PASSWORD, "MynouPAD")) return true;
        }
    }
    r->requestAuthentication(AsyncAuthType::AUTH_DIGEST, "MynouPAD");
    return false;
}

// State-changing endpoints: login (if enabled) + POST + X-MynouPAD header.
bool checkWriteRequest(AsyncWebServerRequest *r) {
    if (!checkAuth(r)) return false;
    if (!r->hasHeader(API_GUARD_HEADER)) {
        r->send(403, "application/json", "{\"error\":\"missing X-MynouPAD header\"}");
        return false;
    }
    return true;
}

// Reads a parameter from the POST body or, as a fallback, the query string.
String getArg(AsyncWebServerRequest *r, const char *name, const String &def = "") {
    if (r->hasParam(name, true)) return r->getParam(name, true)->value();
    if (r->hasParam(name))       return r->getParam(name)->value();
    return def;
}

bool isValidKey(const String &b) {
    if (b.length() == 0 || b.length() > 2) return false;
    for (size_t i = 0; i < b.length(); i++) if (!isDigit(b[i])) return false;
    int n = b.toInt();
    return n >= 1 && n <= KEY_COUNT;
}

void setupWebServer() {
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
        if (!checkAuth(r)) return;
        r->send(200, "text/html", index_html);
    });

    auto sendMascot = [](AsyncWebServerRequest *r) {
        AsyncWebServerResponse *res = r->beginResponse(200, "image/svg+xml", mascot_svg);
        res->addHeader("Cache-Control", "no-cache, must-revalidate");
        r->send(res);
    };
    server.on("/mascot.svg", HTTP_GET, sendMascot);
    server.on("/favicon.ico", HTTP_GET, sendMascot);

    server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *r) {
        if (!checkAuth(r)) return;
        r->send(200, "application/json", buildStatusJson());
    });

    server.on("/get_macro", HTTP_GET, [](AsyncWebServerRequest *r) {
        if (!checkAuth(r)) return;
        String b = getArg(r, "btn");
        if (!isValidKey(b)) { r->send(400); return; }
        bool isC = getArg(r, "mode") == "combo";
        String p = isC ? "/combo_" + b + ".txt" : "/macro_" + b + ".txt";
        if (ffAtMounted && FFat.exists(p)) r->send(FFat, p, "text/plain"); else r->send(204);
    });

    server.on("/save", HTTP_POST, [](AsyncWebServerRequest *r) {
        if (!checkWriteRequest(r)) return;
        String b = getArg(r, "btn");
        if (!isValidKey(b) || !r->hasParam("script", true)) { r->send(400); return; }
        if (!ffAtMounted) { r->send(500, "application/json", "{\"error\":\"FFat not mounted - check partition scheme\"}"); return; }
        bool isC = r->hasParam("isCombo", true);
        String p = isC ? "/combo_" + b + ".txt" : "/macro_" + b + ".txt";

        String scriptContent = r->getParam("script", true)->value();
        scriptContent.trim();

        if (scriptContent.length() == 0) {
            if (FFat.exists(p)) FFat.remove(p);
        } else {
            File f = FFat.open(p, "w");
            if (!f) { r->send(500, "application/json", "{\"error\":\"write failed\"}"); return; }
            f.print(scriptContent); f.close();
        }
        r->send(200, "application/json", "{\"ok\":true}");
    });

    server.on("/api/labels", HTTP_POST, [](AsyncWebServerRequest *r) {
        if (!checkWriteRequest(r)) return;
        String key = getArg(r, "key");
        String val = getArg(r, "label");
        key.trim(); val.trim();
        bool keyOk = (key.startsWith("macro_") || key.startsWith("combo_")) && isValidKey(key.substring(6));
        if (!keyOk) { r->send(400); return; }
        const size_t prefixBytes = labelPrefixBytes(val);
        if (prefixBytes < val.length()) val = val.substring(0, prefixBytes);
        if (val.length() == 0) labelOverrides.erase(key);
        else labelOverrides[key] = val;
        saveLabelsToFFat();
        r->send(200, "application/json", "{\"ok\":true}");
    });

    server.on("/api/trigger", HTTP_POST, [](AsyncWebServerRequest *r) {
        if (!checkWriteRequest(r)) return;
        String b = getArg(r, "btn");
        if (!isValidKey(b)) { r->send(400, "application/json", "{\"error\":\"btn out of range\"}"); return; }
        String mode = getArg(r, "mode", "macro");
        pendingTriggerPath = (mode == "combo") ? ("/combo_" + b + ".txt") : ("/macro_" + b + ".txt");
        r->send(200, "application/json", "{\"ok\":true,\"queued\":\"" + pendingTriggerPath + "\"}");
    });

    server.on("/api/action", HTTP_POST, [](AsyncWebServerRequest *r) {
        if (!checkWriteRequest(r)) return;
        String cmd = getArg(r, "cmd");
        if (cmd != "mute" && cmd != "vol_up" && cmd != "vol_down" && cmd != "beep") {
            r->send(400, "application/json", "{\"error\":\"cmd must be mute|vol_up|vol_down|beep\"}");
            return;
        }
        pendingActionCmd = cmd;
        r->send(200, "application/json", "{\"ok\":true}");
    });

    server.begin();
}

// Keeps Wi-Fi, mDNS and the first Home Assistant sync alive after boot.
void maintainWifi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiConnected) {
            wifiConnected = true;
            pendingHaSync = true;
            Serial.print("Wi-Fi connected: "); Serial.println(WiFi.localIP());
        }
        if (!mdnsStarted && MDNS.begin("mynoupad")) {
            MDNS.addService("http", "tcp", 80);
            mdnsStarted = true;
        }
    } else {
        wifiConnected = false;
        if (millis() - lastWifiRetryMs > WIFI_RETRY_INTERVAL_MS) {
            lastWifiRetryMs = millis();
            WiFi.reconnect();
        }
    }
}

// --------------------------------------------------------------------------------------
// Setup
// --------------------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    ConsumerControl.begin();
#ifdef KEYBOARD_LAYOUT
    Keyboard.begin(KEYBOARD_LAYOUT);
#else
    Keyboard.begin();
#endif
    USB.begin();

#if HAS_RGB_LED
    pixels.begin(); pixels.setBrightness(RGB_BRIGHTNESS); pixels.show();
#endif
#if HAS_OLED
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
        Serial.println("OLED not found - check wiring and I2C address (0x3C/0x3D)");
    }
#endif

    showSplash();
    if (!FFat.begin(true)) Serial.println("FFat Error - check the partition scheme (3MB APP / 9.9MB FATFS)");
    else ffAtMounted = true;
    loadLabelsFromFFat();

#if HAS_BUZZER
    pinMode(PIN_BUZZER, OUTPUT);
#endif
#if HAS_MOTOR
    pinMode(PIN_MOTOR, OUTPUT);
#endif
    motorSet(false);

    buzzBlocking(988, 80); delay(40);
    buzzBlocking(1319, 150);

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(wifi_ssid, wifi_password);
    unsigned long sW = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - sW < 8000) delay(500);
    lastWifiRetryMs = millis();

    // The web server starts even without Wi-Fi; it becomes reachable as soon as
    // maintainWifi() sees the connection come up.
    setupWebServer();
    maintainWifi();

#if HAS_ENCODER
    // ESP32Encoder defaults to internal pull-DOWNs; encoders switch to GND, so use pull-ups
    // (required for a bare EC11, harmless with a KY-040 that has its own 10k pull-ups).
    ESP32Encoder::useInternalWeakPullResistors = puType::up;
    encoder.attachHalfQuad(PIN_ENC_DT, PIN_ENC_CLK);
    pinMode(PIN_ENC_SW, INPUT_PULLUP);
#endif
#if KEY_WIRING == KEY_WIRING_MATRIX
    for (int c = 0; c < MATRIX_COLS; c++) pinMode(pins_matrix_cols[c], INPUT_PULLUP);
    for (int r = 0; r < MATRIX_ROWS; r++) pinMode(pins_matrix_rows[r], INPUT);
#else
    for (int i = 0; i < KEY_COUNT; i++) pinMode(pins_direct_keys[i], INPUT_PULLUP);
#endif
    bootTimerTimestamp = millis();
}

bool readKnobStable() {
    if (!HAS_ENCODER) return false;
    int count = 0;
    for (int i = 0; i < 5; i++) {
        if (digitalRead(PIN_ENC_SW) == LOW) count++;
        delayMicroseconds(200);
    }
    return (count >= 3);
}

// Debounces one key and runs its macro (or combo macro while the knob is held).
// Keys 1..9 without a macro type their own digit.
void handleKey(int n, bool reading, bool knob) {
    if (reading == state_lastKeys[n] || (millis() - time_lastDebounce[n] <= (unsigned long)DEBOUNCE_MS)) return;
    time_lastDebounce[n] = millis();
    state_lastKeys[n] = reading;
    char fallback = (n <= 9) ? (char)('0' + n) : 0;

    if (reading) {
        if (!knob) triggerHaptic(1);
        String path = knob ? "/combo_" + String(n) + ".txt" : "/macro_" + String(n) + ".txt";
        if (knob) isComboModeActive = true;

        if (executarArquivoDucky(path)) {
            buzz(600, 50);
            buzz(400, 80);
            if (knob) triggerHaptic(3);
        } else {
            if (fallback) Keyboard.press(fallback);
            if (knob) triggerHaptic(4);
        }
        timer_ledFlash = millis() + 120;
    } else if (fallback) {
        Keyboard.release(fallback);
    }
}

// --------------------------------------------------------------------------------------
// Main Loop
// --------------------------------------------------------------------------------------
void loop() {
    maintainWifi();

    if (ENABLE_PC_BRIDGE && ENABLE_BRIDGE_HOTKEY && !pythonBridgeActive && attempts_autoStart < MAX_RETRY_AUTO) {
        unsigned long now = millis();
        if (now - (attempts_autoStart == 0 ? bootTimerTimestamp : lastRetryTimestamp) > (attempts_autoStart == 0 ? 4500 : 20000)) {
            attempts_autoStart++;
            lastRetryTimestamp = now;
            Keyboard.press(KEY_LEFT_CTRL); Keyboard.press(KEY_LEFT_ALT); Keyboard.press(KEY_LEFT_SHIFT); Keyboard.press('m');
            delay(130); Keyboard.releaseAll();
        }
    }

    // Process queued remote trigger from Web Studio or Home Assistant
    if (pendingTriggerPath.length() > 0) {
        String p = pendingTriggerPath;
        pendingTriggerPath = "";
        if (executarArquivoDucky(p)) {
            buzz(600, 50);
            buzz(400, 80);
            triggerHaptic(p.indexOf("combo_") != -1 ? 3 : 1);
        } else {
            triggerHaptic(4);
        }
        timer_ledFlash = millis() + 120;
    }

    // Process queued remote media/beep command
    if (pendingActionCmd.length() > 0) {
        String cmd = pendingActionCmd;
        pendingActionCmd = "";
        if (cmd == "mute") {
            ConsumerControl.press(CONSUMER_CONTROL_MUTE); ConsumerControl.release();
            triggerHaptic(2);
        } else if (cmd == "vol_up") {
            ConsumerControl.press(CONSUMER_CONTROL_VOLUME_INCREMENT); ConsumerControl.release();
            triggerHaptic(5);
        } else if (cmd == "vol_down") {
            ConsumerControl.press(CONSUMER_CONTROL_VOLUME_DECREMENT); ConsumerControl.release();
            triggerHaptic(5);
        } else if (cmd == "beep") {
            buzz(1046, 90);
            triggerHaptic(1);
        }
        pendingHaSync = true;
    }

    bool knob = readKnobStable();

    if (knob && !knobStateHistory) {
        timer_knobPress = millis();
        isKnobBeingLongPressed = false;
    }

    if (knob && !isKnobBeingLongPressed && !isComboModeActive && (millis() - timer_knobPress > KNOB_LONG_PRESS_MS)) {
        isKnobBeingLongPressed = true;
        ignoreNextKnobRelease = true;

        if (!isMenuMode) {
            isMenuMode = true;
            populateMenu();
            menuSelectedIndex = 0;
            menuScrollOffset = 0;
            menuTimeoutTimer = millis();
            triggerHaptic(3);
        } else {
            isMenuMode = false;
            triggerHaptic(2);
        }
    }

#if KEY_WIRING == KEY_WIRING_MATRIX
    for (int r = 0; r < MATRIX_ROWS; r++) {
        pinMode(pins_matrix_rows[r], OUTPUT);
        digitalWrite(pins_matrix_rows[r], LOW);
        delayMicroseconds(5);
        for (int c = 0; c < MATRIX_COLS; c++) {
            handleKey(matrixKeyNumber(r, c), digitalRead(pins_matrix_cols[c]) == LOW, knob);
        }
        pinMode(pins_matrix_rows[r], INPUT);
    }
#else
    for (int i = 0; i < KEY_COUNT; i++) {
        handleKey(i + 1, digitalRead(pins_direct_keys[i]) == LOW, knob);
    }
#endif

    long p = HAS_ENCODER ? encoder.getCount() : 0;
    if (p != lastEncoderValue) {
        bool turnedUp = (p > lastEncoderValue) != (ENCODER_REVERSE != 0);
        if (isMenuMode) {
            if (turnedUp) menuSelectedIndex++; else menuSelectedIndex--;
            if (menuSelectedIndex < 0) menuSelectedIndex = 0;
            if (menuSelectedIndex >= menuCount) menuSelectedIndex = menuCount - 1;
            if (menuSelectedIndex < menuScrollOffset) menuScrollOffset = menuSelectedIndex;
            if (menuSelectedIndex >= menuScrollOffset + 4) menuScrollOffset = menuSelectedIndex - 3;
            menuTimeoutTimer = millis();
            triggerHaptic(5);
        } else {
            vuBarsLevel = 10;
            if (turnedUp) ConsumerControl.press(CONSUMER_CONTROL_VOLUME_INCREMENT);
            else ConsumerControl.press(CONSUMER_CONTROL_VOLUME_DECREMENT);
            ConsumerControl.release();
            timer_volFlash = millis() + 200;
            triggerHaptic(5);
        }
        lastEncoderValue = p;
    }

    if (state_vibration > 0 && millis() > timer_vibration) {
        if (state_vibration == 1) { motorSet(false); state_vibration = 0; }
        else if (state_vibration == 2) { motorSet(false); timer_vibration = millis() + 60; state_vibration = 3; }
        else if (state_vibration == 3) { motorSet(true); timer_vibration = millis() + 40; state_vibration = 1; }
    }

    if (knobStateHistory && !knob) {
        if (ignoreNextKnobRelease) {
            ignoreNextKnobRelease = false;
        } else if (isMenuMode) {
            if (menuCount > 0) {
                String path = "/" + menuItems[menuSelectedIndex];
                if (executarArquivoDucky(path)) {
                    buzz(600, 50);
                    buzz(400, 80);
                    triggerHaptic(path.indexOf("combo_") != -1 ? 3 : 1);
                } else {
                    triggerHaptic(4);
                }
            }
            isMenuMode = false;
        } else if (!isComboModeActive && !isKnobBeingLongPressed) {
            static unsigned long lastM = 0;
            if (millis() - lastM > 400) {
                ConsumerControl.press(CONSUMER_CONTROL_MUTE);
                ConsumerControl.release();
                lastM = millis();
                triggerHaptic(2);
            }
        }
        knobStateHistory = false;
        isComboModeActive = false;
    }
    knobStateHistory = knob;

    if (Serial.available() > 0) {
        String msg = Serial.readStringUntil('\n');
        msg.trim();
        if (msg.startsWith("V")) {
            volumeAtual = msg.substring(1).toInt();
            isMuteActive = (volumeAtual == -1);
            if (!pythonBridgeActive) {
                pythonBridgeActive = true;
                ledSet(0, 255, 0);
                pendingHaSync = true;
            }
            if (!isMenuMode) atualizaDisplay();
        }
    }

    if (isMenuMode && (millis() - menuTimeoutTimer > 5000)) {
        isMenuMode = false;
    }

    // Periodic or event-driven telemetry push to Home Assistant
    if (wifiConnected && (pendingHaSync || (millis() - lastHaSyncMs > HA_SYNC_INTERVAL_MS))) {
        pendingHaSync = false;
        lastHaSyncMs = millis();
        syncHomeAssistantStatus();
    }

    static unsigned long lT = 0;
    if (millis() - lT > 60) {
        frameCounter++;
        if (vuBarsLevel > 0) vuBarsLevel--;
        if (millis() < timer_ledFlash) ledSet(150, 255, 150);
        else if (pythonBridgeActive || !ENABLE_PC_BRIDGE) {
            if (isMuteActive) ledSet(255, 0, 0);
            else ledSet(0, 180, 255);
        } else {
            ledSet(50, 50, 0);
        }

        if (isMenuMode) drawMenu();
        else atualizaDisplay();
        lT = millis();
    }
}
