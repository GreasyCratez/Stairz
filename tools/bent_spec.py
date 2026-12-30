"""bent_spec.py - Stairz's BENT page: what goes on its board (drawn by tools/bent_board.py, the family's shared board;
this file only says what is on this plugin's board).

The board is the pedal's workings: the step counter, the memory of sixteen steps, the two shifters. The bends:
  SHUFFLE  steps come out of order           STUCK    line 2 sticks on a note
  DRAG     the clock drags                   SOUR     the scale goes out of tune
  TORN     the grains tear                   FLIP     the stairs turn upside down
  HICCUP   a step is climbed twice           BEND     the toggle that switches all of it in
Deep plum solder mask ("stairplum"), pale print, a marmot in the copper, REV GC-200.
(The brief named a mountain goat; Divide, Grazerz and Hybridz already have goats or goat horns, so a marmot.)

Q-Links in COLUMNS; bent_board.py stays byte-identical to the family's master (layout registered at run time).
MIT, (c) 2026 GreasyCratez.
"""
from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS["stairplum"] = dict(sub=(36, 12, 40), pour=(78, 30, 80), hi=(96, 42, 98), hi2=(128, 66, 130), hatch=(120, 58, 122),
                             panel=(26, 8, 30), line=(240, 228, 238), dim=(218, 198, 218), edge=(22, 6, 26), bevel=(116, 60, 118))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "marmot":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    line = lambda pts, wd, fill=255: d.line([at(*p) for p in pts], fill=fill, width=int(bb.P(wd * s)), joint="curve")  # noqa: E731
    d.polygon([at(*p) for p in ((10, 150), (10, 138), (44, 138), (44, 126), (140, 126), (140, 150))], fill=255)   # sitting on a step
    oval(72, 92, 34, 40)                                                         # the round body, upright
    oval(116, 110, 26, 9)                                                        # the short bushy tail
    oval(56, 124, 15, 8)                                                         # feet
    oval(90, 124, 15, 8)
    oval(70, 42, 30, 26)                                                         # head
    for side in (-1, 1):
        oval(70 + 25 * side, 20, 8, 8)                                           # small round ears
        oval(70 + 25 * side, 20, 3.5, 3.5, 0)
        oval(70 + 13 * side, 36, 4, 4.5, 0)                                      # eyes
        for dy in (-2, 5):
            line([(70 + 18 * side, 50), (70 + 44 * side, 47 + dy)], 1.6)          # whiskers
        line([(70 + 22 * side, 76), (70 + 14 * side, 92), (70 + 5 * side, 90)], 11, 0)
        line([(70 + 22 * side, 76), (70 + 14 * side, 92), (70 + 5 * side, 90)], 6)
    oval(70, 47, 7, 5, 0)                                                        # nose
    d.rectangle([at(66, 56), at(74, 65)], fill=0)                                # the two front teeth
    line([(70, 56), (70, 65)], 1.5)
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout -----------------------------------------------------------------------------------------
COL_X = (40, 962)
ROW_Y = (44, 186, 328, 470)


def _slot_box(row, col):
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":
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


