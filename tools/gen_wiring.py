"""
Generates the MynouPAD wiring diagrams (one SVG per module) from the firmware's
own hardware configuration, so pictures and code never drift apart.

    python tools/gen_wiring.py                 # -> assets/wiring/*.svg
    python tools/gen_wiring.py my_diagrams/    # custom output folder

Pins are read from src/config.h and, if present, src/user_config.h — so after
editing your user_config.h you can regenerate diagrams for YOUR build.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "assets", "wiring")
FONT = "Helvetica, Arial, sans-serif"
W = 880

# Okabe-Ito colour-blind-safe palette (+ black). Every wire is also labelled.
P = dict(orange="#E69F00", sky="#56B4E9", green="#009E73", blue="#0072B2",
         red="#D55E00", purple="#CC79A7", black="#1f2937", grey="#6b7280")
V33 = P["red"]          # vermillion is used ONLY for 3V3
GND = P["black"]        # GND is always dashed
V5 = "#9a3412"
# One colour per module/signal group, identical in every diagram (wires are labelled too)
SIG = dict(row=P["orange"], col=P["blue"], enc=P["purple"], oled=P["sky"],
           buzz="#8C510A", motor=P["green"], led=P["grey"])


# ------------------------------------------------------------------ config parsing
def read_defines(path):
    out = {}
    if not os.path.exists(path):
        return out
    src = open(path, encoding="utf-8").read()
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    for line in src.splitlines():
        line = line.split("//")[0].strip()
        m = re.match(r"#define\s+(\w+)\s+(.+)$", line)
        if m:
            out.setdefault(m.group(1), m.group(2).strip())
    return out


def load_config():
    user = read_defines(os.path.join(ROOT, "src", "user_config.h"))
    base = read_defines(os.path.join(ROOT, "src", "config.h"))
    cfg = dict(base)
    cfg.update(user)  # user_config.h wins (it is included first by config.h)

    def val(name):
        v = cfg[name]
        if v.startswith("{"):
            return [int(x, 0) for x in v.strip("{} ").split(",") if x.strip()]
        if v in cfg and v != name:
            return val(v)
        try:
            return int(v, 0)
        except ValueError:
            return v
    return val


C = load_config()
MATRIX = C("KEY_WIRING") == C("KEY_WIRING_MATRIX")


# ------------------------------------------------------------------ svg helpers
class Svg:
    def __init__(self, h):
        self.h = h
        self.items = []

    def add(self, s):
        self.items.append(s)

    def text(self, x, y, s, size=15, anchor="start", weight="normal", fill="#111827", italic=False):
        s = str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        st = ' font-style="italic"' if italic else ""
        self.add(f'<text x="{x}" y="{y}" font-family="{FONT}" font-size="{size}" text-anchor="{anchor}" '
                 f'font-weight="{weight}" fill="{fill}"{st}>{s}</text>')

    def line(self, pts, color, w=4, dash=None):
        d = "M" + " L".join(f"{x},{y}" for x, y in pts)
        da = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<path d="{d}" fill="none" stroke="#fff" stroke-width="{w+4}" stroke-linejoin="round" stroke-linecap="round"/>')
        self.add(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"{da}/>')

    def dot(self, x, y, color, r=6):
        self.add(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{color}" stroke="#fff" stroke-width="2"/>')

    def pin(self, x, y, r=7):
        self.add(f'<circle cx="{x}" cy="{y}" r="{r}" fill="#fbbf24" stroke="#92400e" stroke-width="2"/>')

    def rect(self, x, y, w, h, fill, stroke="none", rx=8, sw=2):
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')

    def tag(self, x, y, label, color, anchor="start", size=15):
        """Rounded label (pin / net name). Returns its right edge."""
        wpx = int(len(label) * size * 0.62) + 18
        x0 = x if anchor == "start" else (x - wpx / 2 if anchor == "middle" else x - wpx)
        light = color in (P["orange"], P["sky"], "#fbbf24")
        self.rect(x0, y - 14, wpx, 28, color, rx=14)
        self.text(x0 + wpx / 2, y + 5, label, size, "middle", "bold", "#111827" if light else "#ffffff")
        return x0 + wpx

    def save(self, name):
        os.makedirs(OUT, exist_ok=True)
        body = "\n".join(self.items)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{self.h}" viewBox="0 0 {W} {self.h}">\n'
               f'<rect width="{W}" height="{self.h}" rx="14" fill="#ffffff" stroke="#e5e7eb" stroke-width="2"/>\n{body}\n</svg>\n')
        open(os.path.join(OUT, name), "w", encoding="utf-8").write(svg)
        print("wrote", os.path.join(OUT, name))


def header(s, title, required, flag, check, badge=None):
    s.text(28, 44, title, 24, weight="bold")
    if required:
        s.tag(W - 28, 36, badge or "REQUIRED", P["green"], "end", 14)
    else:
        s.tag(W - 28, 36, "OPTIONAL", P["grey"], "end", 14)
    if flag:
        s.text(28, 72, flag, 15, fill="#4b5563")
    if check:
        s.rect(28, s.h - 58, W - 56, 38, "#ecfdf5", "#a7f3d0", 10, 1.5)
        s.text(44, s.h - 33, "✓ Check: " + check, 15, fill="#065f46", weight="bold")


def board_block(s, x, y, labels, title="ESP32-S3"):
    """Board edge with the given pins (top to bottom). Returns list of pin (x, y)."""
    h = 40 + 44 * len(labels)
    s.rect(x, y, 150, h, "#166534", "#14532d", 10, 3)
    s.text(x + 75, y + 26, title, 14, "middle", "bold", "#ecfdf5")
    pts = []
    for i, lab in enumerate(labels):
        py = y + 56 + 44 * i
        s.add(f'<circle cx="{x+18}" cy="{py}" r="8" fill="#fde68a" stroke="#92400e" stroke-width="2"/>')
        s.text(x + 34, py + 5, lab, 15, weight="bold", fill="#ffffff")
        pts.append((x + 18, py))
    return pts


def gpio(n):
    return f"GPIO{n}"


def row_name(i, n):
    return "Top row" if i == 0 else ("Bottom row" if i == n - 1 else f"Row {i+1}")


def col_name(i, n):
    return "Left col" if i == 0 else ("Right col" if i == n - 1 else f"Col {i+1}")


# ================================================================== board overview
LEFT = ["3V3", "3V3", "RST", 4, 5, 6, 7, 15, 16, 17, 18, 8, 3, 46, 9, 10, 11, 12, 13, 14, "5V", "GND"]
RIGHT = ["GND", "TX", "RX", 1, 2, 42, 41, 40, 39, 38, 37, 36, 35, 0, 45, 48, 47, 21, 20, 19, "GND", "GND"]
RESERVED = {0, 3, 45, 46, 19, 20, 35, 36, 37, 43, 44}


def used_pins():
    u = {}  # gpio -> (label, colour)
    if MATRIX:
        rows, cols = C("MATRIX_ROW_PINS"), C("MATRIX_COL_PINS")
        for i, p in enumerate(rows):
            u[p] = ("Keys " + row_name(i, len(rows)).lower(), SIG["row"])
        for i, p in enumerate(cols):
            u[p] = ("Keys " + col_name(i, len(cols)).lower(), SIG["col"])
    else:
        for i, p in enumerate(C("DIRECT_KEY_PINS")):
            u[p] = (f"Key {i+1}", SIG["col"])
    if C("HAS_ENCODER"):
        u[C("PIN_ENC_CLK")] = ("Encoder CLK", SIG["enc"])
        u[C("PIN_ENC_DT")] = ("Encoder DT", SIG["enc"])
        u[C("PIN_ENC_SW")] = ("Encoder SW", SIG["enc"])
    if C("HAS_OLED"):
        u[C("PIN_I2C_SDA")] = ("OLED SDA", SIG["oled"])
        u[C("PIN_I2C_SCL")] = ("OLED SCL", SIG["oled"])
    if C("HAS_BUZZER"):
        u[C("PIN_BUZZER")] = ("Buzzer", SIG["buzz"])
    if C("HAS_MOTOR"):
        u[C("PIN_MOTOR")] = ("Motor driver", SIG["motor"])
    if C("HAS_RGB_LED"):
        u[C("PIN_NEO_RGB")] = ("RGB LED (on board)", SIG["led"])
    return u


def draw_board():
    s = Svg(1125)
    header(s, "1 · Board: ESP32-S3-DevKitC-1 (N16R8)", True, "Top view, USB ports at the bottom. Highlighted pins = used by your config.",
           "RGB LED on (dim yellow = waiting for the PC bridge, blue = ready); serial monitor prints the IP.")
    u = used_pins()
    bx0, bx1, by0 = 330, 550, 110
    pin_y = lambda i: by0 + 70 + i * 30
    by1 = pin_y(21) + 70
    s.rect(bx0, by0, bx1 - bx0, by1 - by0, "#166534", "#14532d", 12, 3)
    s.rect(400, by0 + 16, 80, 150, "#d1d5db", "#6b7280", 4, 1.5)
    s.rect(400, by0 + 16, 80, 30, "#1f2937", rx=4)
    s.text(440, by0 + 96, "ESP32-S3", 14, "middle", "bold")
    s.text(440, by0 + 116, "module", 13, "middle", fill="#374151")
    for (x0, lab) in [(360, "UART"), (460, "USB")]:
        s.rect(x0, by1 - 22, 60, 38, "#9ca3af", "#4b5563", 8, 2)
        s.text(x0 + 30, by1 + 40, lab, 16, "middle", "bold")
    s.text(490, by1 + 64, "↑ plug into the PC here", 15, "middle", "bold", P["green"])
    s.text(440, by1 + 86, "(go by the labels printed on your board: some clones swap the ports)", 13, "middle", fill="#4b5563")

    def side(names, px, label_x, anchor, tag_x, tag_anchor):
        for i, n in enumerate(names):
            y = pin_y(i)
            is_g = isinstance(n, int)
            info = u.get(n) if is_g else None
            if n == "3V3" and i == 0:
                info = ("3V3 bus (power for modules)", V33)
            if n == "GND" and ((anchor == "start" and i == 21) or (anchor == "end" and i == 0)):
                info = ("GND bus", GND)
            col = info[1] if info else ("#e5e7eb" if not (is_g and n in RESERVED) else "#9ca3af")
            s.add(f'<circle cx="{px}" cy="{y}" r="8" fill="{col}" stroke="#fde68a" stroke-width="2"/>')
            lab = gpio(n) if is_g else n
            s.text(label_x, y + 5, lab, 13, anchor, "bold" if info else "normal", "#ffffff" if info else "#a7f3d0")
            if info:
                tx = tag_x
                s.line([(px, y), (tx, y)], info[1], 3)
                s.tag(tx, y, info[0], info[1], tag_anchor, 14)

    side(LEFT, bx0 + 16, bx0 + 30, "start", bx0 - 22, "end")
    side(RIGHT, bx1 - 16, bx1 - 30, "end", bx1 + 22, "start")
    # legend for pin colours
    ly = by1 + 118
    s.text(28, ly, "Grey pins = avoid (boot strapping 0/3/45/46, USB 19/20, PSRAM 35–37, UART 43/44).", 14, fill="#4b5563")
    s.text(28, ly + 22, "Any other pale pin is free and can be used in src/user_config.h.", 14, fill="#4b5563")
    return s


PIN_LED_ONBOARD = None  # set below


# ================================================================== power bus
def draw_power():
    s = Svg(410)
    header(s, "2 · Power: one 3V3 bus and one GND bus", True, "The board has two 3V3 pins but you have more modules: feed one bus from a 3V3 pin.",
           "with a multimeter, 3.3 V between the 3V3 bus and the GND bus.")
    s.rect(40, 110, 170, 150, "#166534", "#14532d", 10, 3)
    s.text(125, 138, "ESP32-S3", 14, "middle", "bold", "#ecfdf5")
    s.pin(58, 180); s.text(76, 185, "3V3", 15, weight="bold", fill="#fff")
    s.pin(58, 230); s.text(76, 235, "GND", 15, weight="bold", fill="#fff")
    s.line([(58, 180), (20, 180), (20, 150), (300, 150)], V33)
    s.line([(58, 230), (30, 230), (30, 275), (300, 275)], GND, dash="10 6")
    s.rect(300, 140, 540, 20, "#fee2e2", V33, 6, 2)
    s.text(570, 132, "3V3 bus (perfboard strip / breadboard + rail)", 14, "middle", "bold", V33)
    s.rect(300, 265, 540, 20, "#e5e7eb", GND, 6, 2)
    s.text(570, 305, "GND bus (dashed)", 14, "middle", "bold", GND)
    mods = [("OLED", "VCC"), ("Encoder", "+"), ("Motor", "+"), ("Buzzer", "")]
    for i, (m, v) in enumerate(mods):
        x = 360 + i * 125
        s.rect(x - 45, 190, 90, 44, "#f3f4f6", "#9ca3af", 8, 1.5)
        s.text(x, 218, m, 14, "middle", "bold")
        if v:
            s.line([(x - 15, 190), (x - 15, 160)], V33, 3)
        s.line([(x + 15, 234), (x + 15, 265)], GND, 3, dash="6 4")
    s.text(735, 182, "(no 3V3: + goes to its GPIO)", 12, "middle", fill="#4b5563")
    return s


# ================================================================== keys
def key_cell(s, cx, cy, num, size=64):
    h = size / 2
    s.rect(cx - h, cy - h, size, size, "#f3f4f6", "#6b7280", 9, 2)
    s.rect(cx - h + 14, cy - h + 14, size - 28, size - 28, "#ffffff", "#d1d5db", 5, 1)
    s.text(cx, cy + 7, num, 20, "middle", "bold", "#374151")


def diode_v(s, x, y0, y1):
    """Vertical diode, anode at y0, cathode (band) at y1."""
    m = (y0 + y1) / 2
    s.add(f'<path d="M{x-8},{m-7} L{x+8},{m-7} L{x},{m+6} Z" fill="#111827"/>')
    s.add(f'<line x1="{x-8}" y1="{m+8}" x2="{x+8}" y2="{m+8}" stroke="#111827" stroke-width="3.5"/>')


def draw_matrix():
    R, Cc = C("MATRIX_ROWS"), C("MATRIX_COLS")
    rows, cols = C("MATRIX_ROW_PINS"), C("MATRIX_COL_PINS")
    pitch = 110 if Cc <= 4 else 90
    gx, gy = 80, 150
    h = gy + R * pitch + 40 * Cc + 120
    s = Svg(max(h, 560))
    header(s, f"3 · Keys: {R}×{Cc} matrix", True,
           "KEY_WIRING_MATRIX · MATRIX_ROWS / MATRIX_COLS / MATRIX_ROW_PINS / MATRIX_COL_PINS",
           "with no macros saved, keys 1–9 type their own digit (keys 10+: use ▶ Test in the Studio).",
           badge="REQUIRED · pick 3 or 3b")
    for r in range(R):
        cy = gy + r * pitch + 40
        yrow = cy + 52
        x_end = gx + (Cc - 1) * pitch + 70
        s.line([(gx - 22, yrow), (x_end, yrow)], SIG["row"])
        s.tag(x_end + 8, yrow, f"{row_name(r, R).upper()} → {gpio(rows[r])}", SIG["row"])
        for c in range(Cc):
            cx = gx + c * pitch + 30
            n = (R - 1 - r) * Cc + c + 1
            key_cell(s, cx, cy, n)
            xc = cx - 52
            s.line([(xc, cy - 22), (cx - 22, cy - 22)], SIG["col"], 3)
            s.dot(xc, cy - 22, SIG["col"], 5)
            s.line([(cx + 22, cy + 22), (cx + 22, cy + 30)], SIG["row"], 3)
            s.line([(cx + 22, cy + 46), (cx + 22, yrow)], SIG["row"], 3)
            diode_v(s, cx + 22, cy + 30, cy + 46)
            s.dot(cx + 22, yrow, SIG["row"], 5)
            s.pin(cx - 22, cy - 22, 5); s.pin(cx + 22, cy + 22, 5)
    ybot = gy + (R - 1) * pitch + 40 + 80
    for c in range(Cc):
        xc = gx + c * pitch + 30 - 52
        yend = ybot + 10 + 40 * (Cc - 1 - c)
        # solid column line with a small hop over every row wire (crossing, not joined)
        rys = [gy + rr * pitch + 40 + 52 for rr in range(R)]
        d = f"M{xc},{gy + 10}"
        for ry in rys:
            d += f" L{xc},{ry - 7} A7,7 0 0 1 {xc},{ry + 7}"
        d += f" L{xc},{yend}"
        s.add(f'<path d="{d}" fill="none" stroke="#fff" stroke-width="8" stroke-linecap="round"/>')
        s.add(f'<path d="{d}" fill="none" stroke="{SIG["col"]}" stroke-width="4" stroke-linecap="round"/>')
        s.tag(xc - 8, yend + 16, f"{col_name(c, Cc).upper()} → {gpio(cols[c])}", SIG["col"])
    # close-up
    zx, zy = W - 250, 110
    s.rect(zx, zy, 222, 250, "#f9fafb", "#d1d5db", 10, 1.5)
    s.text(zx + 111, zy + 26, "One key, close up", 15, "middle", "bold")
    s.line([(zx + 30, zy + 70), (zx + 70, zy + 70)], SIG["col"], 3)
    s.text(zx + 26, zy + 58, "column", 13, fill=SIG["col"], weight="bold")
    key_cell(s, zx + 110, zy + 110, "", 80)
    s.pin(zx + 80, zy + 80, 6); s.pin(zx + 140, zy + 140, 6)
    s.line([(zx + 70, zy + 70), (zx + 80, zy + 80)], SIG["col"], 3)
    s.line([(zx + 140, zy + 146), (zx + 140, zy + 160)], SIG["row"], 3)
    diode_v(s, zx + 140, zy + 160, zy + 190)
    s.line([(zx + 140, zy + 190), (zx + 140, zy + 205), (zx + 200, zy + 205)], SIG["row"], 3)
    s.text(zx + 150, zy + 180, "1N4148", 12, weight="bold")
    s.text(zx + 26, zy + 225, "black band → row wire", 13, weight="bold")
    s.text(zx + 26, zy + 243, "(diodes optional)", 13, fill="#4b5563")
    s.text(28, s.h - 76, "Rows are listed top → bottom, columns left → right. Key 1 = bottom-left (like a numpad). Small hop = wires only cross.", 14, fill="#4b5563")
    return s


def draw_direct():
    pins = C("DIRECT_KEY_PINS")
    cols = C("DIRECT_LAYOUT_COLS")
    n = len(pins)
    rows = (n + cols - 1) // cols
    pitch_x, pitch_y = 190, 120
    s = Svg(150 + rows * pitch_y + 40)
    header(s, f"3b · Keys: {n} keys wired directly (alternative)", True,
           "KEY_WIRING_DIRECT · DIRECT_KEY_PINS · DIRECT_LAYOUT_COLS — simplest: no diodes, one GPIO per key",
           "with no macros saved, keys 1–9 type their own digit (keys 10+: use ▶ Test in the Studio).",
           badge="REQUIRED · pick 3 or 3b")
    gnd_x = 60
    ytop = 140
    s.line([(gnd_x, ytop - 20), (gnd_x, ytop + rows * pitch_y - 40)], GND, 4, dash="10 6")
    s.tag(gnd_x - 12, ytop - 34, "GND bus", GND)
    for i, p in enumerate(pins):
        r, c = divmod(i, cols)
        cx = 150 + c * pitch_x
        cy = ytop + 20 + r * pitch_y
        key_cell(s, cx, cy, i + 1)
        s.line([(cx - 22, cy + 22), (cx - 22, cy + 44), (gnd_x, cy + 44)], GND, 3, dash="6 4")
        s.dot(gnd_x, cy + 44, GND, 5)
        s.line([(cx + 22, cy - 22), (cx + 60, cy - 22)], SIG["col"], 3)
        s.pin(cx - 22, cy + 22, 5); s.pin(cx + 22, cy - 22, 5)
        s.tag(cx + 60, cy - 22, gpio(p), SIG["col"], size=14)
    return s


# ================================================================== modules
def module_card(title, flag, check, mod_title, mod_pins, board_pins, colors, notes, h=None, mod_fill="#1e3a8a"):
    n = len(mod_pins)
    hh = h or (150 + 44 * n + 40 + 26 * len(notes) + 70)
    s = Svg(hh)
    header(s, title, False, flag, check)
    my = 110
    mh = 40 + 44 * n
    s.rect(40, my, 210, mh, mod_fill, "#1e40af", 10, 2)
    s.text(145, my + 26, mod_title, 14, "middle", "bold", "#ffffff")
    pts = board_block(s, W - 220, my, board_pins)
    for i, mp in enumerate(mod_pins):
        y = my + 56 + 44 * i
        s.pin(250, y)
        s.text(236, y + 5, mp, 15, "end", "bold", "#ffffff")
        col = colors[i]
        dash = "10 6" if col == GND else None
        s.line([(250, y), (pts[i][0], y)], col, 4, dash)
        s.tag(300, y, f"{mp} → {board_pins[i]}", col, size=14)
    ny = my + mh + 34
    for i, t in enumerate(notes):
        s.text(40, ny + 26 * i, t, 15, fill="#374151")
    return s


def draw_oled():
    return module_card(
        "4 · OLED display (SSD1306, 128×64, I2C)",
        f"HAS_OLED · PIN_I2C_SDA / PIN_I2C_SCL · OLED_I2C_ADDR (0x{C('OLED_I2C_ADDR'):02X})",
        "after power-up the OLED types “MynouPAD” and shows the mascot.",
        "0.96\" OLED", ["GND", "VCC", "SCL", "SDA"],
        ["GND bus", "3V3 bus", gpio(C("PIN_I2C_SCL")), gpio(C("PIN_I2C_SDA"))],
        [GND, V33, SIG["oled"], SIG["oled"]],
        ["• Pin order differs between modules (GND/VCC are sometimes swapped): follow the labels.",
         "• 1.3\" modules often use an SH1106 chip, which this firmware does not drive.",
         "• Without the OLED (HAS_OLED 0) you lose the menu and the on-screen volume/IP."])


def draw_encoder():
    s = Svg(640)
    header(s, "5 · Rotary encoder (volume knob)", False,
           "HAS_ENCODER · PIN_ENC_CLK / PIN_ENC_DT / PIN_ENC_SW · ENCODER_REVERSE",
           "turning changes the PC volume; a tap mutes; holding 0.6 s opens the menu.")
    clk, dt, sw = gpio(C("PIN_ENC_CLK")), gpio(C("PIN_ENC_DT")), gpio(C("PIN_ENC_SW"))
    # KY-040 module
    s.text(40, 108, "A) KY-040 module (5 pins)", 16, weight="bold")
    s.rect(40, 124, 150, 250, "#1e3a8a", "#1e40af", 10, 2)
    s.add('<circle cx="100" cy="250" r="40" fill="#9ca3af" stroke="#374151" stroke-width="3"/>')
    names = ["CLK", "DT", "SW", "+", "GND"]
    targets = [clk, dt, sw, "3V3 bus", "GND bus"]
    cols = [SIG["enc"], SIG["enc"], SIG["enc"], V33, GND]
    for i, n in enumerate(names):
        y = 150 + 44 * i
        s.pin(190, y)
        s.text(178, y + 5, n, 14, "end", "bold", "#fff")
        s.line([(190, y), (240, y)], cols[i], 4, "10 6" if cols[i] == GND else None)
        s.tag(240, y, targets[i], cols[i], size=14)
    s.text(40, 400, "“+” to 3V3 only — on 5V its pull-ups", 14, weight="bold", fill=V33)
    s.text(40, 420, "would put 5 V on the ESP32 pins.", 14, weight="bold", fill=V33)
    # bare EC11
    ox = 470
    s.text(ox, 108, "B) Bare EC11 encoder", 16, weight="bold")
    s.add('<g transform="translate(0,24)">')
    s.rect(ox, 150, 160, 160, "#e5e7eb", "#6b7280", 10, 2)
    s.add(f'<circle cx="{ox+80}" cy="230" r="44" fill="#9ca3af" stroke="#374151" stroke-width="3"/>')
    # 3 pins bottom: A C B ; 2 pins top: switch
    xa, xcm, xb = ox + 40, ox + 80, ox + 120
    for x, n in [(xa, "A"), (xcm, "C"), (xb, "B")]:
        s.pin(x, 310)
        s.text(x, 300, n, 14, "middle", "bold")
    s.line([(xa, 310), (xa, 350), (xa - 20, 350)], SIG["enc"])
    s.tag(xa - 20, 350, clk, SIG["enc"], "end", 14)
    s.line([(xb, 310), (xb, 350), (xb + 20, 350)], SIG["enc"])
    s.tag(xb + 20, 350, dt, SIG["enc"], "start", 14)
    s.line([(xcm, 310), (xcm, 392)], GND, 4, "10 6")
    s.tag(xcm, 406, "GND bus", GND, "middle", 14)
    for i, (n, t, col) in enumerate([("S1", sw, SIG["enc"]), ("S2", "GND bus", GND)]):
        x = ox + 60 + 40 * i
        s.pin(x, 150)
        s.text(x, 172, n, 13, "middle", "bold")
        s.line([(x, 150), (x, 132 - 0)], col, 4, "10 6" if col == GND else None)
    s.tag(ox + 60 - 8, 124, sw, SIG["enc"], "end", 14)
    s.tag(ox + 100 + 8, 124, "GND bus", GND, "start", 14)
    s.add("</g>")
    s.text(ox, 470, "Middle pin C = common → GND.", 14, fill="#374151")
    s.text(ox, 490, "Internal pull-ups are enabled in firmware.", 14, fill="#374151")
    s.text(40, 470, "Knob turns the wrong way? Set ENCODER_REVERSE 1", 14, fill="#374151")
    s.text(40, 490, "(or swap the CLK/DT wires).", 14, fill="#374151")
    s.text(40, 530, "Without an encoder (HAS_ENCODER 0) there is no knob volume, combo layer or menu;", 14, fill="#374151")
    s.text(40, 550, "MynouPAD Studio hides those options automatically.", 14, fill="#374151")
    return s


def draw_buzzer():
    s = Svg(440)
    header(s, "6 · Passive buzzer", False, f"HAS_BUZZER · PIN_BUZZER ({gpio(C('PIN_BUZZER'))})",
           "two short beeps at power-up.")
    s.add('<circle cx="140" cy="200" r="56" fill="#111827" stroke="#374151" stroke-width="3"/>')
    s.add('<circle cx="140" cy="200" r="10" fill="#374151"/>')
    s.text(140, 290, "passive buzzer", 14, "middle", "bold")
    s.pin(196, 175); s.text(214, 168, "+", 18, weight="bold")
    s.pin(196, 225); s.text(214, 248, "−", 18, weight="bold")
    s.line([(196, 175), (330, 175)], SIG["buzz"])
    s.rect(330, 165, 90, 20, "#fde68a", "#92400e", 3, 2)
    s.text(375, 158, "100 Ω", 15, "middle", "bold")
    s.line([(420, 175), (560, 175)], SIG["buzz"])
    s.tag(560, 175, gpio(C("PIN_BUZZER")), SIG["buzz"])
    s.line([(196, 225), (560, 225)], GND, 4, "10 6")
    s.tag(560, 225, "GND bus", GND)
    s.text(40, 330, "• Must be PASSIVE: the firmware plays tones (an active buzzer only clicks).", 15, fill="#374151")
    s.text(40, 354, "• The 100 Ω resistor protects the pin from magnetic buzzers (16–42 Ω).", 15, fill="#374151")
    return s


def draw_motor():
    s = Svg(560)
    header(s, "7 · Vibration motor (haptic feedback)", False, f"HAS_MOTOR · PIN_MOTOR ({gpio(C('PIN_MOTOR'))})",
           "a short buzz on every key press.")
    mx = 220
    s.tag(mx, 112, "3V3 bus", V33, "start")
    s.line([(mx + 10, 126), (mx + 10, 160)], V33)
    s.line([(mx + 10, 140), (mx + 90, 140), (mx + 90, 160)], V33)
    s.add(f'<circle cx="{mx+10}" cy="185" r="24" fill="#fdf2f8" stroke="{SIG["motor"]}" stroke-width="3"/>')
    s.text(mx + 10, 192, "M", 18, "middle", "bold", SIG["motor"])
    s.add(f'<path d="M{mx+80},{198} L{mx+100},{198} L{mx+90},{180} Z" fill="#111827"/>')
    s.add(f'<line x1="{mx+80}" y1="178" x2="{mx+100}" y2="178" stroke="#111827" stroke-width="3.5"/>')
    s.line([(mx + 90, 160), (mx + 90, 176)], V33, 3)
    s.line([(mx + 90, 200), (mx + 90, 230), (mx + 10, 230)], SIG["motor"], 3)
    s.text(mx + 110, 186, "1N4148 / 1N5819", 14, weight="bold")
    s.text(mx + 110, 204, "band towards 3V3", 14, fill="#4b5563")
    s.line([(mx + 10, 209), (mx + 10, 262)], SIG["motor"])
    s.dot(mx + 10, 230, SIG["motor"])
    # NPN, base on right
    s.add(f'<circle cx="{mx+20}" cy="292" r="30" fill="#fff" stroke="#111827" stroke-width="2.5"/>')
    s.add(f'<line x1="{mx+34}" y1="274" x2="{mx+34}" y2="310" stroke="#111827" stroke-width="4"/>')
    s.add(f'<line x1="{mx+34}" y1="282" x2="{mx+10}" y2="262" stroke="#111827" stroke-width="3"/>')
    s.add(f'<line x1="{mx+34}" y1="302" x2="{mx+10}" y2="322" stroke="#111827" stroke-width="3"/>')
    s.add(f'<path d="M{mx+10},322 l11,-1 l-5,-9 Z" fill="#111827"/>')
    s.text(mx - 4, 262, "C", 14, "end", "bold"); s.text(mx - 4, 330, "E", 14, "end", "bold"); s.text(mx + 44, 320, "B", 14, weight="bold")
    s.line([(mx + 10, 322), (mx + 10, 360)], GND, 4, "10 6")
    s.tag(mx + 10, 374, "GND bus", GND, "end")
    s.line([(mx + 34, 292), (mx + 90, 292)], SIG["motor"])
    s.rect(mx + 90, 282, 80, 20, "#fde68a", "#92400e", 3, 2)
    s.text(mx + 130, 275, "1 kΩ", 15, "middle", "bold")
    s.line([(mx + 170, 292), (mx + 250, 292)], SIG["motor"])
    s.tag(mx + 250, 292, gpio(C("PIN_MOTOR")), SIG["motor"])
    s.text(40, 200, "coin motor", 14, weight="bold")
    s.text(40, 218, "3 V, 60–100 mA", 14, fill="#4b5563")
    s.text(40, 300, "NPN transistor", 14, weight="bold")
    # TO-92 insets
    ix, iy = 600, 330
    s.rect(ix - 20, iy - 230, 278, 300, "#f9fafb", "#d1d5db", 10, 1.5)
    s.text(ix + 119, iy - 204, "Transistor legs (TO-92)", 15, "middle", "bold")
    s.text(ix + 119, iy - 184, "flat face towards you, legs down", 13, "middle", fill="#4b5563")
    for k, (name, order) in enumerate([("PN2222A / S8050", "E B C"), ("BC337", "C B E")]):
        x = ix + 10 + k * 130
        s.add(f'<path d="M{x},{iy-80} v-50 q0,-20 20,-20 h40 q20,0 20,20 v50 Z" fill="#1f2937"/>')
        s.text(x + 40, iy - 108, "flat face", 11, "middle", fill="#d1d5db")
        for j, leg in enumerate(order.split()):
            lx = x + 16 + j * 24
            s.add(f'<line x1="{lx}" y1="{iy-80}" x2="{lx}" y2="{iy-30}" stroke="#9ca3af" stroke-width="4"/>')
            s.text(lx, iy - 12, leg, 16, "middle", "bold")
        s.text(x + 40, iy + 14, name, 13, "middle", "bold")
    s.text(40, 430, "• Never wire the motor straight to the GPIO: a pin gives ~20 mA, the motor needs 60–100 mA.", 15, fill="#374151")
    s.text(40, 454, "• A 3 V coin motor runs from the 3V3 bus (on 5V it would run too hard).", 15, fill="#374151")
    s.text(40, 478, "• Optional: a 100 nF capacitor across the motor reduces electrical noise.", 15, fill="#374151")
    return s


def main():
    global PIN_LED_ONBOARD
    PIN_LED_ONBOARD = C("PIN_NEO_RGB")
    out = [("01-board.svg", draw_board()), ("02-power.svg", draw_power())]
    out.append(("03-keys-matrix.svg", draw_matrix()))
    out.append(("03b-keys-direct.svg", draw_direct()))
    out += [("04-oled.svg", draw_oled()), ("05-encoder.svg", draw_encoder()),
            ("06-buzzer.svg", draw_buzzer()), ("07-motor.svg", draw_motor())]
    for name, svg in out:
        svg.save(name)


if __name__ == "__main__":
    main()
