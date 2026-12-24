#!/usr/bin/env python3
"""Vibez skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the foot pedal (a touch fader for Speed), the console (VOLUME, CHORUS / VIBRATO rocker, INTENSITY, lamp,
          power switch) and our deck: four Q-Link columns.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CH = None
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
VALUE_COL = (255, 214, 156)
W, HT, SS = 1280, 628, 4

PARAMS = ["Level", "Speed", "Volume", "Mode", "Intensity", "Engage", "Mix", "Throb", "Drive", "Stereo", "Tone", "Sync",
          "Division", "Ramp", "Flicker", "Sticky Cell", "Feedback", "Mains", "Audio Lamp", "Starve", "Caps", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES = {"Mode": ["Chorus", "Vibrato"], "Division": ["2/1", "1/1", "1/2", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16"],
           "Caps": ["STOCK", "TINY", "HUGE"]}
BOOLS = ["Engage", "Sync", "Bend"]

# Q-Link columns of the PEDAL page, top to bottom (column A = the most played)
COLUMNS = [["Speed", "Intensity", "Mode", "Mix"], ["Throb", "Drive", "Stereo", "Tone"],
           ["Sync", "Division", "Ramp"], ["Volume", "Level", "Engage"]]

DEMO = {"Level": 0.667, "Speed": 0.55, "Volume": 0.70, "Mode": 0, "Intensity": 0.70, "Engage": 1, "Mix": 1.0, "Throb": 0.5,
        "Drive": 0.25, "Stereo": 0.0, "Tone": 0.5, "Sync": 0, "Division": 4 / 9, "Ramp": 0.10}
DEMO_TEXT = {"Level": "+0.0 dB", "Speed": "2.23 Hz", "Volume": "7.0", "Intensity": "7.0", "Mix": "100 %", "Throb": "50 %",
             "Drive": "25 %", "Stereo": "0 deg", "Tone": "Flat", "Division": "1/4", "Ramp": "0.07 s"}
CURVE_FRAMES, TREAD_FRAMES = 41, 40


def H(name):
    return "Parameter %d" % P[name]


def font(size):
    return ImageFont.truetype(FONT_SEMI, size)


# ------------------------------------------------------------------------------------------------------------------
# Live pictures
# ------------------------------------------------------------------------------------------------------------------
def lamp_curve(throb, n=120, hz=2.3, intensity=.7):
    """The light as a photocell follows it over one turn: the plugin's own lamp model (src/vibez_engine.h)."""
    dt = 1.0 / hz / n / 4
    heat, cool = 1 - math.exp(-dt / .016), 1 - math.exp(-dt / .026)
    bias, swing = .80 - .34 * throb, .56 * intensity
    t, c, out = .3, .05, []
    on, off = 1 - math.exp(-dt / .007), 1 - math.exp(-dt / .045)
    for i in range(n * 4 * 6):
        v = max(0.0, bias + swing * math.sin(math.tau * i / (n * 4)))
        p = v * v
        t += (p - t) * (heat if p > t else cool)
        light = min(1.5, (t / 1.45) ** 3)
        c += (light - c) * (on if light > c else off)          # what a photocell makes of it: quick up, slow down
        if i >= n * 4 * 5 and i % 4 == 0:
            out.append(c ** .7)
    return out


