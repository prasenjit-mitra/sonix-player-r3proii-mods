#!/usr/bin/env python3
"""Writes the Springboard home's icon pack (material_pack.py, round icons in the
2017-18 Pixel launcher style) into icons.c/.h.

    <python with Pillow, numpy and cairosvg> -I gen_springboard_material.py ~/src/sonix-player/sonix-player [preview.png]

The earlier pack (Sonix's own artwork cropped to fill the icon) is gen_springboard_icons.py.

For every icon it writes copies in RGB565A8 (the screen's own RGB565, then an
alpha plane), made once here so the player never scales or converts an icon:

    icon_sb_<name>    96 px   the home grid, the dock and an open folder
    icon_sbm_<name>   22 px   the 3 x 3 preview drawn on a folder's icon
    icon_sbw_music    190 px  the widget's picture while nothing is loaded

Every earlier "// springboard:" block and its extern are replaced, so the
script can be run again after a change.
"""
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import material_pack  # noqa: E402

TILE = 96
SIZES = [("sb", TILE), ("sbm", 22)]
EXTRA = [("sbw", 190, "music")]
ICONS = material_pack.ICONS
TAG = "// springboard:"


# ---------------------------------------------------------------------------
# icons.c / icons.h
# ---------------------------------------------------------------------------

def rgb565a8(im):
    """RGB565 little-endian, then one alpha byte a pixel (LVGL's RGB565A8)."""
    a = np.asarray(im).astype(np.uint16)
    r, g, b, al = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    px = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    return px.astype("<u2").tobytes() + al.astype(np.uint8).tobytes()


def c_array(data):
    lines = []
    for i in range(0, len(data), 12):
        lines.append("\t" + ", ".join("0x%02x" % v for v in data[i:i + 12]) + ",")
    return "\n".join(lines)


def main():
    src = sys.argv[1]
    preview = sys.argv[2] if len(sys.argv) > 2 else None
    cpath = os.path.join(src, "src/gui/shell/icons.c")
    hpath = os.path.join(src, "src/gui/shell/icons.h")
    c = open(cpath).read()
    h = open(hpath).read()

    # Out with every earlier block and declaration.
    c = re.sub(r"\n*%s[^\n]*\nstatic const uint8_t icon_sb[mw]?_\w+_data\[\] = \{.*?\n\};\n\n"
               r"(?:const )?lv_image_dsc_t icon_sb[mw]?_\w+ = \{.*?\n\};\n" % re.escape(TAG), "\n", c, flags=re.S)
    c = c.rstrip("\n") + "\n"
    h = re.sub(r"extern (?:const )?lv_image_dsc_t icon_sb[mw]?_\w+;\n", "", h)

    sheet = None
    if preview:
        cols = 8
        sheet = Image.new("RGBA", (cols * (TILE + 16) + 16, ((len(ICONS) + cols - 1) // cols) * (TILE + 16) + 16),
                          (40, 30, 70, 255))

    jobs = [(n, name, prefix, size) for n, name in enumerate(ICONS) for prefix, size in SIZES]
    jobs += [(-1, name, prefix, size) for prefix, size, name in EXTRA]
    decls = []
    for n, name, prefix, size in jobs:
        im = material_pack.icon(name, size)
        if sheet is not None and prefix == "sb":
            sheet.alpha_composite(im, (16 + (n % 8) * (TILE + 16), 16 + (n // 8) * (TILE + 16)))
        sym = "icon_%s_%s" % (prefix, name)
        c += ("\n%s %s at %dx%d\nstatic const uint8_t %s_data[] = {\n%s\n};\n\n"
              "const lv_image_dsc_t %s = {\n\t.header = {\n\t\t.magic = LV_IMAGE_HEADER_MAGIC,\n"
              "\t\t.cf = LV_COLOR_FORMAT_RGB565A8,\n\t\t.w = %d,\n\t\t.h = %d,\n\t\t.stride = %d,\n\t},\n"
              "\t.data_size = sizeof(%s_data),\n\t.data = %s_data,\n};\n"
              % (TAG, name, size, size, sym, c_array(rgb565a8(im)), sym, size, size, size * 2, sym, sym))
        decls.append("extern const lv_image_dsc_t %s;" % sym)

    h = h.replace("\n\n#endif // ICONS_H", "\n" + "\n".join(decls) + "\n\n#endif // ICONS_H")
    open(cpath, "w").write(c)
    open(hpath, "w").write(h)
    if sheet is not None:
        sheet.save(preview)
    print("ok: %d icons, tile %d px" % (len(ICONS), TILE))


main()
