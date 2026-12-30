#!/usr/bin/env python3
"""Stairz skin: writes the Plugin Skins folder (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the pedal (window naming the scale, Scale knob, four white knobs, Roll and Restart keys, Pause / Step / Engage)
          and its deck: the staircase (as many treads lit as Steps) and three Q-Link columns of four.
  LINES   sixteen faders for one lane at a time; eight lane keys switch between sub-pages (each with its own Q-Links).
  RANDOM  chance per lane, alternate passes, glide type, attack sense, width.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir> [--page lines|random]]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, button_data, knob_overlay_data, menu_overlay_data, overlay_component)  # noqa: E402
import art         # noqa: E402
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import params as T  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CH = None
VALUE_COL = (255, 240, 236)
SS = 4
P = {n: i for i, n in enumerate(T.NAMES)}
DEMO, DEMO_TEXT = dict(T.DEFAULTS), dict(T.TEXTS)
R = "%d %d %d %d"
BGC = "ff5e4330"                                       # the desk's brown, so a late picture never flashes grey


def H(name):
    return "Parameter %d" % P[name]


def pill(pill_w, text, size=19, pill_h=34, track=.4):
    def draw(w, on):
        ink = F.INK_RED if on else F.WHITE
        im = Image.new("RGBA", (w["w"] * SS, w["h"] * SS), (F.SNOW if on else ink) + (0,))
        d = ImageDraw.Draw(im)
        cx, cy = im.width / 2, im.height / 2
        if on:
            d.rounded_rectangle([cx - pill_w * SS / 2, cy - pill_h * SS / 2, cx + pill_w * SS / 2, cy + pill_h * SS / 2], radius=7 * SS, fill=F.SNOW + (255,))
        f = ImageFont.truetype(F.SEMI, int(size * SS))
        x = cx - stomp3d.text_width(F.SEMI, int(size * SS), text, track * SS) / 2
        for c in text:
            d.text((x, cy + size * SS * .35), c, font=f, fill=ink + (255,), anchor="ls")
            x += f.getlength(c) + track * SS
        return im.resize((w["w"], w["h"]), Image.LANCZOS)
    return draw


# ---- the two moving pictures --------------------------------------------------------------------------------------
def film(area, frames, draw, param, name, fname):
    a, b = CH.at(area[0], area[1]), CH.at(area[0] + area[2], area[1] + area[3])
    box = [int(round(a[0])), int(round(a[1])), int(round(b[0] - a[0])), int(round(b[1] - a[1]))]
    w, h = box[2:]
    strip = Image.new("RGBA", (w, h * frames), (0, 0, 0, 0))
    for i in range(frames):
        im = Image.new("RGBA", (w * 3, h * 3), F.LCD_TEXT + (0,))
        draw(ImageDraw.Draw(im), i, w * 3, h * 3)
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, i * h))
    return dict(kind="film", name=name, param=param, box=box, strip=fname, frames=frames, film=strip)


def extra_widgets():
    """The two lines of the character window: the scale's name, and a block for each step in use."""
    def blocks(d, i, w, h):
        pitch = w / 16
        for k in range(16):
            box = [k * pitch + pitch * .10, h * .12, (k + 1) * pitch - pitch * .10, h * .88]
            if k <= i:
                d.rectangle(box, fill=F.LCD_CELL + (255,))
            else:
                d.rectangle(box, outline=F.LCD_CELL + (170,), width=max(2, int(pitch * .09)))

    def scale(d, i, w, h):
        s = T.CHOICES["Scale"][i].upper()
        px = min(h * .76 / 7, w * .96 / (len(s) * 6 - 1))
        art.lcd_text(d, w / 2, h / 2, s, px, F.LCD_TEXT + (255,))
    return [film(F.BLOCKS, 16, blocks, "Steps", "staircase", "stairs.png"), film(F.SCALE_LCD, 15, scale, "Scale", "scale window", "scale_name.png")]


# ---- widgets ------------------------------------------------------------------------------------------------------
def knob(wg, p, x, y):
    wg.append(dict(kind="knob", param=p, cx=x + F.KX, cy=y, wx=x + F.VX, wy=y + 14, size=F.DECK_KNOB, style="deck", ww=F.WIN_W, wh=F.WIN_H,
                   label=p.upper(), label_at=(x + F.VX, y - 20)))
    if p in T.CHOICES:
        wg[-1]["overlay"] = "menu overlay"


