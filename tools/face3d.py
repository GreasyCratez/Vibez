"""Vibez's PEDAL page as a stomp3d scene: the treadle, the console and our deck on the butcher-block desk, in the flat
page's own positions. make_skin.py --scene exports it, tools/stomp3d/bake.py bakes it into tools/chassis/.
MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402
import wordmark  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
K = stomp3d.K

TREAD = (24, 20, 156, 588)          # the foot pedal
FACE = (196, 90, 582, 458)          # the console
DECK = (798, 14, 489, 596)          # our additions
PANEL = (212, 104, 762, 534)        # the console's black panel (x0, y0, x1, y1)
TX = TREAD[0] + TREAD[2] // 2       # treadle centre
PLATE = (36, 32, 132, 474)          # tread plate
SLOT_Y = (82, 454)                  # the treadle's marker travels here
SPEED_NAME_Y, SPEED_WIN_Y = 530, 566

VOL_X, INT_X, KNOB_Y, CASE_KNOB = 292, 600, 312, 92
ROCK_X, LAMP_X = 448, 718
ROCKER = (84, 50)
ROW_Y = 462                         # jacks row
POWER_X = 686
COLS = (876, 987, 1098, 1209)       # the deck's four columns
ROWS = (104, 236, 368, 500)
DECK_KNOB, NAME_DY, WIN_DY, WIN_W, WIN_H = 58, 45, 72, 91, 25
CURVE = (1052, 462, 196, 99)       # the lamp-light picture: x, y, w, h

PRINT = (238, 236, 228)
DARK = (14, 14, 16)
PANEL_C = (19, 19, 21)


def build(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="tread", rect=list(TREAD), height=.50, radius=20, color=(138, 138, 132), finish="hammer", bevel=.11),
               dict(id="face", rect=list(FACE), height=.74, radius=34, color=(150, 150, 143), color2=(126, 126, 120), finish="hammer",
                    bevel=.17, screws=[[228, 122], [746, 122], [228, 516], [746, 516]]),
               dict(id="deck", rect=list(DECK), height=.40, radius=22, color=(106, 107, 102), finish="hammer", bevel=.08)],
        styles={"case": dict(shape="dome", height=.34, skirt=(13, 13, 15), cap_color=(24, 24, 27), cap=.70, flutes=34),
                "deck": dict(shape="dome", height=.27, skirt=(17, 17, 19), cap_color=(176, 176, 172), cap_metal=.85, cap=.70, flutes=40)})
    pr = sc.print
    d = pr.d

    # ---- the treadle: chrome tread plate, two long rubber strips, a slot between them --------------------------
    px, py, pw, ph = PLATE
    sc.thing("block", px + pw / 2, py + ph / 2, id="plate", w=pw, h=ph, height=.12, color=(190, 190, 186), metal=.92, rough=.34,
             radius=14, bevel=.035, brush=True)
    for sx in (-34, 34):
        sc.thing("block", TX + sx, py + ph / 2, id="strip%d" % sx, w=42, h=ph - 40, height=.05, color=(5, 5, 6), rough=.86,
                 radius=21, bevel=.025, lift=.12)
    sc.thing("block", TX, (SLOT_Y[0] + SLOT_Y[1]) / 2, id="slot", w=13, h=SLOT_Y[1] - SLOT_Y[0] + 20, height=.008, color=(12, 12, 14),
             rough=.8, radius=7, bevel=.002, lift=.12)
    for sx in (-55, 55):
        for y in (py + 11, py + ph - 11):
            sc.thing("block", TX + sx, y, id="ps%d_%d" % (sx, y), w=11, h=11, height=.02, color=(120, 120, 122), metal=1.0, rough=.25,
                     radius=5, bevel=.008, lift=.12)
    pr.text((TX, SPEED_NAME_Y), "SPEED", SEMI, 21, DARK, track=3, bold=.3)
    sc.window(TX, SPEED_WIN_Y, 112, 27, (9, 9, 11), rim=(70, 70, 68))

    # ---- the console's black panel: a white border line that curves round the corner screws -----------------------
    x0, y0, x1, y1 = PANEL
    d.rounded_rectangle([x0, y0, x1, y1], radius=9, fill=PANEL_C + (255,))
    i, c = 8, 24                 # border inset, notch radius round the screws
    ax, ay, bx, by = x0 + i, y0 + i, x1 - i, y1 - i
    for seg in ([(ax + c, ay), (bx - c, ay)], [(ax + c, by), (bx - c, by)], [(ax, ay + c), (ax, by - c)], [(bx, ay + c), (bx, by - c)]):
        d.line(seg, fill=PRINT, width=1.8)
    for cx, cy, a0 in ((ax, ay, 0), (bx, ay, 90), (bx, by, 180), (ax, by, 270)):
        d.arc([cx - c, cy - c, cx + c, cy + c], a0, a0 + 90, fill=PRINT, width=1.8)

    # ---- the script name, our own lettering ----------------------------------------------------------------------
    m = wordmark.mask(306 * K)
    art = Image.new("RGBA", m.size, PRINT + (255,))
    art.putalpha(m)
    wx0, wy0 = 481 - m.width / K / 2, 108
    pr.paste(art, wx0, wy0)
    pr.note("Vibez wordmark", (wx0 + 8, wy0 + 4, wx0 + m.width / K - 8, wy0 + m.height / K - 6), None, PRINT, wide=True)

    # ---- the two ringed scales -----------------------------------------------------------------------------------
    for cx, name in ((VOL_X, "VOLUME"), (INT_X, "INTENSITY")):
        for r, w in ((53, 1.6), (58.5, 1.2)):
            d.arc([cx - r, KNOB_Y - r, cx + r, KNOB_Y + r], -240, 60, fill=PRINT, width=w)
        for k in range(11):
            a = math.radians(-150 + 30 * k)
            d.line([(cx + 53 * math.sin(a), KNOB_Y - 53 * math.cos(a)), (cx + 58.5 * math.sin(a), KNOB_Y - 58.5 * math.cos(a))],
                   fill=PRINT, width=1.8 if k % 2 == 0 else 1.0)
        for n, t in enumerate(("1", "3", "5", "7", "9")):
            a = math.radians(-120 + 60 * n)
            pr.text((cx + 71 * math.sin(a), KNOB_Y - 71 * math.cos(a)), t, SEMI, 18, PRINT)
        pr.text((cx - 41, KNOB_Y + 60), "MIN.", SEMI, 17.5, PRINT, track=.3)
        pr.text((cx + 43, KNOB_Y + 60), "MAX.", SEMI, 17.5, PRINT, track=.3)
        pr.text((cx, KNOB_Y + 86), name, SEMI, 20, PRINT, track=2.2)
    # ---- CHORUS / VIBRATO: leader lines from the rocker's two halves ----------------------------------------------
    for s, t in ((-1, "CHORUS"), (1, "VIBRATO")):
        xa, xb = ROCK_X + s * 21, ROCK_X + s * 48
        d.line([(xa, KNOB_Y + 36), (xa, KNOB_Y + 52), (xb, KNOB_Y + 62), (xb, KNOB_Y + 72)], fill=PRINT, width=1.5)
        pr.text((xb + s * 1, KNOB_Y + 86), t, SEMI, 19, PRINT, track=.8)
    # ---- the bottom row: jacks, the foot-control socket, our mark, the power switch ------------------------------
    for x in (266, 330):
        sc.thing("jack", x, ROW_Y - 6, r=19, turn=x % 37)
    sc.thing("jack", 420, ROW_Y - 6, r=19, turn=33)
    sc.thing("din", 520, ROW_Y - 6, r=20)
    pr.text((298, ROW_Y + 36), "INSTRUMENTS", SEMI, 17.5, PRINT, track=.8)
    pr.text((236, ROW_Y + 13), "1", SEMI, 17.5, PRINT)
    pr.text((360, ROW_Y + 13), "2", SEMI, 17.5, PRINT)
    pr.text((420, ROW_Y + 36), "OUTPUT", SEMI, 17.5, PRINT, track=.8)
    pr.text((520, ROW_Y + 36), "FOOT CONTROL", SEMI, 17.5, PRINT, track=.2)
    pr.mark(gc_mark, 612, ROW_Y + 8, 72, PRINT)
    pr.text((POWER_X, ROW_Y - 57), "ON", SEMI, 18, PRINT, track=1)
    pr.text((POWER_X, ROW_Y + 42), "POWER SW.", SEMI, 17.5, PRINT, track=.3)

    # ---- our deck ------------------------------------------------------------------------------------------------
    dx0, dy0, dw, dh = DECK
    d.rounded_rectangle([dx0 + 9, dy0 + 9, dx0 + dw - 9, dy0 + dh - 9], radius=14, fill=(24, 24, 26, 255))
    d.rounded_rectangle([dx0 + 14, dy0 + 14, dx0 + dw - 14, dy0 + dh - 14], radius=10, outline=(176, 176, 168, 255), width=1.2)
    pr.text((dx0 + dw / 2, 40), "OUR ADDITIONS", SEMI, 18, PRINT, track=5)
    for sx in (-1, 1):
        d.line([(dx0 + dw / 2 + sx * 104, 40), (dx0 + dw / 2 + sx * 196, 40)], fill=(150, 150, 144), width=1.2)
    for c_, names in enumerate((("SPEED", "INTENSITY", "MODE", "MIX"), ("THROB", "DRIVE", "STEREO", "TONE"),
                                ("SYNC", "DIVISION", "RAMP"), ("VOLUME", "LEVEL", "ENGAGE"))):
        for r, t in enumerate(names):
            pr.text((COLS[c_], ROWS[r] + NAME_DY), t, SEMI, 18.5, PRINT, track=1.1)
    cx_, cy_, cw_, ch_ = CURVE
    sc.screen(cx_ + cw_ / 2, cy_ + ch_ / 2, cw_, ch_, (14, 18, 18), bezel=5, height=.05, metal=.6, rough=.35, radius=8)
    pr.text((cx_ + cw_ / 2, cy_ + ch_ + 19), "LAMP LIGHT", SEMI, 17.5, PRINT, track=2)

    # ---- hardware from the live table -----------------------------------------------------------------------------
    skin.scene(sc, widgets, SEMI, window=(9, 9, 11), rim=(72, 72, 70), key=(44, 44, 48))
    sc.toggle("rocker", ROCK_X, KNOB_Y, (-1, 1), 1.0, rocker=list(ROCKER), colors=[(150, 14, 14), (232, 230, 222)], patch=[126, 80, -3])
    sc.toggle("power", POWER_X, ROW_Y - 8, (-1, 1), 1.0, axis="y", patch=[72, 88, -4])
    return sc
