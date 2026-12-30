"""Stairz's pages as stomp3d scenes, in flat page positions: a wide deep red pedal with thin white streaks and a torn white
ridge across its lower third, its matching deck, the LINES page (sixteen faders) and the RANDOM page. make_skin.py --scene
exports them, tools/stomp3d/bake.py bakes tools/chassis*/. The arrangement and colours follow the pedal it is a study of
(character window, one large black knob, four white knobs in a row, three footswitches on the white base); the ridge, the
streaks and the lettering are our own drawing.
MIT, (c) 2026 GreasyCratez.
"""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import art      # noqa: E402
import gc_mark  # noqa: E402
import skin     # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
BOLD = os.path.join(HERE, "fonts", "TitilliumWeb-Bold.ttf")

RED, RED_DARK = (120, 0, 0), (110, 0, 0)
WHITE, SNOW = (250, 244, 242), (228, 234, 240)
INK_RED = (112, 8, 12)
PALE, RULE = (255, 214, 210), (226, 150, 146)
GLASS = (30, 5, 7)
LCD_BLUE, LCD_TEXT, LCD_CELL = (20, 52, 150), (214, 236, 255), (176, 222, 240)

PEDAL = (22, 38, 652, 560)
LCD = (70, 112, 326, 118)                               # the window's bezel (flat)
SCALE_LCD = (82, 122, 302, 46)                          # the scale's name, a moving picture
BLOCKS = (82, 178, 302, 40)                             # the steps in use, another
SCALE_KNOB = (532, 174, 88)
ROW = 298
TOP = (("Rate", 96), ("Line 1", 190), ("Line 2", 284), ("Mix", 378))
KNOB = 66
NAME_Y = 356
KEYS = (("Roll", 492), ("Restart", 594))
KEY_Y, KEY_D = 306, 52
FOOT_Y, FOOT_D = 526, 60
FOOTS = (("Pause", 106), ("Step", 348), ("Engage", 590))
LEDS = {"Pause": (106, 470), "Engage": (590, 470)}

DECK = (694, 38, 566, 560)
COLS = (789, 977, 1165)
HEAD_Y, FRAME_Y, FRAME_Y1, FRAME_W = 62, 80, 589, 178
NAME0, ROW_H = 98, 123                                  # the deck's rows: name, knob 44 px under it, value 42 px under that
DECK_KNOB = 52
KNOB_DY, VAL_DY = 44, 86
WIN_W, WIN_H = 138, 28

# LINES page
LANE_Y, LANE_W, LANE_H = 66, 134, 52
LANE_X = [130 + 146 * i for i in range(8)]
STEP_X = [70 + 76 * i for i in range(16)]
FAD_Y0, FAD_Y1, FAD_W, FAD_H = 232, 540, 50, 34
FAD_WY = 176
# RANDOM page
RCOLS = (176, 486, 796, 1106)
RHEAD_Y, ROWS = 144, (208, 310, 412, 514)
KX, VX = -56, 40


def styles():
    white = dict(shape="fluted", skirt=(232, 232, 228), cap_color=(240, 240, 236), rough=.34, coat=.35, flutes=7, cap=.90)
    return {"case": dict(white, height=.30), "deck": dict(white, height=.25),
            "big": dict(shape="capped", skirt=(5, 5, 6), cap_color=(214, 216, 220), cap_metal=1.0, cap_rough=.30, rough=.55, coat=.02,
                        cap=.66, height=.40, flutes=40, flange=1.42)}


def _scene(slabs):
    return stomp3d.Scene(slabs=slabs, styles=styles(), camera=dict(zoom=.985, sy=-.008))


def _mottle(pr, rect, seed, n=90):
    """Darker clouds in the enamel."""
    import random
    r = random.Random(seed)
    x, y, w, h = rect
    with pr.layer(opacity=.30, blur=14) as d:
        for _ in range(n):
            cx, cy, s = r.uniform(x + 40, x + w - 40), r.uniform(y + 40, y + h - 40), r.uniform(8, 26)
            d.ellipse([cx - s, cy - s * .6, cx + s, cy + s * .6], fill=(60, 0, 0) if r.random() < .65 else (196, 40, 30))


