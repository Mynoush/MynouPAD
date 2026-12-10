#pragma once
// =====================================================================================
// MynouPAD — hardware configuration (defaults = the reference build in the README)
//
// Don't edit this file. To build your own variant, copy src/user_config.h.example to
// src/user_config.h (ignored by git) and redefine only what differs. Every module
// except the keys is optional: set HAS_xxx to 0 if you didn't install it.
// =====================================================================================

#if __has_include("user_config.h")
#include "user_config.h"
#endif

// ---------------------------------------------------------------- keys
// KEY_WIRING_MATRIX: rows x columns of switches (+ optional diodes). Fewer pins.
// KEY_WIRING_DIRECT: each switch between its own GPIO and GND. No diodes, simplest.
#define KEY_WIRING_MATRIX 1
#define KEY_WIRING_DIRECT 2
#ifndef KEY_WIRING
#define KEY_WIRING KEY_WIRING_MATRIX
#endif

// Matrix: rows listed TOP to BOTTOM, columns LEFT to RIGHT.
// Keys are numbered like a numeric keypad: bottom-left = 1, top-right = rows*cols.
#ifndef MATRIX_ROWS
#define MATRIX_ROWS 3
#endif
#ifndef MATRIX_COLS
#define MATRIX_COLS 3
#endif
#ifndef MATRIX_ROW_PINS
#define MATRIX_ROW_PINS { 7, 6, 5 }
#endif
#ifndef MATRIX_COL_PINS
#define MATRIX_COL_PINS { 15, 16, 17 }
#endif

// Direct wiring: key 1, key 2, ... in this order. Shown in rows of DIRECT_LAYOUT_COLS
// in MynouPAD Studio (key 1 top-left).
#ifndef DIRECT_KEY_PINS
#define DIRECT_KEY_PINS { 5, 6, 7, 15, 16, 17 }
#endif
#ifndef DIRECT_LAYOUT_COLS
#define DIRECT_LAYOUT_COLS 3
#endif

#define MAX_KEYS 16   // firmware limit (macros 1..16, plus 16 combos)

// ---------------------------------------------------------------- OLED (SSD1306 I2C)
#ifndef HAS_OLED
#define HAS_OLED 1
#endif
#ifndef OLED_I2C_ADDR
#define OLED_I2C_ADDR 0x3C   // some modules use 0x3D
#endif
#ifndef PIN_I2C_SDA
#define PIN_I2C_SDA 8
#endif
#ifndef PIN_I2C_SCL
#define PIN_I2C_SCL 9
#endif

// ---------------------------------------------------------------- rotary encoder
// Without an encoder there is no volume knob, combo layer or on-screen menu.
#ifndef HAS_ENCODER
#define HAS_ENCODER 1
#endif
#ifndef PIN_ENC_CLK
#define PIN_ENC_CLK 1
#endif
#ifndef PIN_ENC_DT
#define PIN_ENC_DT 2
#endif
#ifndef PIN_ENC_SW
#define PIN_ENC_SW 4
#endif
#ifndef ENCODER_REVERSE
#define ENCODER_REVERSE 0    // 1 = invert the turning direction (instead of swapping wires)
#endif

// ---------------------------------------------------------------- passive buzzer
#ifndef HAS_BUZZER
#define HAS_BUZZER 1
#endif
#ifndef PIN_BUZZER
#define PIN_BUZZER 10
#endif

// ---------------------------------------------------------------- vibration motor (via transistor)
#ifndef HAS_MOTOR
#define HAS_MOTOR 1
#endif
#ifndef PIN_MOTOR
#define PIN_MOTOR 18
#endif

// ---------------------------------------------------------------- RGB status LED (WS2812)
#ifndef HAS_RGB_LED
#define HAS_RGB_LED 1
#endif
#ifndef PIN_NEO_RGB
#define PIN_NEO_RGB 48       // DevKitC-1 v1.0; v1.1 boards use 38
#endif
#ifndef RGB_BRIGHTNESS
#define RGB_BRIGHTNESS 15
#endif

// ---------------------------------------------------------------- sanity checks
#if KEY_WIRING == KEY_WIRING_MATRIX
static_assert(MATRIX_ROWS * MATRIX_COLS <= MAX_KEYS, "Too many keys: max 16");
#endif