def curve_strip(w, h):
    strip = Image.new("RGBA", (w, h * CURVE_FRAMES), (0, 0, 0, 0))
    peak = max(max(lamp_curve(0.0)), max(lamp_curve(1.0)))
    for f in range(CURVE_FRAMES):
        c = lamp_curve(f / (CURVE_FRAMES - 1))
        low = c.index(min(c))
        c = c[low:] + c[:low]                      # one turn, starting at its darkest
        im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for k in range(1, 4):
            d.line([(k * w * SS // 4, 6 * SS), (k * w * SS // 4, (h - 6) * SS)], fill=(120, 170, 160, 46), width=SS)
        pts = [((6 + (w - 12) * i / (len(c) - 1)) * SS, (h - 9 - (h - 20) * v / peak) * SS) for i, v in enumerate(c)]
        d.polygon(pts + [(pts[-1][0], (h - 7) * SS), (pts[0][0], (h - 7) * SS)], fill=(236, 150, 80, 66))
        g = Image.new("RGBA", im.size, (255, 180, 100, 0))
        ImageDraw.Draw(g).line(pts, fill=(255, 180, 100, 200), width=7 * SS, joint="curve")
        im.alpha_composite(g.filter(ImageFilter.GaussianBlur(3 * SS)))
        ImageDraw.Draw(im).line(pts, fill=(255, 226, 180, 255), width=int(2.6 * SS), joint="curve")
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, f * h))
    return strip


def tread_boxes():
    """Screen rectangles: the touch cell of the treadle, its marker film inside, its value window."""
    px, py, pw, ph = F.PLATE
    cell = CH.rect(px, py, pw, F.SPEED_WIN_Y + 16 - py)
    film = CH.rect(px + 2, py + 16, pw - 4, ph - 32)
    vx, vy = CH.centred(F.TX, F.SPEED_WIN_Y, 106, 26)
    return cell, film, [vx, vy, 106, 26]


def tread_strip(film):
    """The marker riding in the treadle's slot: a chrome bar with a red lamp stripe (toe = fast)."""
    fx, fy, w, h = film
    strip = Image.new("RGBA", (w, h * TREAD_FRAMES), (0, 0, 0, 0))
    for f in range(TREAD_FRAMES):
        v = f / (TREAD_FRAMES - 1)
        u, sv = CH.at(F.TX, F.SLOT_Y[1] + (F.SLOT_Y[0] - F.SLOT_Y[1]) * v, "tread")
        im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        cx, cy = (u - fx) * SS, (sv - fy - 7) * SS
        bw, bh = 58 * SS, 24 * SS
        sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
        ImageDraw.Draw(sh).rounded_rectangle([cx - bw / 2 + 3 * SS, cy - bh / 2 + 7 * SS, cx + bw / 2 + 3 * SS, cy + bh / 2 + 7 * SS], radius=8 * SS, fill=(0, 0, 0, 150))
        im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(3 * SS)))
        d = ImageDraw.Draw(im)
        for k in range(bh // SS):
            t = k * SS / bh
            g = int(244 - 150 * t + (60 if .72 < t < .86 else 0))
            d.line([(cx - bw / 2 + 2 * SS, cy - bh / 2 + k * SS), (cx + bw / 2 - 2 * SS, cy - bh / 2 + k * SS)], fill=(g, g, min(255, g + 4), 255), width=SS)
        d.rounded_rectangle([cx - bw / 2, cy - bh / 2, cx + bw / 2, cy + bh / 2], radius=6 * SS, outline=(36, 36, 40, 255), width=int(1.6 * SS))
        d.rounded_rectangle([cx - bw / 2 + 8 * SS, cy - 3.5 * SS, cx + bw / 2 - 8 * SS, cy + 3.5 * SS], radius=3.5 * SS, fill=(214, 44, 38, 255))
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, f * h))
    return strip


