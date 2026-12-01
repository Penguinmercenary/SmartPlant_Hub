# -*- coding: utf-8 -*-
"""
生成接线图 wiring.png（v4：两个电源域）—— 到手照着接的那张纸。

用法：python hardware/wiring_gen.py [输出路径]
默认输出到脚本同目录；若该目录不可写，则输出到仓库根目录。
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

W, H = 2400, 1720
S = 2

C5 = (0xC0, 0x39, 0x2B)    # 5V
C33 = (0xE6, 0x7E, 0x22)   # 3V3
CG = (0x14, 0x14, 0x14)    # GND
CB = (0x1F, 0x6F, 0xEB)    # I2C
CP = (0x1E, 0x84, 0x49)    # PWM
CQ = (0x6C, 0x34, 0x83)    # GPIO47
INK = (0x16, 0x1E, 0x28)
MUT = (0x63, 0x70, 0x80)
FILL = (0xF7, 0xF9, 0xFC)
FILL2 = (0xEA, 0xF1, 0xF8)
FILL3 = (0xFD, 0xF2, 0xE8)
LINE = (0x2C, 0x3E, 0x50)

FD = r"C:\Windows\Fonts"
fT = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 28 * S)
fS = ImageFont.truetype(os.path.join(FD, "msyh.ttc"), 14 * S)
fH = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 19 * S)
fH2 = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 16 * S)
fB = ImageFont.truetype(os.path.join(FD, "msyh.ttc"), 14 * S)
fM = ImageFont.truetype(os.path.join(FD, "msyh.ttc"), 12 * S)
fC = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 12 * S)
fN = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 13 * S)

img = Image.new("RGB", (W * S, H * S), "white")
d = ImageDraw.Draw(img)


def P(v):
    return int(round(v * S))


def rect(x0, y0, x1, y1, fill=FILL, outline=LINE, width=2, r=10):
    d.rounded_rectangle([P(x0), P(y0), P(x1), P(y1)], radius=P(r), fill=fill,
                        outline=outline, width=P(width))


def text(x, y, s, font=fB, color=INK, anchor="la"):
    d.text((P(x), P(y)), s, font=font, fill=color, anchor=anchor)


def tint(c, k=0.87):
    return tuple(int(c[i] + (255 - c[i]) * k) for i in range(3))


def chip(x, y, s, color, anchor="la", h=23, pad=8, font=None):
    f = font or fC
    w = d.textlength(s, font=f) / S + pad * 2
    x0 = x - w if anchor == "ra" else x
    d.rounded_rectangle([P(x0), P(y), P(x0 + w), P(y + h)], radius=P(h / 2),
                        fill=tint(color), outline=color, width=P(1.4))
    text(x0 + pad, y + h / 2, s, f, color, anchor="lm")
    return x0 + w


def line(pts, color, width=3, dash=None):
    if dash is None:
        d.line([(P(a), P(b)) for a, b in pts], fill=color, width=P(width), joint="curve")
        return
    import math
    on, off = dash
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        L = math.hypot(x2 - x1, y2 - y1)
        if L == 0:
            continue
        ux, uy = (x2 - x1) / L, (y2 - y1) / L
        t = 0.0
        while t < L:
            e = min(t + on, L)
            d.line([(P(x1 + ux * t), P(y1 + uy * t)), (P(x1 + ux * e), P(y1 + uy * e))],
                   fill=color, width=P(width))
            t = e + off


def dot(x, y, color, r=4.5):
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=color)


def pin(x, y, x2, color, width=3):
    """从器件边缘短引出线"""
    line([(x, y), (x2, y)], color, width)


# ================================================================ 标题
text(50, 20, "SmartPlant Hub · 接线图 v4（两个电源域）", fT)
text(50, 64, "● = 电气连接；无 ● 的交叉 = 不连   ｜   同名网标 = 同一根线", fS, MUT)
text(50, 90, "红=5V(粗线 2.4A) · 橙=3V3 · 黑=GND · 蓝=SDA/SCL · 绿=PWM · 紫=GPIO47", fS, MUT)

# ================================================================ 5V 电源（左上角：只出两根粗线）
rect(50, 130, 430, 292, FILL3)
text(68, 138, "5V 电源（充电头 USB-A 口）", fH)
text(68, 168, "5V/3A · 红=5V 黑=GND（先量极性）", fB)
text(68, 194, "灯带 2.4A + 风扇 + 泵 ≈ 2.9A", fM, MUT)
text(68, 218, "⚠ 双口同时输出时 A 口可能降到 2A", fM, C5)
text(68, 248, "只出两根线 → MOS 的 DC+ / DC−", fM, C5)
text(68, 270, "每个端子只进一根线，好拧、不发热", fM, C5)

# 粗线：走最外侧到 MOS（不穿任何东西）
line([(50, 186), (24, 186), (24, 930), (1915, 930), (1915, 750), (1902, 750)], C5, 7)
line([(50, 228), (8, 228), (8, 968), (1948, 968), (1948, 700), (1902, 700)], CG, 7)
text(1000, 906, "粗线（红/黑）：2.9A 只走这里 → MOS 的 DC+/DC−，绝不进面包板", fM, C5, anchor="ma")
text(1000, 986, "光耦隔离：DC 侧与信号侧不需要共地 → 充电头的 − 不用接 ESP32 的 GND", fM, MUT, anchor="ma")

# ================================================================ ESP32
rect(50, 290, 400, 800)
text(68, 302, "ESP32-S3-CAM V1.5", fH)
text(68, 332, "USB-C 独立供电", fB)
PINS = [
    (368, 380, "3V3", C33, ""),
    (368, 414, "GND", CG, ""),
    (368, 470, "GPIO1", CB, ""),
    (368, 502, "GPIO14", CB, ""),
    (368, 556, "GPIO47", CQ, ""),
    (368, 604, "5V", C5, ""),
]
for _, y, name, col, note in PINS:
    text(388, y, name, fN, col, anchor="rm")
    pin(392, y, 410, col, 3)
chip(120, 545, "→ 四路 MOS PWM3", CQ, font=fC)
text(68, 660, "空闲引脚只有 3 个；", fM, MUT)
text(68, 682, "I2C 器件共吃 38mA，", fM, MUT)
text(68, 704, "3V3 引脚带得动。", fM, MUT)
text(68, 740, "● 3V3 是输出端，不能反灌", fM, C33)
text(68, 762, "● 5V 只带 mA 级（26mA）", fM, C5)

# 5V 引脚 → 面包板 5V 轨（BH1750 + PCA V+ ≈ 26mA）
line([(410, 604), (418, 604), (418, 196), (455, 196), (455, 210)], C5, 3)

# 3V3 / GND 实线到面包板轨
line([(392, 380), (424, 380), (424, 242), (455, 242)], C33, 4)
line([(392, 414), (438, 414), (438, 274), (455, 274)], CG, 4)

# SDA/SCL 到 I2C 总线
line([(392, 470), (415, 470), (415, 640)], CB, 3)
line([(392, 502), (406, 502), (406, 660), (415, 660)], CB, 3)

# ================================================================ 面包板
rect(440, 130, 1290, 730, FILL2, (0x7F, 0x93, 0xA8), 2, 12)
text(458, 140, "830 孔面包板", fH)
text(458, 166, "红/蓝成对电源轨 —— 一条轨只放一种电压", fM, MUT)

RAILS = [(210, C5, ""), (242, C33, "+ 3V3"), (274, CG, "− GND")]
for y, col, lab in RAILS:
    line([(455, y), (1270, y)], col, 6)
    if lab:
        text(455, y - 16, lab, fN, col)

# 5V 轨：由电源细线直接引入（上面已画）


# I2C 总线
line([(415, 640), (1242, 640)], CB, 4)
line([(415, 660), (1242, 660)], CB, 3, dash=(14, 8))
text(600, 672, "蓝色两条：SDA(实线)=GPIO1 ／ SCL(虚线)=GPIO14，各 4.7kΩ 上拉到 3V3", fM, CB)

DEV = [
    (470, "OLED", "0x3C", C33, "3V3", None),
    (628, "SHT30", "0x44", C33, "3V3", None),
    (786, "ADS1115", "0x48", C33, "3V3", "ADDR→GND"),
    (944, "BH1750", "0x23", C5, "5V", "ADDR 悬空"),
    (1102, "PCA9685", "0x40", C33, "3V3", "V+→5V"),
]
for x, name, addr, railcol, railname, note in DEV:
    cx = x + 70
    rect(x, 430, x + 140, 550)
    text(cx, 440, name, fH2, INK, anchor="ma")
    text(cx, 462, addr, fM, MUT, anchor="ma")
    if note:
        text(cx, 480, note, fM, railcol, anchor="ma")
    # VCC 抽头 → 对应轨
    line([(cx - 40, 430), (cx - 40, 210 if railcol is C5 else 242)], railcol, 3)
    dot(cx - 40, 210 if railcol is C5 else 242, railcol)
    text(cx - 40, 424, railname, fC, railcol, anchor="md")
    # GND 抽头
    line([(cx + 40, 430), (cx + 40, 274)], CG, 3)
    dot(cx + 40, 274, CG)
    text(cx + 40, 424, "GND", fC, CG, anchor="md")
    # PCA 的 V+ 另开一个抽头到 5V
    if name == "PCA9685":
        line([(cx - 70, 430), (cx - 70, 210)], C5, 3)
        dot(cx - 70, 210, C5)
        text(cx - 70, 424, "V+", fC, C5, anchor="md")
    # I2C 抽头
    line([(cx, 550), (cx, 640)], CB, 3)
    dot(cx, 640, CB)
    line([(cx + 10, 550), (cx + 10, 660)], CB, 2, dash=(8, 6))
    dot(cx + 10, 660, CB, 3)

text(458, 690, "⚠ 同一列 5 个孔互通：器件的 VCC 和 GND 绝不能插进同一列", fM, C5)
text(458, 710, "⚠ 每个器件的 VCC / GND / SDA / SCL 共 4 根线", fM, MUT)

# ================================================================ 四路 MOS
MX0, MX1 = 1460, 1880
rect(MX0, 130, MX1, 800)
text(MX0 + 18, 142, "四路 MOS（YYNMOS-4）", fH)
text(MX0 + 18, 170, "光耦隔离 · 每路 10A · DC 四路共用", fM, MUT)

LEFT = [("GND4", 200), ("PWM4", 260), ("GND3", 320), ("PWM3", 380),
        ("GND2", 440), ("PWM2", 500), ("GND1", 560), ("PWM1", 620)]
RIGHT = [("OUT4-", 200), ("OUT4+", 260), ("OUT3-", 320), ("OUT3+", 380),
         ("OUT2-", 440), ("OUT2+", 500), ("OUT1-", 560), ("OUT1+", 620),
         ("DC-", 700), ("DC+", 750)]
for name, y in LEFT:
    text(MX0 + 16, y, name, fN, INK, anchor="lm")
    pin(MX0 - 30, y, MX0, MUT, 2)
for name, y in RIGHT:
    text(MX1 - 16, y, name, fN, INK, anchor="rm")
    pin(MX1, y, MX1 + 30, MUT, 2)

# GND1/2/3 公共地
line([(1410, 300), (1410, 580)], CG, 4)
for y in (320, 440, 560):
    line([(1410, y), (1430, y)], CG, 3)
    dot(1410, y, CG)
chip(1348, 276, "GND ← ESP32", CG, font=fC)

# PWM 源
line([(1242, 520), (1398, 520), (1398, 620), (1430, 620)], CP, 3, dash=(12, 8))
line([(1242, 500), (1420, 500), (1430, 500)], CP, 3, dash=(12, 8))
text(1252, 486, "CH1 → PWM2", fC, CP)
text(1252, 530, "CH0 → PWM1", fC, CP)
chip(1268, 358, "GPIO47", CQ, font=fC)
line([(1352, 380), (1430, 380)], CQ, 3, dash=(12, 8))

# ================================================================ 负载
LOAD = [
    (290, "潜水泵 5V 350mA", "红→OUT3+ 黑→OUT3-", "并 SS34（阴极朝 +）"),
    (410, "风扇 5010 0.15A", "红→OUT2+ 黑→OUT2-", None),
    (530, "灯带 2m 2.4A", "红→OUT1+ 黑→OUT1-", "亮度 ≤80%（呼吸灯调光）"),
]
for y0, name, pins, note in LOAD:
    rect(1990, y0, 2340, y0 + 100, "white", (0x9F, 0xB0, 0xC0), 2, 10)
    text(2008, y0 + 10, name, fH2)
    text(2008, y0 + 38, pins, fM, C5)
    if note:
        text(2008, y0 + 60, note, fM, MUT)
    line([(1910, y0 + 30), (1990, y0 + 30)], C5, 3)
    line([(1910, y0 + 90), (1990, y0 + 90)], CG, 3)

text(1990, 660, "灯带/风扇/泵的电源", fM, MUT)
text(1990, 680, "由 DC+/DC- 经 MOS 提供", fM, MUT)
text(1990, 706, "DC 四路共用 → 只能一个 5V 源", fM, C5)

# ================================================================ 接线清单
rect(50, 1010, 2340, 1590, FILL, LINE, 2, 12)
text(70, 1022, "接线清单（一行一根线，接完打勾）", fH)
text(70, 1050, "先接电源 → 量电压 → 再接器件 → 最后接负载", fM, MUT)

ROWS = [
    "ESP32 3V3  →  面包板 +3V3 轨",
    "ESP32 GND  →  面包板 −GND 轨",
    "ESP32 5V   →  面包板 +5V 轨（26mA）",
    "USB线 红 → 四路MOS DC+（只此一根）",
    "USB线 黑 → 四路MOS DC−（只此一根）",
    "OLED     VCC→3V3 GND→GND SDA→GPIO1 SCL→GPIO14",
    "SHT30    VCC→3V3 GND→GND SDA / SCL",
    "ADS1115  VCC→3V3 GND→GND ADDR→GND SDA / SCL",
    "PCA9685  VCC→3V3 V+→5V GND→GND A0–A5→GND SDA / SCL",
    "BH1750   VCC→5V  GND→GND ADDR 悬空 SDA / SCL",
    "PCA9685 CH0 → 四路MOS PWM1（灯带）",
    "PCA9685 CH1 → 四路MOS PWM2（风扇）",
    "ESP32 GPIO47 → 四路MOS PWM3（泵）",
    "面包板 GND 轨 → 四路MOS GND1 / GND2 / GND3",
    "四路MOS OUT1+ / OUT1−  →  灯带 红 / 黑",
    "四路MOS OUT2+ / OUT2−  →  风扇 红 / 黑",
    "四路MOS OUT3+ / OUT3−  →  泵 红 / 黑（并 SS34）",
    "每个螺丝端子只进一根线（细线会被松掉）",
    "灯带 2.4A 不进面包板，只走 DC+/DC−",
]
COLS = [(70, 1086), (830, 1086), (1590, 1086)]
per = [5, 7, 7]
i = 0
for (cx, cy), n in zip(COLS, per):
    for k in range(n):
        if i >= len(ROWS):
            break
        y = cy + k * 62
        d.ellipse([P(cx), P(y), P(cx + 22), P(y + 22)], fill=tint(CB, 0.8), outline=CB, width=P(1.2))
        text(cx + 11, y + 11, str(i + 1), fC, CB, anchor="mm")
        text(cx + 32, y + 11, ROWS[i], fB, INK, anchor="lm")
        i += 1

# ================================================================ 上电判据
rect(50, 1610, 2340, 1700, FILL3, C5, 2, 12)
text(70, 1622, "上电前必量这 4 个数：", fH2, C5)
CHK = [
    (300, "① 断电：3V3 轨 ↔ 5V 轨 不能通"),
    (760, "② 3V3 轨 = 3.3V"),
    (1110, "③ 5V 轨 ≥ 4.5V（来自 ESP32 5V）"),
    (1600, "④ MOS 的 DC+/DC− = 5.0V（充电头）"),
]
for x, s in CHK:
    text(x, 1652, s, fB, INK)

# ================================================================ 输出
here = os.path.dirname(os.path.abspath(__file__))
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "wiring.png")
try:
    img.resize((W * 2, H * 2), Image.LANCZOS).save(out, optimize=True)
except PermissionError:
    out = os.path.join(os.path.dirname(here), "wiring.png")
    img.resize((W * 2, H * 2), Image.LANCZOS).save(out, optimize=True)
print("saved", out, os.path.getsize(out))