def _snow(pr, rect, pts, rocks=()):
    """White from the torn edge `pts` down to the foot of the slab (rect), corners rounded like the box; then the rock."""
    x, y, w, h = rect
    k = stomp3d.K
    mask = Image.new("L", (stomp3d.W * k, stomp3d.HT * k), 0)
    md = ImageDraw.Draw(mask)
    md.polygon([(px * k, py * k) for px, py in pts + [(x + w, y + h), (x, y + h)]], fill=255)
    box = Image.new("L", mask.size, 0)
    ImageDraw.Draw(box).rounded_rectangle([(x + 7) * k, (y + 7) * k, (x + w - 7) * k, (y + h - 7) * k], radius=17 * k, fill=255)
    from PIL import ImageChops
    mask = ImageChops.multiply(mask, box)
    ink = Image.new("RGBA", mask.size, SNOW + (255,))
    ink.putalpha(mask)
    pr.im.alpha_composite(ink)
    for poly in rocks:
        pr.d.polygon(poly, fill=RED + (255,))


def _pedal(sc):
    pr = sc.print
    d = pr.d
    _mottle(pr, PEDAL, 3)
    clean = dict(track=1.0, bold=.25)
    # the streaks keep off every word and part
    x, y, w, h = LCD
    avoid = [(x, y, x + w, y + h), (458, 100, 606, 250), (488, 246, 576, 272), (464, 278, 640, 372)]
    avoid += [(tx - 38, ROW - 44, tx + 38, NAME_Y + 12) for _, tx in TOP]
    art.streaks(d, (34, 50, 662, 372), (350, 640), avoid, 40, 23, (248, 236, 236, 255))
    # the ridge: white from here down, tall peaks, thin red gullies on their slopes and a torn band of rock below
    main = [(22, 452), (58, 428), (80, 436), (130, 392), (156, 412), (178, 402), (214, 434), (236, 420), (272, 396), (296, 408), (326, 388),
            (350, 402), (392, 376), (414, 400), (436, 394), (468, 426), (520, 382), (546, 406), (568, 398), (606, 428), (636, 414), (674, 446)]
    edge = art.jagged(main, 7, 5, low=lambda px: 376)
    rocks = [art.sliver(30, 240, 456, 17, 1), art.sliver(462, 664, 455, 16, 2)]
    rocks += [art.gully(edge, px, dx, dy, w, seed) for px, dx, dy, w, seed in
              ((130, -46, 38, 11, 1), (133, 30, 36, 13, 2), (180, 24, 30, 8, 3), (60, -26, 18, 7, 4), (522, -48, 44, 13, 5), (525, 40, 40, 15, 6),
               (570, 32, 28, 8, 7), (638, -16, 26, 7, 8))]
    _snow(pr, PEDAL, edge, rocks)
    pr.text((348, 438), "STAIRZ", SEMI, 58, INK_RED, track=6.0, bold=.8, wide=True)
    # the window
    d.rounded_rectangle([x, y, x + w, y + h], radius=8, fill=(12, 10, 12, 255))
    d.rounded_rectangle([x + 9, y + 8, x + w - 9, y + h - 8], radius=4, fill=LCD_BLUE + (255,))
    pr.text((SCALE_KNOB[0], 258), "SCALE", SEMI, 22, WHITE, **clean)
    for name, tx in TOP:
        pr.text((tx, NAME_Y), name.upper(), SEMI, 21, WHITE, **clean)
    for name, tx in KEYS:
        pr.text((tx, NAME_Y), name.upper(), SEMI, 20, WHITE, **clean)
    for t, tx in FOOTS:
        pr.text((tx, 575), t.upper(), SEMI, 20, INK_RED, **clean)
    pr.mark(gc_mark, 469, 524, 80, INK_RED)