# ------------------------------------------------------------------------------------------------------------------
# Layout table (FLAT page positions; tools/face3d.py builds the 3D scene from it)
# ------------------------------------------------------------------------------------------------------------------
def face_widgets():
    wg = []
    for p, x in (("Volume", F.VOL_X), ("Intensity", F.INT_X)):
        wg.append(dict(kind="knob", param=p, cx=x, cy=F.KNOB_Y, wy=None, size=F.CASE_KNOB, style="case"))
    wg.append(dict(kind="led", param="Engage", cx=F.LAMP_X, cy=F.KNOB_Y, r=14.5, colors=[(255, 44, 30)], off=(84, 14, 14),
                   strip="led_lamp.png", frames=2))

    def deck_knob(p, c, r, ident=None):
        w = dict(kind="knob", param=p, cx=F.COLS[c], cy=F.ROWS[r], wy=F.ROWS[r] + F.WIN_DY, size=F.DECK_KNOB, style="deck",
                 ww=F.WIN_W, wh=F.WIN_H)
        if ident:
            w["id"] = ident
        wg.append(w)

    def deck_key(p, c, r, off, on, ident=None, lit=(255, 176, 96)):
        w = dict(kind="button", param=p, cx=F.COLS[c], cy=F.ROWS[r], w=88, h=46, sizes=[18.5], text=off, text_on=on, lit=lit,
                 ink=(238, 236, 228), ink_on=(26, 14, 8), off="key_%s_off.png" % p.lower(), on="key_%s_on.png" % p.lower(), pad=10, pad_y=12)
        if ident:
            w["id"] = ident
        wg.append(w)

    deck_knob("Speed", 0, 0, "deck speed")
    deck_knob("Intensity", 0, 1, "deck intensity")
    deck_key("Mode", 0, 2, "CHORUS", "VIBRATO")
    deck_knob("Mix", 0, 3)
    for r, p in enumerate(("Throb", "Drive", "Stereo", "Tone")):
        deck_knob(p, 1, r)
    deck_key("Sync", 2, 0, "FREE", "SYNC")
    deck_knob("Division", 2, 1)
    deck_knob("Ramp", 2, 2)
    deck_knob("Volume", 3, 0, "deck volume")
    deck_knob("Level", 3, 1)
    deck_key("Engage", 3, 2, "OFF", "ON", lit=(255, 96, 78))
    return wg


def extra_widgets():
    """The live parts that are ours to place: the rocker and power pictures, their touch areas, the treadle, the curve."""
    out = []
    for name, p in (("rocker", "Mode"), ("power", "Engage")):
        box = CH.patch("tog", name)[2]
        out.append(dict(kind="swimg", param=p, box=box, strip="tog_%s.png" % name, frames=2, film=CH.patch("tog", name)[0]))
    ky = F.KNOB_Y
    out.append(dict(kind="hot", param="Mode", idx=0, n=2, box=CH.rect(372, ky - 34, 76, 134)))
    out.append(dict(kind="hot", param="Mode", idx=1, n=2, box=CH.rect(448, ky - 34, 82, 134)))
    out.append(dict(kind="hot", param="Engage", idx=1, n=1, box=CH.rect(F.POWER_X - 46, F.ROW_Y - 66, 92, 118)))
    cell, film, val = tread_boxes()
    out.append(dict(kind="tread", param="Speed", cell=cell, film=film, val=val, strip="treadle.png", frames=TREAD_FRAMES))
    x, y, w, h = F.CURVE
    out.append(dict(kind="curve", param="Throb", box=CH.rect(x + 2, y + 2, w - 4, h - 4), strip="lamp_curve.png", frames=CURVE_FRAMES))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
R = "%d %d %d %d"
BGC = "ff121214"


def value_label(colour, height=22.0):
    return skin._label(colour, height)


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def column_rect(deck, params):
    """A Q-Link frame round one deck column."""
    b = [w.get("cell") or w["box"] for w in deck if w["param"] in params]
    x0, y0 = min(v[0] for v in b) - 1, min(v[1] for v in b) - 4
    x1, y1 = max(v[0] + v[2] for v in b) + 1, max(v[1] + v[3] for v in b) + 2
    return "%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0)


