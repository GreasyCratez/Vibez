"""wordmark.py - "Vibez" in our own brush script: bezier strokes swept with a flat, slanted brush. No font file.
MIT, (c) 2026 GreasyCratez."""
import math

from PIL import Image, ImageDraw

# design box 300 x 120. A stroke = list of cubic segments; widths = the brush width at each segment joint.
STROKES = [
    # V: a curled entry, the heavy down stroke, the light up stroke flicking over
    ([((6, 34), (8, 14), (30, 8), (38, 22)), ((38, 22), (48, 38), (42, 68), (47, 90))], [3, 17, 14]),
    ([((47, 90), (60, 68), (72, 34), (84, 16)), ((84, 16), (90, 7), (99, 8), (101, 14))], [13, 6, 3]),
    # i
    ([((103, 49), (101, 62), (92, 80), (98, 87)), ((98, 87), (103, 92), (112, 85), (120, 74))], [13, 12, 3]),
    ([((110, 27), (109, 29), (108, 31), (107, 33))], [11, 12]),
    # b
    ([((120, 74), (135, 52), (154, 24), (156, 12)), ((156, 12), (157, 2), (146, 4), (142, 18)),
      ((142, 18), (136, 40), (128, 70), (127, 87))], [3, 6, 7, 15]),
    ([((129, 66), (137, 52), (156, 46), (160, 61)), ((160, 61), (164, 78), (146, 93), (127, 87))], [5, 14, 6]),
    ([((155, 79), (162, 82), (170, 78), (177, 71))], [4, 4]),
    # e
    ([((177, 71), (188, 70), (204, 62), (202, 52)), ((202, 52), (200, 42), (182, 47), (178, 65)),
      ((178, 65), (173, 86), (190, 95), (212, 79))], [4, 8, 9, 14, 4]),
    # z and its tail, swung back under the word
    ([((212, 55), (220, 45), (232, 56), (250, 47))], [6, 13]),
    ([((250, 47), (240, 60), (224, 74), (212, 86))], [7, 7]),
    ([((212, 86), (228, 76), (240, 92), (262, 84)), ((262, 84), (286, 74), (282, 100), (232, 105)),
      ((232, 105), (170, 111), (90, 106), (36, 112))], [8, 13, 9, 2]),
]
ANGLE = math.radians(-38)          # the flat brush's lean
THIN = 0.42                        # its thickness, of the width


def _bez(p, t):
    a = (1 - t) ** 3; b = 3 * (1 - t) ** 2 * t; c = 3 * (1 - t) * t * t; d = t ** 3
    return (a * p[0][0] + b * p[1][0] + c * p[2][0] + d * p[3][0], a * p[0][1] + b * p[1][1] + c * p[2][1] + d * p[3][1])


def mask(width):
    """The word as an "L" mask `width` px wide."""
    ss = 3
    s = width * ss / 292.0
    im = Image.new("L", (int(300 * s), int(120 * s)), 0)
    d = ImageDraw.Draw(im)
    for segs, ws in STROKES:
        for k, seg in enumerate(segs):
            for i in range(161):
                t = i / 160
                x, y = _bez(seg, t)
                w = ws[k] + (ws[k + 1] - ws[k]) * (.5 - .5 * math.cos(math.pi * t))
                a, b = w / 2 * s, max(1.3, w * THIN / 2) * s
                pts = []
                for j in range(20):
                    u = math.tau * j / 20
                    px, py = a * math.cos(u), b * math.sin(u)
                    pts.append((x * s + px * math.cos(ANGLE) - py * math.sin(ANGLE), y * s + px * math.sin(ANGLE) + py * math.cos(ANGLE)))
                d.polygon(pts, fill=255)
    return im.resize((int(300 * s / ss), int(120 * s / ss)), Image.LANCZOS)
