"""art.py - the print on Stairz, drawn from code: a torn white ridge, thin shooting streaks and the character window's
own 5 x 7 lettering. All of it is our own drawing.
MIT, (c) 2026 GreasyCratez."""
import math
import random

# 5 x 7 dot letters for the character window (rows top to bottom, 5 bits each)
_G = {
    "A": "01110 10001 10001 11111 10001 10001 10001", "B": "11110 10001 10001 11110 10001 10001 11110",
    "C": "01110 10001 10000 10000 10000 10001 01110", "D": "11110 10001 10001 10001 10001 10001 11110",
    "E": "11111 10000 10000 11110 10000 10000 11111", "F": "11111 10000 10000 11110 10000 10000 10000",
    "G": "01110 10001 10000 10111 10001 10001 01111", "H": "10001 10001 10001 11111 10001 10001 10001",
    "I": "01110 00100 00100 00100 00100 00100 01110", "J": "00111 00010 00010 00010 00010 10010 01100",
    "K": "10001 10010 10100 11000 10100 10010 10001", "L": "10000 10000 10000 10000 10000 10000 11111",
    "M": "10001 11011 10101 10101 10001 10001 10001", "N": "10001 11001 10101 10011 10001 10001 10001",
    "O": "01110 10001 10001 10001 10001 10001 01110", "P": "11110 10001 10001 11110 10000 10000 10000",
    "Q": "01110 10001 10001 10001 10101 10010 01101", "R": "11110 10001 10001 11110 10100 10010 10001",
    "S": "01111 10000 10000 01110 00001 00001 11110", "T": "11111 00100 00100 00100 00100 00100 00100",
    "U": "10001 10001 10001 10001 10001 10001 01110", "V": "10001 10001 10001 10001 10001 01010 00100",
    "W": "10001 10001 10001 10101 10101 10101 01010", "X": "10001 10001 01010 00100 01010 10001 10001",
    "Y": "10001 10001 01010 00100 00100 00100 00100", "Z": "11111 00001 00010 00100 01000 10000 11111",
    "0": "01110 10001 10011 10101 11001 10001 01110", "1": "00100 01100 00100 00100 00100 00100 01110",
    "2": "01110 10001 00001 00010 00100 01000 11111", "3": "11110 00001 00001 01110 00001 00001 11110",
    "4": "00010 00110 01010 10010 11111 00010 00010", "5": "11111 10000 11110 00001 00001 10001 01110",
    "6": "00110 01000 10000 11110 10001 10001 01110", "7": "11111 00001 00010 00100 01000 01000 01000",
    "8": "01110 10001 10001 01110 10001 10001 01110", "9": "01110 10001 10001 01111 00001 00010 01100",
    "+": "00000 00100 00100 11111 00100 00100 00000", "-": "00000 00000 00000 11111 00000 00000 00000",
    ":": "00000 00100 00000 00000 00000 00100 00000", " ": "00000 00000 00000 00000 00000 00000 00000",
}


def lcd_width(s, px):
    return (len(s) * 6 - 1) * px


def lcd_text(d, cx, cy, s, px, col):
    """Dot lettering centred on cx, cy; px = one dot's pitch."""
    x = cx - lcd_width(s, px) / 2
    y = cy - 3.5 * px
    for ch in s:
        for r, row in enumerate(_G.get(ch, _G[" "]).split()):
            for c, bit in enumerate(row):
                if bit == "1":
                    d.rectangle([x + c * px, y + r * px, x + (c + 1) * px - px * .12, y + (r + 1) * px - px * .12], fill=col)
        x += 6 * px


def jagged(points, amp, seed, depth=4, low=None):
    """A torn edge through `points` (midpoint displacement). low(x) = the highest the edge may go (smallest y) there."""
    rnd = random.Random(seed)
    pts = list(points)
    a = amp
    for _ in range(depth):
        out = [pts[0]]
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            out += [((x0 + x1) / 2 + rnd.uniform(-2, 2), (y0 + y1) / 2 + rnd.uniform(-a, a)), (x1, y1)]
        pts = out
        a *= .58
    if low:
        pts = [(x, max(y, low(x))) for x, y in pts]
    return pts


def sliver(x0, x1, y, h, seed):
    """A ragged strip of rock: a thin torn shape from x0 to x1 about y, at most h tall."""
    rnd = random.Random(seed)
    n = max(4, int((x1 - x0) / 9))
    top, bot = [], []
    for i in range(n + 1):
        x = x0 + (x1 - x0) * i / n
        w = math.sin(math.pi * i / n) ** .5
        mid = y + rnd.uniform(-.2, .2) * h
        top.append((x, mid - w * h * rnd.uniform(.15, .5)))
        bot.append((x, mid + w * h * rnd.uniform(.15, .5)))
    return top + bot[::-1]


def gully(edge, x, dx, dy, w, seed):
    """A thin torn vein of rock running down a slope: from just under the ridge at x, dx across and dy down, w wide."""
    rnd = random.Random(seed)
    top = min(edge, key=lambda p: abs(p[0] - x))
    x0, y0 = top[0], top[1] + 4
    left, right = [], []
    for i in range(7):
        t = i / 6
        px, py = x0 + dx * t + rnd.uniform(-3, 3), y0 + dy * t + rnd.uniform(-2, 2)
        half = w * math.sin(math.pi * (t * .85 + .05)) / 2
        left.append((px - half + rnd.uniform(-2, 2), py))
        right.append((px + half + rnd.uniform(-2, 2), py + rnd.uniform(0, 3)))
    return left + right[::-1]


def streaks(d, area, centre, avoid, n, seed, col, clear=9):
    """Thin shooting strokes on circles round `centre`, inside area [x0, y0, x1, y1], `clear` px off every box in avoid."""
    rnd = random.Random(seed)
    cx, cy = centre
    done, tries, got = [], 0, 0
    while got < n and tries < 4000:
        tries += 1
        x, y = rnd.uniform(area[0], area[2]), rnd.uniform(area[1], area[3])
        ox, oy = cx + rnd.uniform(-60, 60), cy + rnd.uniform(-60, 60)    # not all on one circle's centre
        r = math.hypot(x - ox, y - oy)
        a0 = math.atan2(y - oy, x - ox)
        span = rnd.choice((16, 30, 52, 80, 120, 160)) / r
        pts = [(ox + r * math.cos(a0 + span * i / 12), oy + r * math.sin(a0 + span * i / 12)) for i in range(13)]
        if any(not (area[0] <= px <= area[2] and area[1] <= py <= area[3]) for px, py in pts):
            continue
        if any(b[0] - clear <= px <= b[2] + clear and b[1] - clear <= py <= b[3] + clear for px, py in pts for b in avoid):
            continue
        if any(math.hypot(px - qx, py - qy) < 12 for px, py in pts for qx, qy in done):
            continue
        done += pts
        got += 1
        w = rnd.uniform(1.0, 2.4)
        d.line(pts[:7], fill=col, width=w * .6)
        d.line(pts[6:], fill=col, width=w)