def build_tui(face, extra, cell_defs):
    cw, chh = next(w for w in extra if w["kind"] == "tread")["cell"][2:]
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    children = []
    # pictures first, then the controls, then the touch areas
    for w in extra:
        p = w["param"]
        remap = [("Data", H(p))]
        if w["kind"] == "swimg":
            children.append(entry(p + " switch", "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "curve":
            children.append(entry("lamp curve", "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "tread":
            x, y = w["cell"][:2]
            fx, fy, fw, fh = w["film"]
            vx, vy, vw, vh = w["val"]
            kids = [skin._focus(cw, chh),
                    entry("knob", "Knob", knob_filmstrip_data(w["strip"], w["frames"], drag="Vertical"), R % (fx - x, fy - y, fw, fh), "No", "Show", "Always"),
                    entry("value", "Label", value_label(VALUE_COL, 23.0), R % (vx - x, vy - y, vw, vh), "No", "Show", "Always")]
            defs.append(("treadle", component_definition(skin._acts("knob overlay"), kids, "00000000")))
            children.append(entry("treadle", "treadle", obj(("version", 1), ("handleName", "Data")), R % tuple(w["cell"]), "Yes", "Hide", "Always", remap=remap))
    order = {"led": 0, "knob": 1, "button": 2}
    for w in sorted(face, key=lambda w_: order[w_["kind"]]):
        children.append(skin.entry_for(w, H, [("Data", H(w["param"]))]))
    for w in extra:
        if w["kind"] == "hot":
            children.append(entry("%s hot %d" % (w["param"], w["idx"]), "Button", button_data("clear.png", "clear.png", w["idx"], w["n"]),
                                  R % tuple(w["box"]), "No", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    deck = [w for w in face if w["cx"] > F.DECK[0]]
    rects = [column_rect(deck, c) for c in COLUMNS]
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, BGC, bg_image="bg_pedal.png")),
                ("qlinkBoundsData", rects))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, BGC, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page)), rects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(COLUMNS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def norm_of(p):
    return float(DEMO.get(p, 0))


def render_preview(bg, face, extra, assets, qrect=None, demo=None):
    norm = (lambda p: float(demo.get(p, DEMO.get(p, 0)))) if demo else norm_of
    text = dict(DEMO_TEXT)
    im = bg.convert("RGBA")
    fr = lambda s, v, n: stomp3d.frame(s, int(round(v * (n - 1))), n)  # noqa: E731
    for w in extra:
        v = norm(w["param"])
        if w["kind"] in ("swimg", "curve"):
            im.alpha_composite(fr(assets[w["strip"]], v, w["frames"]), tuple(w["box"][:2]))
        elif w["kind"] == "tread":
            im.alpha_composite(fr(assets[w["strip"]], v, w["frames"]), tuple(w["film"][:2]))
            x, y, a, b = w["val"]
            ImageDraw.Draw(im).text((x + a / 2, y + b / 2), text["Speed"], font=font(22), fill=VALUE_COL, anchor="mm")
    for w in face:
        skin.preview(im, w, assets, norm, text.get(w["param"], ""), font(21), VALUE_COL)
    if qrect:
        d = ImageDraw.Draw(im)
        x, y, w_, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        F.build(face_widgets()).export(a.scene)
        return
    global CH
    CH = stomp3d.Chassis(CHASSIS)
    face = skin.place(CH, face_widgets())
    extra = extra_widgets()
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    skin.save_parts(CH, face, save, {"case": dict(color=(244, 242, 234), width=5.0, edge=(0, 0, 0, 190)),
                                     "deck": dict(color=(20, 18, 18), width=4.4, edge=(255, 255, 255, 150))}, FONT_SEMI)
    for w in extra:
        if w["kind"] == "swimg":
            save(w["strip"], w["film"])
        elif w["kind"] == "curve":
            save(w["strip"], curve_strip(*w["box"][2:]))
        elif w["kind"] == "tread":
            save(w["strip"], tread_strip(w["film"]))
    bg = CH.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    cell_defs = dict(skin.defs(face, VALUE_COL))
    tui, rects = build_tui(face, extra, cell_defs)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for name, q, demo in (("PEDAL (clean)", None, None), ("PEDAL", rects[0], None),
                              ("PEDAL (vibrato, off)", rects[2], {"Mode": 1, "Engage": 0, "Sync": 1, "Speed": 0.9, "Throb": 1.0,
                                                                  "Volume": 1.0, "Intensity": 0.0})):
            render_preview(bg, face, extra, assets, q, demo).convert("RGB").save(os.path.join(a.preview, "Vibez - %s.png" % name))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Vibez - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
