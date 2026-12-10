"""Generates the MynouPAD wiring diagram.

Usage: python tools/gen_wiring.py assets/wiring.svg
"""
import sys

W, H = 1500, 1440
FONT = "Helvetica, Arial, sans-serif"
out = []

C = dict(
    row="#ea580c", col="#16a34a", enc="#7c3aed", sw="#c026d3",
    sda="#2563eb", scl="#0891b2", motor="#db2777", buzz="#b45309",
    v33="#dc2626", gnd="#111827", board="#14532d", pcb="#166534",
)

# ---------------------------------------------------------------- board pins
BX0, BX1, BY0, BY1 = 660, 900, 170, 930
PXL, PXR = 675, 885
def py(i): return 250 + i * 28
LEFT = ["3V3", "3V3", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8",
        "3", "46", "9", "10", "11", "12", "13", "14", "5V", "GND"]
RIGHT = ["GND", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36",
         "35", "0", "45", "48", "47", "21", "20", "19", "GND", "GND"]
def lp(name, nth=0):
    idx = [i for i, n in enumerate(LEFT) if n == name][nth]; return (PXL, py(idx))
def rp(name, nth=0):
    idx = [i for i, n in enumerate(RIGHT) if n == name][nth]; return (PXR, py(idx))

used_left = {"3V3": C["v33"], "4": C["sw"], "5": C["row"], "6": C["row"], "7": C["row"],
             "15": C["col"], "16": C["col"], "17": C["col"], "18": C["motor"],
             "8": C["sda"], "9": C["scl"], "10": C["buzz"]}
used_right = {"1": C["enc"], "2": C["enc"], "48": "#9ca3af"}

# ---------------------------------------------------------------- wires
wires = []   # (points, color, width)
dots = []    # junctions (x, y, color)
def wire(pts, color, w=3.5): wires.append((pts, color, w))

def text(x, y, s, size=13, anchor="start", weight="normal", fill="#111827", extra=""):
    s = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    out.append(f'<text x="{x}" y="{y}" font-family="{FONT}" font-size="{size}" '
               f'text-anchor="{anchor}" font-weight="{weight}" fill="{fill}" {extra}>{s}</text>')

def tag(x, y, kind):
    """Power label centred on (x, y)."""
    fill = C["v33"] if kind == "3V3" else C["gnd"]
    out.append(f'<rect x="{x-24}" y="{y-11}" width="48" height="22" rx="11" fill="{fill}"/>')
    text(x, y + 5, kind, 12, "middle", "bold", "#fff")

# ---- key matrix
KX = [135, 265, 395]
KY = [575, 695, 815]
KEYS = [["7", "8", "9"], ["4", "5", "6"], ["1", "2", "3"]]
row_pin = [lp("7"), lp("6"), lp("5")]          # top row -> GPIO7 ...
col_pin = [lp("15"), lp("16"), lp("17")]
row_lane = [50, 35, 20]
for c in range(3):
    x = KX[c] - 55
    top = col_pin[c][1]
    wire([col_pin[c], (x, top), (x, KY[2] - 22)], C["col"])
    for r in range(3):
        wire([(x, KY[r] - 22), (KX[c] - 22, KY[r] - 22)], C["col"])
        dots.append((x, KY[r] - 22, C["col"]))
for r in range(3):
    yl = KY[r] + 55
    wire([row_pin[r], (row_lane[r], row_pin[r][1]), (row_lane[r], yl), (KX[2] + 22, yl)], C["row"])
    for c in range(3):
        xd = KX[c] + 22
        wire([(xd, KY[r] + 22), (xd, KY[r] + 31)], C["row"])
        wire([(xd, KY[r] + 47), (xd, yl)], C["row"])
        dots.append((xd, yl, C["row"]))

# ---- encoder (right side), pins top->bottom CLK DT SW + GND
EX = 1050
enc_pins = {"CLK": 334, "DT": 362, "SW": 390, "+": 418, "GND": 446}
wire([rp("1"), (EX, 334)], C["enc"])
wire([rp("2"), (EX, 362)], C["enc"])
wire([(EX, 390), (1000, 390), (1000, 140), (645, 140), (645, lp("4")[1]), lp("4")], C["sw"])
wire([(EX, 418), (1012, 418)], C["v33"])
wire([(EX, 446), (1012, 446)], C["gnd"])

# ---- board power tags
wire([lp("3V3"), (622, 250)], C["v33"])
wire([rp("GND", 2), (938, py(21))], C["gnd"])

