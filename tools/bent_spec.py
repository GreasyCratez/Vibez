"""bent_spec.py - Vibez's BENT page: what goes on the opal board (drawn by tools/bent_board.py, the family's shared
board; this file only says what is on this plugin's board).

The board is the swirl's workings: one bulb in the middle, four photocells round it, the four unequal capacitors and
the transistor pairs. The bends:
  FLICKER      the bulb half unscrewed                    -> it drops out and catches at random
  STICKY CELL  tape over one photocell                    -> that cell lags far behind the other three
  FEEDBACK     a bodge wire from stage four to stage one  -> resonance, peaks that ring
  MAINS        a clip lead to the transformer             -> 100 Hz hum shaking the light
  AUDIO LAMP   the input wired to the lamp driver         -> loud playing flares the bulb
  STARVE       a pot in series with the supply            -> dim, lazy lamp and a crooked preamp
  CAPS         STOCK / TINY / HUGE stage capacitors       -> the whole swirl moves up or down
  BEND         the toggle that switches all of it in (down = the stock pedal)
Opal (milky blue-green) solder mask, a lava lamp in the copper, REV GC-109.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file
registers a two-column layout at run time (as other plugins of the family do); bent_board.py stays byte-identical.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

# ---- opal mask and lava lamp mascot, registered at run time -------------------------------------------------------
bb.MASKS["opal"] = dict(sub=(38, 84, 88), pour=(88, 148, 146), hi=(104, 164, 162), hi2=(132, 188, 184), hatch=(126, 182, 178),
                        panel=(14, 34, 38), line=(214, 236, 232), dim=(196, 226, 222), edge=(22, 52, 56), bevel=(130, 186, 182))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "lavalamp":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    poly = lambda pts, fill=255: d.polygon([at(*p) for p in pts], fill=fill)  # noqa: E731
    ell = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    poly([(34, 0), (66, 0), (74, 30), (26, 30)])                       # cap
    poly([(26, 35), (74, 35), (92, 142), (8, 142)])                    # glass
    poly([(8, 147), (92, 147), (68, 172), (32, 172)])                  # collar
    poly([(32, 172), (68, 172), (86, 208), (14, 208)])                 # foot
    for cx, cy, rx, ry in ((47, 60, 11, 14), (58, 96, 19, 17), (38, 116, 12, 10), (52, 138, 30, 9)):   # the wax
        ell(cx, cy, rx, ry, 0)
    for cx, cy, r in ((50, 78, 4), (33, 92, 3)):
        ell(cx, cy, r, r, 0)
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout --------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts ----------------------------------------------------------------------------------------------------
LAMP = (640, 224)
CELLS = ((556, 166), (724, 166), (556, 284), (724, 284))


def transistor(d, x, y, label):
    d.pieslice([bb.P(x - 17), bb.P(y - 17), bb.P(x + 17), bb.P(y + 17)], 150, 390, fill=(24, 24, 28), outline=(110, 112, 120), width=bb.PW(1.2))
    for dx in (-9, 0, 9):
        bb.leads(d, (x + dx, y + 9), (x + dx, y + 24), 2.2)
    bb.silk_text(d, (x - 14, y - 34), label, 13)


def bulb(d, x, y, r=36):
    d.ellipse([bb.P(x - r - 14), bb.P(y - r - 14), bb.P(x + r + 14), bb.P(y + r + 14)], outline=(214, 236, 232), width=bb.PW(1.4))
    d.ellipse([bb.P(x - r), bb.P(y - r), bb.P(x + r), bb.P(y + r)], fill=(252, 222, 150), outline=(176, 140, 80), width=bb.PW(2))
    d.ellipse([bb.P(x - r + 8), bb.P(y - r + 8), bb.P(x + r - 8), bb.P(y + r - 8)], fill=(255, 240, 190))
    pts_ = [(x - 16, y + 18), (x - 10, y - 4)] + [(x - 10 + 4 * k, y - 4 + (-7 if k % 2 else 3)) for k in range(1, 6)] + [(x + 10, y - 4), (x + 16, y + 18)]
    d.line(bb.pts(pts_), fill=(150, 80, 20), width=bb.PW(2.2))
    for k in range(12):
        a = math.tau * k / 12
        d.line(bb.pts([(x + math.cos(a) * (r + 5), y + math.sin(a) * (r + 5)), (x + math.cos(a) * (r + 11), y + math.sin(a) * (r + 11))]),
               fill=(252, 222, 150), width=bb.PW(2))


def parts(d, lyr):
    _ = lyr
    for x, y in CELLS:
        bb.ldr(d, x, y, 17)
    bulb(d, *LAMP)
    bb.silk_text(d, (LAMP[0] - 34, LAMP[1] + 58), "LA1  28V", 13)
    for k, (t, x) in enumerate((("LDR1", 530), ("LDR2", 700), ("LDR3", 530), ("LDR4", 700))):
        bb.silk_text(d, (x, (112 if k < 2 else 310)), t, 13)
    # the four unequal stage capacitors
    for k, t in enumerate(("15n", "220n", "470p", "4n7")):
        x = 428 + k * 74
        bb.film_box(d, x, 410, 50, 22, t)
        bb.silk_text(d, (x - 12, 430), "C%d" % (k + 1), 13)
    transistor(d, 420, 150, "Q1 Q2")
    transistor(d, 420, 290, "Q3 Q4")
    bb.electrolytic(d, 878, 196, 17, "C9 1u")
    bb.resistor(d, 800, 904, 270)
    bb.silk_text(d, (824, 284), "R6 4k7", 13)
    bb.pot(d, 420, 524, 24, "STARVE")
    bb.electrolytic(d, 466, 512, 13, "100u")


SPEC = dict(
    mask="opal",
    title="VIBEZ",
    rev="REV GC-109",
    mascot=("lavalamp", 752, 330, 0.95),
    seed=27,
    top=[
        dict(kind="knob", param="Flicker", name="Flicker", pad_dx=LPAD, to=(LAMP[0] - 40, LAMP[1] - 40),
             path=[lpad(0), (380, lpad(0)[1]), (398, 190), (480, 190), (498, 172), (498, 140), (600, 140), (LAMP[0] - 28, 190)]),
        dict(kind="knob", param="Sticky Cell", name="Sticky Cell", pad_dx=LPAD, to=CELLS[2],
             path=[lpad(1), (380, lpad(1)[1]), (396, 316), (470, 316), (486, 300), (CELLS[2][0] - 18, 286)]),
        dict(kind="knob", param="Feedback", name="Feedback", pad_dx=LPAD, to=(428, 398),
             path=bb.route_hv(lpad(2), (384, 410))),
        dict(kind="knob", param="Mains", name="Mains", pad_dx=LPAD, to=(420, 500),
             path=[lpad(3), (370, lpad(3)[1]), (386, lpad(3)[1] - 16), (386, 470)]),
    ],
    bottom=[
        dict(kind="knob", param="Audio Lamp", name="Audio Lamp", pad_dx=RPAD, to=(LAMP[0] + 44, LAMP[1] - 30),
             path=[rpad(0), (930, rpad(0)[1]), (914, 46), (690, 46), (674, 62), (674, 176)]),
        dict(kind="knob", param="Starve", name="Starve", pad_dx=RPAD, to=(904, 270),
             path=[rpad(1), (930, rpad(1)[1]), (918, 184), (918, 270), (904, 270)]),
        dict(kind="seg", param="Caps", name="Caps", options=["STOCK", "TINY", "HUGE"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(CELLS[0][0] + 20, CELLS[0][1]), (600, CELLS[0][1]), (616, CELLS[0][1] + 16)],
        [(CELLS[1][0] - 20, CELLS[1][1]), (680, CELLS[1][1]), (664, CELLS[1][1] + 16)],
        [(420, 176), (420, 250)],
        [(420, 316), (420, 352), (436, 368), (620, 368), (636, 352), (636, 300)],
        [(442, 520), (480, 520), (496, 540)],
        [(744, 284), (780, 284), (794, 270), (800, 270)],
    ],
    parts=parts,
    tape=[(560, 282, 56, 20, -22, 5), (640, 162, 42, 13, 78, 6)],
    wires=[
        ((436, 140), (470, 96), (660, 100), (LAMP[0] + 20, LAMP[1] - 36), (236, 236, 236)),     # AUDIO -> lamp
        ((675, 410), (690, 490), (300, 480), (420, 312), (240, 200, 40)),                       # FEEDBACK
        ((878, 214), (880, 320), (700, 330), (LAMP[0] + 24, LAMP[1] + 34), (60, 160, 236)),
    ],
    leads=[((386, 470), (LAMP[0] - 20, LAMP[1] + 36), 250, 80, (220, 40, 40), 60)],
    glue=[(LAMP[0] - 46, LAMP[1] + 30, 17, 12)],
    kapton=[(724, 306, 40, 16, 16, 21)],
    sticker=(590, 488),
    notes=[
        (470, 76, "shout at the bulb", 19, -3),
        (744, 118, "loose bulb", 19, 4),
        (478, 320, "blind one eye", 19, -4),
        (446, 456, "round again", 19, 3),
        (672, 444, "hum it", 20, -5),
        (842, 316, "starve it", 19, 4),
        (850, 430, "far out, man", 19, -6),
    ],
    arrows=[],
    skulls=[(350, 60, 10)],
    stars=[(930, 340), (352, 600), (920, 600)],
    tag=(680, 510),
    legend=(560, 548),
)

PRODUCT = "Vibez"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Flicker": (0.3, "30 %"), "Sticky Cell": (0.55, "55 %"), "Feedback": (0.4, "40 %"), "Mains": (0.0, "Off"),
        "Audio Lamp": (0.25, "25 %"), "Starve": (0.45, "45 %"), "Caps": (1, ""), "Bend": (1, "")}