# ---- the parts -----------------------------------------------------------------------------------------------------
def parts(d, lyr):
    _ = lyr
    ink = (244, 236, 228, 255)
    d.rounded_rectangle([bb.P(486), bb.P(556), bb.P(954), bb.P(587)], radius=bb.P(10), fill=(30, 10, 34, 255))
    for i, t in enumerate(("1-4", "5-8", "9-12", "13-16")):                        # the step memory
        bb.dip(d, 500 + 92 * i, 116, 8, 66, 40, ("STEP", t), socket=False, print_size=13)
    for xy, t in (((640, 162), "SIXTEEN STEPS, TWO LINES"), ((452, 74), "shuffled"), ((494, 512), "torn!"), ((800, 512), "hiccups"), ((862, 290), "sour")):
        bb.silk_text(d, xy, t, 17, fill=ink, bold=True, anchor="mm")
    px = 446
    for k in range(10):                                                            # the staircase in silkscreen
        d.line([(bb.P(px + 30 * k), bb.P(232 - 5 * k)), (bb.P(px + 30 * k + 30), bb.P(232 - 5 * k))], fill=ink, width=int(bb.P(3)))
        d.line([(bb.P(px + 30 * k + 30), bb.P(232 - 5 * k)), (bb.P(px + 30 * k + 30), bb.P(227 - 5 * k))], fill=ink, width=int(bb.P(3)))
    bb.dip(d, 494, 470, 8, 80, 34, ("TORN",), socket=False, print_size=13)
    bb.dip(d, 800, 470, 8, 80, 34, ("HICCUP",), socket=False, print_size=13)
    bb.trimpot(d, 806, 260, 28, 65)
    bb.ceramic(d, 472, 300, 13, "1n")
    bb.glass_diode(d, 470, 380, (178, 110, 180), (30, 30, 30))
    bb.film_box(d, 788, 350, 50, 26, "CLK")


SPEC = dict(
    mask="stairplum",
    title="STAIRZ",
    rev="REV GC-200",
    mascot=("marmot", 570, 262, 1.0),
    seed=200,
    top=[
        dict(kind="knob", param="Shuffle", name="Shuffle", pad_dx=LPAD, to=(470, 116), path=[lpad(0), (384, lpad(0)[1]), (384, 132), (400, 116), (470, 116)]),
        dict(kind="knob", param="Stuck", name="Stuck", pad_dx=LPAD, to=(452, 470), path=[lpad(1), (366, lpad(1)[1]), (366, 450), (386, 470), (452, 470)]),
        dict(kind="knob", param="Drag", name="Drag", pad_dx=LPAD, to=(459, 300), path=[lpad(2), (366, lpad(2)[1]), (402, 300), (459, 300)]),
        dict(kind="knob", param="Sour", name="Sour", pad_dx=LPAD, to=(452, 380), path=[lpad(3), (366, lpad(3)[1]), (400, 380), (452, 380)]),
    ],
    bottom=[
        dict(kind="knob", param="Torn", name="Torn", pad_dx=RPAD, to=(806, 246), path=[rpad(0), (906, rpad(0)[1]), (906, 230), (890, 246), (806, 246)]),
        dict(kind="knob", param="Flip", name="Flip", pad_dx=RPAD, to=(813, 350), path=[rpad(1), (920, rpad(1)[1]), (920, 334), (904, 350), (813, 350)]),
        dict(kind="knob", param="Hiccup", name="Hiccup", pad_dx=RPAD, to=(838, 470), path=[rpad(2), (936, rpad(2)[1]), (936, 454), (920, 470), (838, 470)]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(532, 116), (560, 116)], [(624, 116), (652, 116)], [(716, 116), (744, 116)],
        [(534, 470), (760, 470)],
        [(486, 300), (540, 300), (560, 320)],
        [(792, 260), (760, 260), (730, 290)],
        [(762, 350), (720, 350)],
    ],
    vias=[(560, 320), (730, 290)],
    parts=parts,
    tape=[],
    wires=[((494, 500), (620, 540), (720, 420), (788, 366), (40, 140, 110))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(706, 50, 5),
    notes=[],
    arrows=[],
    skulls=[(650, 514, 11)],
    stars=[(560, 52), (930, 560)],
    tag=(744, 512),
    legend=(574, 566),
)

PRODUCT = "Stairz"
TABS = ["PEDAL", "LINES", "RANDOM", "BENT"]
ACTIVE = 3
DEMO = {"Shuffle": (0.35, "35 %"), "Stuck": (0.5, "50 %"), "Drag": (0.15, "15 %"), "Sour": (0.0, "Off"),
        "Torn": (0.6, "60 %"), "Flip": (0.45, "45 %"), "Hiccup": (0.2, "20 %"), "Bend": (1, "")}
