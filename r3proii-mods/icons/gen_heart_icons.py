#!/usr/bin/env python3
"""Draws the favourite hearts and appends them to icons.c/.h.

    python3 -I gen_heart_icons.py ~/src/sonix-player/sonix-player

heart_line / heart_solid  32 px   the favourite button (white; tinted at run time)
"""
import math
import os
import re
import sys
import types

from PIL import Image, ImageDraw

src = sys.argv[1]
icons = os.path.join(src, "assets/icons")
S = 4  # drawn at four times the size, then scaled down: smooth edges


# The heart everyone knows (the shape of Material's "favorite"): two round
# lobes, a deep notch between them, a clean point. Redrawn on 2026-12-09: the
# user found the old one, a parametric curve with a shallow notch, "weird".
HEART = ("M12 21.35l-1.45-1.32C5.4 15.36 2 12.28 2 8.5 2 5.42 4.42 3 7.5 3c1.74 0 3.41.81 4.5 2.09"
         "C13.09 3.81 14.76 3 16.5 3 19.58 3 22 5.42 22 8.5c0 3.78-3.4 6.86-8.55 11.54L12 21.35z")


def heart(name, size, solid):
    import io
    import cairosvg
    # The shape spans x 2..22, y 3..21.35 of a 24 box: scaled so it is 28/32
    # of the icon wide and centred both ways.
    k = 0.875 * 24 / 20.0
    cx, cy = 12.0, (3 + 21.35) / 2
    move = "translate(12 12) scale(%.4f) translate(%.4f %.4f)" % (k, -cx, -cy)
    if solid:
        body = '<path transform="%s" d="%s" fill="#fff"/>' % (move, HEART)
    else:
        # The outline's outer edge on the filled heart's edge: a stroke of
        # LINE_PX pixels centred on the heart shrunk by half of it.
        line_px = 2.6
        inner = k
        for _ in range(20):
            sw = line_px * 24 / (size * inner)
            inner = 20 * k / (20 + sw)
        move = "translate(12 12) scale(%.4f) translate(%.4f %.4f)" % (inner, -cx, -cy)
        body = ('<path transform="%s" d="%s" fill="none" stroke="#fff" stroke-width="%.3f" '
                'stroke-linejoin="round"/>' % (move, HEART, sw))
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 24 24">%s</svg>'
           % (size * S, size * S, body))
    im = Image.open(io.BytesIO(cairosvg.svg2png(bytestring=svg.encode()))).convert("RGBA")
    im.resize((size, size), Image.LANCZOS).save(os.path.join(icons, name + ".png"))


heart("heart-line", 32, False)
heart("heart-solid", 32, True)

SET = [("heart-line.png", "heart_line", 32), ("heart-solid.png", "heart_solid", 32)]

if "cairosvg" not in sys.modules:
    sys.modules["cairosvg"] = types.ModuleType("cairosvg")
sys.path.insert(0, os.path.join(src, "tools"))
import svg_to_lvgl as t  # noqa: E402

cpath = os.path.join(src, "src/gui/shell/icons.c")
hpath = os.path.join(src, "src/gui/shell/icons.h")
c = open(cpath).read()
h = open(hpath).read()
for out, name, size in SET:
    path = os.path.join(icons, out)
    if size:
        data, w, hh = t.render_color(path, size)
    else:  # at its own size
        im = Image.open(path).convert("RGBA")
        w, hh = im.size
        data = bytearray()
        for r, g, b, a in im.getdata():
            data += bytes((b, g, r, a))
    block = ("// %s, %dx%d\nstatic const uint8_t icon_%s_data[] = {\n%s\n};\n\n"
             "const lv_image_dsc_t icon_%s = {\n\t.header = {\n\t\t.magic = LV_IMAGE_HEADER_MAGIC,\n"
             "\t\t.cf = LV_COLOR_FORMAT_ARGB8888,\n\t\t.w = %d,\n\t\t.h = %d,\n\t\t.stride = %d,\n\t},\n"
             "\t.data_size = sizeof(icon_%s_data),\n\t.data = icon_%s_data,\n};\n"
             % (out, w, hh, name, t.c_array(data), name, w, hh, w * 4, name, name))
    if ("icon_%s_data" % name) in c:
        c = re.sub(r"// %s, \d+x\d+\n.*?\n\};\n.*?\n\};\n" % re.escape(out), lambda m: block, c, flags=re.S)
    else:
        c = c.rstrip("\n") + "\n\n" + block
    decl = "extern const lv_image_dsc_t icon_%s;" % name
    if decl not in h:
        h = h.replace("\n\n#endif // ICONS_H", "\n" + decl + "\n\n#endif // ICONS_H")
open(cpath, "w").write(c)
open(hpath, "w").write(h)
print("ok")