def deck_knob(wg, p, x, row):
    y = F.NAME0 + F.ROW_H * row
    wg.append(dict(kind="knob", param=p, cx=x, cy=y + F.KNOB_DY, wx=x, wy=y + F.VAL_DY, size=F.DECK_KNOB, style="deck", ww=F.WIN_W, wh=F.WIN_H,
                   label=p.upper(), label_at=(x, y)))
    if p in T.CHOICES:
        wg[-1]["overlay"] = "menu overlay"


def words(wg, p, x, y, names, widths, gap=6):
    left = x - sum(widths) / 2
    for i, t in enumerate(names):
        wg.append(dict(kind="legend", param=p, idx=i, n=len(names), x=left + sum(widths[:i]), y=y - 12, w=widths[i], h=50, text=t, size=19, track=.4,
                       draw_img=pill(widths[i] - gap, t), img="%s_%d" % (p.lower().replace(" ", "_"), i)))
    wg[-1].update(label=p.upper(), label_at=(x, y - 28))


def key(wg, p, cx, cy, text, w=128, momentary=True, size=21):
    s = p.lower().replace(" ", "_")
    wg.append(dict(kind="button", param=p, cx=cx, cy=cy, w=w, h=48, sizes=[size], text=text, text_on=None, lit=(255, 232, 228), ink=F.WHITE, ink_on=F.INK_RED,
                   off="key_%s_off.png" % s, on="key_%s_on.png" % s, pad=10, pad_y=10, pure=1.0, glow=.55, momentary=momentary))


def ids(wg, pre):
    for w in wg:
        w.setdefault("id", "%s %s %s" % (pre, w["param"], w.get("idx", "")))
    return wg


def face_widgets():
    wg = []
    x, y, d = F.SCALE_KNOB
    wg.append(dict(kind="knob", id="face Scale", param="Scale", cx=x, cy=y, wy=None, size=d, style="big", overlay="menu overlay"))
    for p, x in F.TOP:
        wg.append(dict(kind="knob", id="face " + p, param=p, cx=x, cy=F.ROW, wy=None, size=F.KNOB, style="case"))
    for p, x in F.KEYS:
        s = p.lower()
        wg.append(dict(kind="button", id="face " + p, param=p, cx=x, cy=F.KEY_Y, size=F.KEY_D, draw=lambda d, cx, cy, s_, on: None,
                       lit=(255, 90, 70), color=(24, 20, 22), off="key_%s_off.png" % s, on="key_%s_on.png" % s, pad=8, pad_y=8, pure=1.0,
                       glow=.6, momentary=True))
    for p, col, off in (("Pause", (255, 255, 255), (168, 168, 176)), ("Engage", (60, 150, 255), (92, 112, 150))):
        x, y = F.LEDS[p]
        wg.append(dict(kind="led", param=p, id="lamp " + p, cx=x, cy=y, r=9, strip="led_%s.png" % p.lower(), frames=2, glow_box=46, colors=[col], off=off))
    for p, x in F.FOOTS:
        wg.append(dict(kind="stomp", id="stomp " + p, param=p, cx=x, cy=F.FOOT_Y, size=F.FOOT_D))
    for c, col in enumerate(T.COLUMNS):
        for r, p in enumerate(col):
            deck_knob(wg, p, F.COLS[c], r)
    return ids(wg, "deck")


def lane_widgets(lane=0):
    wg = []
    for i, p in enumerate(T.step_names(lane)):
        wg.append(dict(kind="fader", id="step %d" % (i + 1), param=p, cx=F.STEP_X[i], y0=F.FAD_Y0, y1=F.FAD_Y1, w=F.FAD_W, h=F.FAD_H,
                       color=(236, 236, 238), line=(150, 16, 18), wy=F.FAD_WY, ww=68, wh=30))
    return wg