# ---- motor driver
MX = 240
wire([lp("18"), (480, lp("18")[1]), (480, 1095), (372, 1095)], C["motor"])
wire([(300, 1095), (262, 1095)], C["motor"])
wire([(MX, 975), (MX, 1002)], C["v33"])
wire([(MX, 990), (300, 990), (300, 1001)], C["v33"])
wire([(300, 1035), (300, 1055), (MX, 1055)], C["motor"])
wire([(MX, 1042), (MX, 1071)], C["motor"])
wire([(MX, 1119), (MX, 1142)], C["gnd"])
dots += [(MX, 990, C["v33"]), (MX, 1055, C["motor"])]

# ---- OLED
wire([lp("8"), (520, lp("8")[1]), (520, 1225), (340, 1225), (340, 1270)], C["sda"])
wire([lp("9"), (560, lp("9")[1]), (560, 1210), (290, 1210), (290, 1270)], C["scl"])
wire([(240, 1270), (240, 1252)], C["v33"])
wire([(190, 1270), (190, 1250), (160, 1250)], C["gnd"])

# ---- buzzer
wire([lp("10"), (600, lp("10")[1]), (600, 1150), (682, 1150), (682, 1112)], C["buzz"])
wire([(718, 1112), (718, 1150)], C["gnd"])