def _column(pr, cx, w, title, y_title, y0, y1):
    pr.text((cx, y_title), title, BOLD, 20, WHITE, track=2.2)
    pr.d.rounded_rectangle([cx - w / 2, y0, cx + w / 2, y1], radius=10, outline=RULE + (255,), width=1.6)


def _names(pr, widgets):
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BOLD, 20 if c.get("kind") == "knob" else 19, WHITE, track=.8)


def _hardware(sc, widgets):
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(216, 180, 178), key=(34, 12, 14))


def build(widgets):
    sc = _scene([dict(id="pedal", rect=list(PEDAL), height=.92, radius=24, color=RED, finish="gloss", finish_opts=dict(spec=.18, coat=.16), bevel=.07, collars=(430, 560)),
                 dict(id="deck", rect=list(DECK), height=.40, radius=18, color=RED_DARK, finish="gloss", finish_opts=dict(spec=.18, coat=.16), bevel=.07)])
    _pedal(sc)
    pr = sc.print
    _mottle(pr, DECK, 9, 60)
    for x, t in zip(COLS, ("MAIN FOUR", "PATTERN", "SOUND")):
        _column(pr, x, FRAME_W, t, HEAD_Y, FRAME_Y, FRAME_Y1)
    _names(pr, widgets)
    x, y, w, h = LCD
    sc.screen(x + w / 2, y + h / 2, w, h, (26, 24, 26), bezel=4, height=.045, metal=.2, rough=.35, radius=8)
    _hardware(sc, widgets)
    return sc


def _page():
    return _scene([dict(id="page", rect=[24, 14, 1232, 600], height=.40, radius=18, color=RED_DARK, finish="gloss", finish_opts=dict(spec=.18, coat=.16), bevel=.07)])


def _foot_ridge(pr, seed):
    """The white ridge along the foot of a full page."""
    rect = (24, 14, 1232, 600)
    main = [(24, 596), (130, 586), (230, 600), (352, 584), (470, 598), (590, 588), (700, 601), (842, 583), (960, 599), (1070, 587), (1160, 600), (1256, 589)]
    edge = art.jagged(main, 5, seed, low=lambda px: 580)
    rocks = [art.sliver(a, a + w, 603, 8, seed + i) for i, (a, w) in enumerate(((60, 130), (300, 90), (520, 150), (790, 80), (980, 140)))]
    _snow(pr, rect, edge, rocks)


def build_lines(widgets):
    sc = _page()
    pr = sc.print
    _mottle(pr, (24, 14, 1232, 560), 21)
    _foot_ridge(pr, 31)
    for i, x in enumerate(STEP_X):
        pr.text((x, 132), "%d" % (i + 1), BOLD, 20, WHITE if i % 4 == 0 else PALE)
    for x in (STEP_X[3] + 38, STEP_X[7] + 38, STEP_X[11] + 38):
        pr.d.line([(x, 118), (x, 570)], fill=RULE, width=1.6)
    _hardware(sc, widgets)
    return sc


def build_random(widgets):
    sc = _page()
    pr = sc.print
    _mottle(pr, (24, 14, 1232, 560), 33)
    _foot_ridge(pr, 57)
    pr.text((150, 62), "STAIRZ", SEMI, 50, WHITE, track=4.0, wide=True, bold=.6)
    pr.text((600, 62), "CHANCE NEVER CHANGES YOUR STORED STEPS", BOLD, 20, PALE, track=1.2)
    art.streaks(pr.d, (240, 24, 1090, 102), (640, 700), [(372, 50, 830, 74), (950, 34, 1052, 90)], 9, 8, (246, 232, 232, 255))
    pr.mark(gc_mark, 1000, 62, 80, WHITE)
    for x, t in zip(RCOLS, ("PITCH CHANCE", "TIME AND MIX", "MORE CHANCE", "PLAY")):
        _column(pr, x, 296, t, 128, 108, 574)
    _names(pr, widgets)
    _hardware(sc, widgets)
    return sc