def random_widgets():
    wg = []
    for c, col in enumerate(T.RANDOM):
        x = F.RCOLS[c]
        for r, p in enumerate(col):
            y = F.ROWS[r]
            if p.startswith("Rnd "):
                words(wg, p, x, y, ("OFF", "PASS", "ROLL"), (78, 86, 86))
            elif p == "Glide Type":
                words(wg, p, x, y, ("SMOOTH", "STEPS"), (112, 112), 8)
            else:
                knob(wg, p, x, y)
                if p.startswith("Chance "):
                    wg[-1]["label"] = "CHANCE"
    key(wg, "Roll", 1166, 62, "ROLL", w=116)
    return ids(wg, "random")


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def page_children(face, extra, prefix=""):
    children = []
    for w in extra:
        children.append(entry(w["name"], "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    order = {"led": 0, "knob": 1, "fader": 1, "legend": 2, "button": 3, "stomp": 4}
    for w in sorted(face, key=lambda w_: order[w_["kind"]]):
        remap = [("Data", H(w["param"]))]
        if w["kind"] == "legend":
            children.append(entry("%s %d" % (w["id"], w["idx"]), "Button", button_data(w["img"] + "_on.png", w["img"] + "_off.png", w["idx"], w["n"]),
                                  R % (w["x"], w["y"], w["w"], w["h"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "fader":
            children.append(entry(prefix + w["id"], "cell " + w["id"], obj(("version", 1), ("handleName", "Data")), R % tuple(w["cell"]), "Yes", "Hide", "Always", remap=remap))
        else:
            children.append(skin.entry_for(w, H, remap))
    return children


def lane_key_box(i):
    return (F.LANE_X[i] - F.LANE_W // 2, F.LANE_Y - F.LANE_H // 2, F.LANE_W, F.LANE_H)


def lane_key_image(i, on):
    w, h = F.LANE_W, F.LANE_H
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([3 * SS, 3 * SS, (w - 3) * SS, (h - 3) * SS], radius=10 * SS, fill=(F.SNOW if on else F.GLASS) + (255,),
                        outline=F.WHITE + (255,), width=2 * SS)
    d.text((w * SS / 2, h * SS / 2), T.LANE_TITLES[i], font=ImageFont.truetype(F.SEMI, 21 * SS), fill=(F.INK_RED if on else F.WHITE) + (255,), anchor="mm")
    return im.resize((w, h), Image.LANCZOS)


def lane_keys():
    out = []
    for i in range(8):
        out.append(entry("lane key %d" % (i + 1), "Button", button_data("lane_%d_on.png" % i, "lane_%d_off.png" % i, i, 8), R % lane_key_box(i),
                         "No", "Show", "Always", remap=[("Data", "CurrentSubTab")]))
    return out


def rects_of(face, columns, chassis):
    parts = [w for w in face if w.get("label") or w["kind"] in ("legend", "fader") or (w["kind"] == "knob" and w["style"] == "deck")]
    return [skin.qrect(parts, c, pad=0 if parts[0]["kind"] == "fader" else 2, ch=None if parts[0]["kind"] == "fader" else chassis) for c in columns]


def step_columns(lane):
    s = T.step_names(lane)
    return [s[i:i + 4] for i in range(0, 16, 4)]


def build_tui(face, extra, lanes, rnd, chl, chr_, cells):
    defs = list(cells.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), BGC)))

    def tab(name, i, sub, kids, bg, q):
        return obj(("version", 1), ("tabName", name), ("fnKeyIndex", i), ("fnKeySubIndex", sub),
                   ("componentDefinition", component_definition([], kids, BGC, bg_image=bg)), ("qlinkBoundsData", q))
    tabs = [tab("PEDAL", 0, 0, page_children(face, extra), "bg_pedal.png", rects_of(face, T.COLUMNS, CH))]
    lrects = []
    for k in range(8):
        lrects.append(rects_of(lanes[k], step_columns(k), chl))
        tabs.append(tab("LINES", 1, k, lane_keys() + page_children(lanes[k], [], "%d " % (k + 1)), "bg_lines.png", lrects[-1]))
    rrects = rects_of(rnd, T.RANDOM, chr_)
    tabs.append(tab("RANDOM", 2, 0, page_children(rnd, []), "bg_random.png", rrects))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(tab("BENT", 3, 0, bchildren, "bg_bent.png", brects))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in T.CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in T.BOOLS]
    names = [k for k, _ in defs]
    if len(set(names)) != len(names):
        sys.exit("make_skin: a definition name is used twice")
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements), ("info", obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))
    return obj(("pageData", page)), lrects, rrects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    pages = [(1, 1, T.COLUMNS)] + [(2, k + 1, step_columns(k)) for k in range(8)] + [(3, 1, T.RANDOM), (4, 1, bent_spec.qlink_columns(bent_spec.SPEC))]
    entries = [obj(("Tab", t), ("SubTab", s), ("Bank Direction", "Column"), ("Q-Links", qmap(c))) for t, s, c in pages]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))), ("Program Mode Q-Links", qmap(T.COLUMNS)))


