#!/usr/bin/env python3
"""Draws the Springboard home's icon pack and writes it into icons.c/.h.

    <python with Pillow and numpy> -I gen_springboard_icons.py ~/src/sonix-player/sonix-player [preview.png]

Sonix's own menu artwork (assets/icons/<name>.png, the 140 px stacked glass
cards with their symbol), unchanged, but cropped to what is drawn and scaled so
the artwork itself fills the whole icon: no square behind it. (Tried and
dropped: Lucide glyphs on colour squares, Sonix's white symbols on colour
squares, and the whole artwork on a square of its own colour.)

For every entry it writes
copies in RGB565A8 (the screen's own RGB565, then an alpha plane), made once
here so the player never scales or converts an icon while a page slides:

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

TILE = 96
SIZES = [("sb", TILE), ("sbm", 22)]
EXTRA = [("sbw", 190, "music")]
SS = 2  # the composite of two artworks is made at twice the size

# name: (Sonix artwork, unused, unused). "a+b" lays artwork b, small, over the
# lower right corner of artwork a. (The two colours are kept from the earlier
# glyph style and no longer used: the artwork chooses the square's colour.)
ICONS = {
    "music": ("music", "#FF6170", "#E5233D"),
    "now_playing": ("audiobook-continue", "#FF7FA8", "#E2306C"),
    "music_settings": ("music+settings", "#FF8C7A", "#DE4338"),
    "all": ("all", "#5DBBFF", "#1F7BF0"),
    "album": ("album", "#62DC7E", "#20AE4B"),
    "artist": ("artist", "#FF82B5", "#EC397C"),
    "album_artist": ("album_artist", "#FF8E84", "#E44646"),
    "genre": ("genre", "#C49BFF", "#8C55EE"),
    "year": ("year", "#FF7070", "#E23A3A"),
    "favourites": ("favourites", "#FFD65E", "#F4A600"),
    "most_played": ("most-played", "#FFB366", "#EE7C1B"),
    "playlist": ("playlist", "#B58CFF", "#7A45E6"),
    "explorer": ("explorer", "#55D6CC", "#10A096"),
    "coverflow": ("coverflow", "#EAA6B1", "#C3677B"),
    "smart": ("smart", "#93A3FF", "#5263E6"),
    "tidal": ("tidal", "#3B3B3E", "#0B0B0C"),
    "qobuz": ("qobuz", "#3B3B3E", "#0B0B0C"),
    "radio": ("radio", "#FF7466", "#E2392F"),
    "podcast": ("podcast", "#CC9BFF", "#9A50E0"),
    "navidrome": ("navidrome", "#6B8BFF", "#3048D0"),
    "audiobooks": ("audiobooks", "#FFC461", "#F39100"),
    "books": ("ebook", "#FFBA52", "#F98A00"),
    "file_explorer": ("file-explorer", "#55C8FA", "#1D86E3"),
    "flappy_bird": ("flappy-bird", "#71E17E", "#20B03B"),
    "metronome": ("metronome", "#AAB2BF", "#6C7585"),
    "gearboy": ("gearboy", "#93A0B5", "#58667E"),
    "settings": ("settings", "#AAB1BC", "#69717E"),
    "wifi_settings": ("wifi-settings", "#5ECBFA", "#1D86E3"),
    "bluetooth": ("bluetooth", "#5F9EFF", "#1E61DE"),
    "airplay": ("airplay", "#68D6FF", "#1C99E6"),
    "wifi_transfer": ("wifi-transfer", "#60DC7B", "#1EA548"),
    "sonixlink": ("sonixlink", "#62E4D8", "#15B0A3"),
    "dlna": ("dlna", "#C690FF", "#8B42EA"),
    "dac": ("dac", "#BA98FF", "#784AFD"),
}

TAG = "// springboard:"


def hexrgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def art_image(art_dir, name):
    return Image.open(os.path.join(art_dir, name + ".png")).convert("RGBA")


# ---------------------------------------------------------------------------
# The tile
# ---------------------------------------------------------------------------

def cropped(im):
    """The artwork without its empty margin (anything all but invisible)."""
    alpha = np.asarray(im)[..., 3]
    ys, xs = np.nonzero(alpha > 8)
    return im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))


def fit_rgba(im, box):
    """Scaled so its longer side is `box`, centred on a clear square of that size."""
    w, h = im.size
    k = box / float(max(w, h))
    # Scale in premultiplied alpha, so the soft glass edges do not darken.
    small = im.convert("RGBa").resize((max(1, round(w * k)), max(1, round(h * k))), Image.LANCZOS).convert("RGBA")
    out = Image.new("RGBA", (box, box), (0, 0, 0, 0))
    out.alpha_composite(small, ((box - small.size[0]) // 2, (box - small.size[1]) // 2))
    return out


def make_icon(art_dir, art, size):
    names = art.split("+")
    work = size * SS
    tile = fit_rgba(cropped(art_image(art_dir, names[0])), work)
    if len(names) > 1:
        # The main artwork a little smaller, up and to the left; the second
        # small in the lower right corner, over it.
        tile = Image.new("RGBA", (work, work), (0, 0, 0, 0))
        main = fit_rgba(cropped(art_image(art_dir, names[0])), int(work * 0.86))
        tile.alpha_composite(main, (0, 0))
        badge = fit_rgba(cropped(art_image(art_dir, names[1])), int(work * 0.46))
        tile.alpha_composite(badge, (work - badge.size[0], work - badge.size[1]))
    return tile.convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")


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
    art_dir = os.path.join(src, "assets/icons")
    cpath = os.path.join(src, "src/gui/shell/icons.c")
    hpath = os.path.join(src, "src/gui/shell/icons.h")
    c = open(cpath).read()
    h = open(hpath).read()

    # Out with every earlier block and declaration.
    c = re.sub(r"\n*%s[^\n]*\nstatic const uint8_t icon_sb[mw]?_\w+_data\[\] = \{.*?\n\};\n\n"
               r"const lv_image_dsc_t icon_sb[mw]?_\w+ = \{.*?\n\};\n" % re.escape(TAG), "\n", c, flags=re.S)
    c = c.rstrip("\n") + "\n"
    h = re.sub(r"extern const lv_image_dsc_t icon_sb[mw]?_\w+;\n", "", h)

    sheet = None
    if preview:
        cols = 8
        sheet = Image.new("RGBA", (cols * (TILE + 16) + 16, ((len(ICONS) + cols - 1) // cols) * (TILE + 16) + 16),
                          (40, 30, 70, 255))

    jobs = [(n, name, prefix, size) for n, name in enumerate(ICONS) for prefix, size in SIZES]
    jobs += [(-1, name, prefix, size) for prefix, size, name in EXTRA]
    decls = []
    for n, name, prefix, size in jobs:
        art = ICONS[name][0]
        im = make_icon(art_dir, art, size)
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