# ---------------------------------------------------------------- hop logic
def segs(pts):
    return [(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]

def crossings_on_vertical(x, ya, yb, self_idx):
    lo, hi = min(ya, yb), max(ya, yb)
    res = []
    for j, (pts, _, _) in enumerate(wires):
        if j == self_idx: continue
        for (p, q) in segs(pts):
            if p[1] == q[1]:
                hx0, hx1 = sorted((p[0], q[0]))
                if hx0 < x < hx1 and lo < p[1] < hi:
                    res.append(p[1])
    return sorted(set(res), reverse=(ya > yb))

R = 6
def path_d(pts, idx):
    d = f"M{pts[0][0]},{pts[0][1]}"
    for (p, q) in segs(pts):
        if p[0] == q[0]:
            ys = crossings_on_vertical(p[0], p[1], q[1], idx)
            sgn = 1 if q[1] > p[1] else -1
            for yc in ys:
                d += f" L{p[0]},{yc - sgn * R} A{R},{R} 0 0 {1 if sgn > 0 else 0} {p[0]},{yc + sgn * R}"
        d += f" L{q[0]},{q[1]}"
    return d

# ---------------------------------------------------------------- draw
out.insert(0, f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">')
out.append(f'<rect width="{W}" height="{H}" fill="#ffffff"/>')
text(40, 52, "MynouPAD S3 — wiring diagram (top view)", 28, weight="bold")
text(40, 82, "ESP32-S3-DevKitC-1 N16R8 · pin order of the official board — on clones, follow the GPIO labels printed on your board", 15, fill="#4b5563")

# board
out.append(f'<rect x="{BX0}" y="{BY0}" width="{BX1-BX0}" height="{BY1-BY0}" rx="10" fill="{C["pcb"]}" stroke="{C["board"]}" stroke-width="3"/>')
out.append(f'<rect x="740" y="185" width="80" height="215" rx="4" fill="#d1d5db" stroke="#6b7280"/>')
out.append(f'<rect x="740" y="185" width="80" height="38" rx="4" fill="#1f2937"/>')
out.append('<path d="M750,212 l6,-16 l6,16 l6,-16 l6,16 l6,-16 l6,16 l6,-16 l6,16" fill="none" stroke="#fbbf24" stroke-width="2"/>')
text(780, 290, "ESP32-S3", 13, "middle", "bold", "#111827")
text(780, 308, "WROOM-1", 11, "middle", fill="#374151")
text(780, 324, "N16R8", 11, "middle", fill="#374151")
text(780, 470, "DevKitC-1", 15, "middle", "bold", "#ecfdf5")
text(780, 490, "top view", 12, "middle", fill="#bbf7d0")
# on-board RGB LED
out.append('<rect x="768" y="640" width="24" height="24" rx="3" fill="#f8fafc" stroke="#9ca3af"/>')
out.append('<circle cx="780" cy="652" r="7" fill="url(#rgb)"/>')
text(780, 690, "RGB LED", 11, "middle", "bold", "#ecfdf5")
text(780, 705, "GPIO48", 11, "middle", fill="#bbf7d0")
text(780, 719, "(v1.1: GPIO38)", 10, "middle", fill="#bbf7d0")
out.append('<defs><radialGradient id="rgb"><stop offset="0" stop-color="#fff"/><stop offset=".5" stop-color="#60a5fa"/><stop offset="1" stop-color="#a855f7"/></radialGradient></defs>')
# USB ports
for (x0, lbl) in [(705, "USB-C"), (805, "USB-C")]:
    out.append(f'<rect x="{x0}" y="{BY1-18}" width="50" height="34" rx="8" fill="#9ca3af" stroke="#4b5563" stroke-width="2"/>')
text(800, BY1 + 38, "Connect to the PC through", 13, "middle", "bold", "#111827")
text(800, BY1 + 55, "the port marked “USB” (native)", 13, "middle", "bold", "#111827")
text(800, BY1 + 72, "“UART/COM” is not a keyboard", 12, "middle", fill="#4b5563")

# pin labels + headers
for i, n in enumerate(LEFT):
    y = py(i); col = used_left.get(n if not (n == "3V3" and i == 1) else "", None)
    if n == "3V3" and i == 0: col = C["v33"]
    lab = n if n in ("3V3", "RST", "5V", "GND") else f"GPIO{n}"
    out.append(f'<circle cx="{PXL}" cy="{y}" r="7" fill="{col or "#e5e7eb"}" stroke="#fde68a" stroke-width="2"/>')
    text(PXL + 13, y + 4, lab, 11, weight="bold" if col else "normal", fill="#ffffff" if col else "#a7f3d0")
for i, n in enumerate(RIGHT):
    y = py(i); col = used_right.get(n)
    if n == "GND" and i == 21: col = C["gnd"]
    lab = n if n in ("TX", "RX", "GND") else f"GPIO{n}"
    if n == "48": col = None
    out.append(f'<circle cx="{PXR}" cy="{y}" r="7" fill="{col or "#e5e7eb"}" stroke="#fde68a" stroke-width="2"/>')
    text(PXR - 13, y + 4, lab, 11, "end", weight="bold" if col else "normal", fill="#ffffff" if col else "#a7f3d0")

# wires: halo then colour
for idx, (pts, col, w) in enumerate(wires):
    d = path_d(pts, idx)
    out.append(f'<path d="{d}" fill="none" stroke="#ffffff" stroke-width="{w+4}" stroke-linejoin="round" stroke-linecap="round"/>')
for idx, (pts, col, w) in enumerate(wires):
    d = path_d(pts, idx)
    out.append(f'<path d="{d}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"/>')
for (x, y, col) in dots:
    out.append(f'<circle cx="{x}" cy="{y}" r="5.5" fill="{col}" stroke="#fff" stroke-width="1.5"/>')

# power tags
tag(598, 250, "3V3"); tag(962, py(21), "GND")
tag(988, 418, "3V3"); tag(988, 446, "GND")
tag(MX, 964, "3V3"); tag(MX, 1153, "GND")
tag(240, 1240, "3V3"); tag(140, 1250, "GND")
tag(718, 1162, "GND")

# matrix keys + diodes
for r in range(3):
    for c in range(3):
        cx, cy = KX[c], KY[r]
        out.append(f'<rect x="{cx-35}" y="{cy-35}" width="70" height="70" rx="9" fill="#f3f4f6" stroke="#6b7280" stroke-width="2"/>')
        out.append(f'<rect x="{cx-20}" y="{cy-20}" width="40" height="40" rx="5" fill="#ffffff" stroke="#d1d5db"/>')
        text(cx, cy + 8, KEYS[r][c], 22, "middle", "bold", "#374151")
        out.append(f'<circle cx="{cx-22}" cy="{cy-22}" r="5" fill="#fbbf24" stroke="#92400e"/>')
        out.append(f'<circle cx="{cx+22}" cy="{cy+22}" r="5" fill="#fbbf24" stroke="#92400e"/>')
        xd = cx + 22
        # diode body: anode top, cathode (band) bottom -> towards the row wire
        out.append(f'<rect x="{xd-6}" y="{cy+30}" width="12" height="18" rx="2" fill="#f97316" opacity=".25"/>')
        out.append(f'<path d="M{xd-7},{cy+32} L{xd+7},{cy+32} L{xd},{cy+44} Z" fill="#111827"/>')
        out.append(f'<line x1="{xd-7}" y1="{cy+46}" x2="{xd+7}" y2="{cy+46}" stroke="#111827" stroke-width="3"/>')
text(40, 300, "Key matrix — 9 switches + 1N4148 diodes", 15, weight="bold")
text(40, 318, "seen from the top, like a numpad · diodes optional, band towards the ROW wire", 12, fill="#4b5563")
for c, lbl in enumerate(["COL 1·4·7", "COL 2·5·8", "COL 3·6·9"]):
    pass
text(452, 444, "columns → GPIO15 · 16 · 17", 12, fill=C["col"], weight="bold")
text(452, 358, "rows → GPIO5 · 6 · 7", 12, fill=C["row"], weight="bold")
for r, lbl in enumerate(["row 7·8·9", "row 4·5·6", "row 1·2·3"]):
    text(KX[2] + 30, KY[r] + 59, lbl, 11, fill=C["row"], weight="bold")

# encoder
out.append(f'<rect x="{EX}" y="300" width="170" height="180" rx="8" fill="#1e3a8a" stroke="#1e40af" stroke-width="2"/>')
out.append(f'<circle cx="{EX+105}" cy="390" r="50" fill="#9ca3af" stroke="#374151" stroke-width="3"/>')
out.append(f'<circle cx="{EX+105}" cy="390" r="26" fill="#d1d5db" stroke="#374151" stroke-width="2"/>')
out.append(f'<rect x="{EX+101}" y="366" width="8" height="18" fill="#374151"/>')
for n, y in enc_pins.items():
    out.append(f'<circle cx="{EX}" cy="{y}" r="6" fill="#fbbf24" stroke="#92400e"/>')
    text(EX + 12, y + 4, n, 11, weight="bold", fill="#ffffff")
text(EX + 85, 285, "Rotary encoder (KY-040)", 15, "middle", "bold")
text(EX + 85, 505, "“+” to 3V3 — never 5V", 12, "middle", "bold", C["v33"])
text(EX + 85, 522, "knob turns the wrong way? swap CLK ↔ DT", 11, "middle", fill="#4b5563")
text(820, 132, "SW (knob push) → GPIO4", 12, "middle", "bold", C["sw"])

# motor driver
out.append(f'<circle cx="{MX}" cy="1022" r="20" fill="#fdf2f8" stroke="{C["motor"]}" stroke-width="2.5"/>')
text(MX, 1028, "M", 16, "middle", "bold", C["motor"])
# flyback diode (cathode up, towards +)
out.append(f'<path d="M292,1033 L308,1033 L300,1019 Z" fill="#111827"/>')
out.append('<line x1="292" y1="1017" x2="308" y2="1017" stroke="#111827" stroke-width="3"/>')
out.append(f'<line x1="300" y1="1001" x2="300" y2="1017" stroke="{C["v33"]}" stroke-width="3.5"/>')
out.append(f'<line x1="300" y1="1033" x2="300" y2="1035" stroke="{C["motor"]}" stroke-width="3.5"/>')
text(312, 1022, "1N4148 / 1N5819", 11, weight="bold")
text(312, 1036, "band towards 3V3", 11, fill="#4b5563")
# NPN (base on the right)
out.append('<circle cx="250" cy="1095" r="26" fill="#fff" stroke="#111827" stroke-width="2"/>')
out.append('<line x1="262" y1="1081" x2="262" y2="1109" stroke="#111827" stroke-width="3.5"/>')
out.append(f'<line x1="262" y1="1088" x2="{MX}" y2="1071" stroke="#111827" stroke-width="2.5"/>')
out.append(f'<line x1="262" y1="1102" x2="{MX}" y2="1119" stroke="#111827" stroke-width="2.5"/>')
out.append(f'<path d="M{MX},1119 l9,-1 l-4,-7 Z" fill="#111827"/>')
text(232, 1074, "C", 11, "end", fill="#4b5563"); text(232, 1126, "E", 11, "end", fill="#4b5563")
text(272, 1124, "B", 11, fill="#4b5563")
# resistor
out.append(f'<rect x="300" y="1086" width="72" height="18" rx="3" fill="#fde68a" stroke="#92400e" stroke-width="2"/>')
text(336, 1078, "1 kΩ", 12, "middle", "bold")
text(330, 1190, "Vibration motor driver", 15, "middle", "bold")
text(250, 1212 - 0, "", 1)
text(400, 1146, "NPN: 2N2222 / BC337 / S8050", 11, "middle", fill="#4b5563")
text(400, 1160, "(check the C-B-E order of your part)", 11, "middle", fill="#4b5563")

# OLED
out.append('<rect x="130" y="1270" width="300" height="140" rx="8" fill="#1e3a8a" stroke="#1e40af" stroke-width="2"/>')
out.append('<rect x="160" y="1300" width="240" height="90" rx="3" fill="#020617"/>')
text(280, 1352, "MynouPAD", 22, "middle", "bold", "#7dd3fc")
for n, x in [("GND", 190), ("VCC", 240), ("SCL", 290), ("SDA", 340)]:
    out.append(f'<circle cx="{x}" cy="1270" r="6" fill="#fbbf24" stroke="#92400e"/>')
    text(x, 1293, n, 11, "middle", "bold", "#ffffff")
text(470, 1300, "OLED SSD1306 128×64 (I2C)", 15, weight="bold")
text(470, 1318, "VCC → 3V3 · SDA → GPIO8 · SCL → GPIO9", 12, fill="#4b5563")
text(470, 1334, "pin order varies between modules —", 12, fill="#4b5563")
text(470, 1350, "follow the labels printed on yours", 12, fill="#4b5563")

# buzzer
out.append('<circle cx="700" cy="1075" r="38" fill="#111827" stroke="#374151" stroke-width="3"/>')
out.append('<circle cx="700" cy="1075" r="7" fill="#374151"/>')
text(682, 1050, "+", 16, "middle", "bold", "#fbbf24")
text(700, 1196, "Passive buzzer", 15, "middle", "bold")
text(700, 1212, "+ → GPIO10 (must be passive)", 12, "middle", fill="#4b5563")

# legend
LX, LY = 1010, 600
out.append(f'<rect x="{LX}" y="{LY}" width="460" height="400" rx="12" fill="#f9fafb" stroke="#d1d5db"/>')
text(LX + 20, LY + 34, "Connections", 17, weight="bold")
rows = [
    (C["row"], "Matrix rows", "GPIO7 · 6 · 5 (top → bottom)"),
    (C["col"], "Matrix columns", "GPIO15 · 16 · 17 (left → right)"),
    (C["enc"], "Encoder CLK / DT", "GPIO1 / GPIO2"),
    (C["sw"], "Encoder SW (push)", "GPIO4"),
    (C["sda"], "OLED SDA", "GPIO8"),
    (C["scl"], "OLED SCL", "GPIO9"),
    (C["buzz"], "Buzzer +", "GPIO10"),
    (C["motor"], "Motor driver (1 kΩ → base)", "GPIO18"),
    (C["v33"], "3V3", "every red tag joins the board's 3V3 pin"),
    (C["gnd"], "GND", "every black tag joins a GND pin"),
]
for i, (col, a, b) in enumerate(rows):
    y = LY + 66 + i * 32
    out.append(f'<line x1="{LX+20}" y1="{y-5}" x2="{LX+56}" y2="{y-5}" stroke="{col}" stroke-width="5" stroke-linecap="round"/>')
    text(LX + 68, y, a, 13, weight="bold")
    text(LX + 440, y, b, 12, "end", fill="#4b5563")

# notes
NX, NY = 820, 1040
out.append(f'<rect x="{NX}" y="{NY}" width="650" height="370" rx="12" fill="#fff7ed" stroke="#fdba74"/>')
text(NX + 20, NY + 34, "Read before soldering", 17, weight="bold")
notes = [
    ("●", "A dot means wires are joined. A small hop means they only cross."),
    ("●", "Everything runs on 3.3 V. Do not use the 5V pin for the encoder or OLED."),
    ("●", "Never drive the motor straight from GPIO18: use the transistor"),
    ("", "and the diode (a GPIO gives ~20 mA, the motor needs 60–100 mA)."),
    ("●", "Diodes in the matrix are optional; without them, pressing 3+ keys"),
    ("", "at once can register a ghost key. If used, band towards the row."),
    ("●", "The buzzer must be passive (the firmware plays tones)."),
    ("●", "The RGB LED is already on the board (GPIO48; GPIO38 on v1.1)."),
    ("●", "Unused pins (pale) stay free. GPIO19/20 are the USB lines and"),
    ("", "GPIO35–37 the PSRAM: never connect anything to them."),
    ("●", "Pins in config: top of src/MynouPAD.cpp (PIN_*, rows, cols)."),
]
for i, (b, s) in enumerate(notes):
    y = NY + 66 + i * 27
    if b: text(NX + 24, y, b, 11, fill="#ea580c")
    text(NX + 42, y, s, 13.5)

out.append("</svg>")
open(sys.argv[1], "w").write("\n".join(out))
print("ok", len(wires), "wires")
