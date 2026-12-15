#!/usr/bin/env python3
"""Turns the player's HiBy bitmaps into C: src/gui/shell/hiby_assets.c and .h.

The bitmaps are HiBy's own, taken from the R6 Pro II firmware for the owner's
build. They are kept in assets/hiby-r6proii, which is not part of this
repository and must never be pushed, and so are the two files written here:
when they are absent the drawn stand-ins in icons.c are used instead.

Each entry of the pack's manifest.json names a PNG and the size it is drawn at
on this screen (the R6 Pro II's width is 1080 pixels against our 480), and
says whether it is drawn in white only, so that it can be recoloured, or keeps
its own colours.

    python3 tools/hiby_assets.py            write the two files
    python3 tools/hiby_assets.py --clean    remove them

Needs Pillow. Run from anywhere."""

import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACK = os.path.join(ROOT, "assets", "hiby-r6proii")
OUT_C = os.path.join(ROOT, "src", "gui", "shell", "hiby_assets.c")
OUT_H = os.path.join(ROOT, "src", "gui", "shell", "hiby_assets.h")


def c_array(data, per_line=12):
    return "\n".join("\t" + ", ".join("0x%02x" % b for b in data[i:i + per_line]) + ","
                     for i in range(0, len(data), per_line))


# How a white mark is brought down to its size here, about a third of HiBy's:
# averaged over the pixels each one covers (a box filter, which neither
# sharpens nor rings as Lanczos does at that ratio), softened by a fraction of
# a pixel and given back the weight the averaging takes off. Measured on HiBy's
# own screen, its strokes come out about 1.4 pixels wide with soft edges; a
# plain box shrink gives 1.2 with harder ones, and thickening the source by a
# pixel all round gave 1.7 -- too heavy.
SOFTEN = 0.5  # the Gaussian blur's radius, in pixels of the result
GAIN = 1.18   # the alpha, scaled up by this much after it


def shrink(img, size, white, soft=True):
    """The picture at `size` (see SOFTEN). A white mark is only its alpha; a
    coloured one is averaged with its colours weighted by their alpha, so that
    no dark fringe comes in from the transparent pixels around it."""
    from PIL import Image, ImageFilter
    if white:
        alpha = img.getchannel("A").resize(size, Image.BOX)
        if soft:  # the status bar's small, solid marks are left as drawn
            alpha = alpha.filter(ImageFilter.GaussianBlur(SOFTEN)).point(lambda v: min(255, int(v * GAIN + 0.5)))
        out = Image.new("RGBA", size, (255, 255, 255, 0))
        out.putalpha(alpha)
        return out
    return img.convert("RGBa").resize(size, Image.BOX).convert("RGBA")


def main():
    if "--clean" in sys.argv[1:]:
        for path in (OUT_C, OUT_H):
            if os.path.exists(path):
                os.remove(path)
                print("removed", os.path.relpath(path, ROOT))
        return
    manifest = os.path.join(PACK, "manifest.json")
    if not os.path.exists(manifest):
        sys.exit("no asset pack: %s (the drawn stand-ins in icons.c are used)" % PACK)
    from PIL import Image

    icons = json.load(open(manifest, encoding="utf-8"))["icons"]
    parts = []
    for entry in icons:
        path = os.path.join(PACK, entry["file"])
        img = shrink(Image.open(path).convert("RGBA"), tuple(entry["size"]), entry.get("white", True),
                     entry.get("soft", True))
        raw = img.tobytes()  # RGBA, four bytes to a pixel
        out = bytearray()
        for i in range(0, len(raw), 4):
            # LVGL's ARGB8888 is stored blue, green, red, alpha in memory.
            if entry.get("white", True):
                out += bytes((255, 255, 255, raw[i + 3]))
            else:
                out += bytes((raw[i + 2], raw[i + 1], raw[i], raw[i + 3]))
        name = entry["icon"]
        parts.append(
            "// %s, drawn %dx%d\n"
            "static const uint8_t icon_hiby_%s_data[] = {\n%s\n};\n\n"
            "const lv_image_dsc_t icon_hiby_%s = {\n"
            "\t.header = {\n"
            "\t\t.magic = LV_IMAGE_HEADER_MAGIC,\n"
            "\t\t.cf = LV_COLOR_FORMAT_ARGB8888,\n"
            "\t\t.w = %d,\n"
            "\t\t.h = %d,\n"
            "\t\t.stride = %d,\n"
            "\t},\n"
            "\t.data_size = sizeof(icon_hiby_%s_data),\n"
            "\t.data = icon_hiby_%s_data,\n"
            "};\n"
            % (os.path.basename(path), img.width, img.height, name, c_array(bytes(out)), name,
               img.width, img.height, img.width * 4, name, name))

    with open(OUT_C, "w", encoding="utf-8") as f:
        f.write(
            "/*\n"
            " * GENERATED FILE -- do not edit by hand, do not commit, do not push.\n"
            " * Produced by tools/hiby_assets.py from assets/hiby-r6proii: HiBy's own\n"
            " * bitmaps, for the owner's build only. Without this file the HiBy player\n"
            " * layout draws the stand-ins in icons.c.\n"
            " */\n\n"
            '#include "lvgl/lvgl.h"\n\n#include "hiby_assets.h"\n\n')
        f.write("\n".join(parts))
    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write(
            "/*\n"
            " * GENERATED FILE -- do not edit by hand, do not commit, do not push.\n"
            " * Produced by tools/hiby_assets.py; see hiby_assets.c.\n"
            " */\n\n"
            "#ifndef HIBY_ASSETS_H\n"
            "#define HIBY_ASSETS_H\n\n"
            "#define HIBY_ASSETS 1\n\n")
        for entry in icons:
            f.write("extern const lv_image_dsc_t icon_hiby_%s;\n" % entry["icon"])
        f.write("\n#endif\n")
    print("wrote %s (%d icons)" % (os.path.relpath(OUT_C, ROOT), len(icons)))


if __name__ == "__main__":
    main()