def render_preview(bg, face, extra, assets, rects=(), demo=None, texts=None, lane=None):
    norm = lambda p: float((demo or {}).get(p, DEMO.get(p, 0)))  # noqa: E731
    text = {**DEMO_TEXT, **(texts or {})}
    im = bg.convert("RGBA")
    if lane is not None:
        for i in range(8):
            im.alpha_composite(assets["lane_%d_%s.png" % (i, "on" if i == lane else "off")], lane_key_box(i)[:2])
    for w in extra:
        im.alpha_composite(stomp3d.frame(assets[w["strip"]], int(round(norm(w["param"]) * (w["frames"] - 1))), w["frames"]), tuple(w["box"][:2]))
    for w in face:
        if w["kind"] == "legend":
            on = int(round(norm(w["param"]) * (w["n"] - 1))) == w["idx"]
            im.alpha_composite(assets[w["img"] + ("_on.png" if on else "_off.png")], (w["x"], w["y"]))
        else:
            skin.preview(im, w, assets, norm, text.get(w["param"], ""), ImageFont.truetype(F.SEMI, 21), VALUE_COL)
    for q in rects:
        x, y, w_, h = map(int, q.split())
        ImageDraw.Draw(im).rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def main():
    global CH
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene")
    ap.add_argument("--page")
    a = ap.parse_args()
    if a.scene:
        widgets, build = {"lines": (lane_widgets, F.build_lines), "random": (random_widgets, F.build_random)}.get(a.page, (face_widgets, F.build))
        build([{k: v for k, v in w.items() if k != "draw_img"} for w in widgets()]).export(a.scene)
        return
    CH = stomp3d.Chassis(os.path.join(HERE, "chassis"))
    chl = stomp3d.Chassis(os.path.join(HERE, "chassis_lines"))
    chr_ = stomp3d.Chassis(os.path.join(HERE, "chassis_random"))
    face = skin.place(CH, face_widgets())
    lane0 = skin.place(chl, lane_widgets(0))
    rnd = skin.place(chr_, random_widgets())
    extra = extra_widgets()
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    pointers = {"case": dict(color=(22, 20, 24), edge=None, bar=True, width=5.6, r0=.14, r1=.66),
                "deck": dict(color=(22, 20, 24), edge=None, bar=True, width=4.8, r0=.14, r1=.66),
                "big": dict(color=(14, 14, 16), edge=(255, 255, 255, 150), bar=True, width=4.6, r0=.08, r1=.50)}
    skin.save_parts(CH, face, save, pointers, F.SEMI)
    for w in lane0:
        w["strip"] = "l_" + w["strip"]
    skin.save_parts(chl, lane0, save, pointers, F.SEMI)
    for w in rnd:                                            # the second page's parts get their own names
        if w["kind"] == "knob":
            w["strip"] = "r_" + w["strip"]
        if w["kind"] == "button":
            w["on"], w["off"] = "r_" + w["on"], "r_" + w["off"]
    skin.save_parts(chr_, rnd, save, pointers, F.SEMI)
    for w in extra:
        save(w["strip"], w["film"])
    for i in range(8):
        for on in (0, 1):
            save("lane_%d_%s.png" % (i, "on" if on else "off"), lane_key_image(i, on))
    bg, bgl, bgr = CH.background(), chl.background(), chr_.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bgl.convert("RGB").save(os.path.join(a.out, "bg_lines.png"), optimize=True)
    bgr.convert("RGB").save(os.path.join(a.out, "bg_random.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    lanes = [[dict(w, param=p) for w, p in zip(lane0, T.step_names(k))] for k in range(8)]
    cells = dict(skin.defs(face, VALUE_COL, height=25.0))
    cells.update(skin.defs(lane0, VALUE_COL, height=25.0))
    cells.update(skin.defs(rnd, VALUE_COL, height=25.0))
    tui, lrects, rrects = build_tui(face, extra, lanes, rnd, chl, chr_, cells)
    for name, data in (("TUI.json", tui), ("Q-Links.json", build_qlinks())):
        with open(os.path.join(a.out, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(data) + "\n")

    if a.preview:
        if os.path.isdir(a.preview):
            shutil.rmtree(a.preview)
        os.makedirs(a.preview)
        rects = rects_of(face, T.COLUMNS, CH)
        bent = bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO)
        shots = [("PEDAL (clean)", render_preview(bg, face, extra, assets)), ("PEDAL (Q-Links)", render_preview(bg, face, extra, assets, rects)),
                 ("LINES 1", render_preview(bgl, lanes[0], [], assets, lane=0)), ("LINES 1 (Q-Links)", render_preview(bgl, lanes[0], [], assets, lrects[0], lane=0)),
                 ("LINES 3 Length", render_preview(bgl, lanes[2], [], assets, lane=2)), ("RANDOM", render_preview(bgr, rnd, [], assets)),
                 ("RANDOM (Q-Links)", render_preview(bgr, rnd, [], assets, rrects)), ("BENT", bent)]
        for name, im in shots:
            im.convert("RGB").save(os.path.join(a.preview, "Stairz - %s.png" % name))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
