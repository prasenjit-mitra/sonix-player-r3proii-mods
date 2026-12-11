#!/usr/bin/env python3
"""Puts the round icon pack (material_pack.py) everywhere Sonix shows an app
icon, not only on the Springboard home: every menu tile (classic home, Music,
Streaming, Wireless, Audiobooks, More, Smart playlists), the big pictures on
the DAC / SonixLink / Bluetooth receiver pages, and the service badges in the
player's corner.

    <python with Pillow, numpy and cairosvg> -I gen_system_material.py ~/src/sonix-player/sonix-player

Each icon's pixels are replaced in place in icons.c, at the size and format
(ARGB8888, stored blue, green, red, alpha) the block already has, so no C
code changes. tools/svg_to_lvgl.py would write Sonix's artwork back: run this
script again after it.

The thin white interface symbols (back, search, play, the line icons on the
AirPlay and DLNA pages...) are left alone: they are controls, not app icons.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import material_pack  # noqa: E402

# icons.c symbol -> material_pack name
MAP = {
    "icon_menu_music": "music",
    "icon_menu_all": "all",
    "icon_menu_album": "album",
    "icon_menu_artist": "artist",
    "icon_menu_album_artist": "album_artist",
    "icon_menu_genre": "genre",
    "icon_menu_year": "year",
    "icon_menu_favourites": "favourites",
    "icon_menu_most_played": "most_played",
    "icon_menu_explorer": "explorer",
    "icon_menu_playlist": "playlist",
    "icon_menu_coverflow": "coverflow",
    "icon_menu_smart": "smart",
    "icon_menu_smart_added": "smart_added",
    "icon_menu_smart_played": "smart_played",
    "icon_menu_smart_rated": "smart_rated",
    "icon_menu_smart_never": "smart_never",
    "icon_menu_navidrome": "navidrome",
    "icon_menu_server": "server",
    "icon_menu_streaming": "streaming",
    "icon_menu_wireless": "wireless",
    "icon_menu_wifi_settings": "wifi_settings",
    "icon_menu_bluetooth": "bluetooth",
    "icon_menu_airplay": "airplay",
    "icon_menu_wifi_transfer": "wifi_transfer",
    "icon_menu_sonixlink": "sonixlink",
    "icon_menu_dlna": "dlna",
    "icon_menu_tidal": "tidal",
    "icon_menu_qobuz": "qobuz",
    "icon_menu_radio": "radio",
    "icon_menu_podcast": "podcast",
    "icon_menu_audiobooks": "audiobooks",
    "icon_menu_audiobook_library": "audiobook_library",
    "icon_menu_audiobook_series": "audiobook_series",
    "icon_menu_audiobook_author": "audiobook_author",
    "icon_menu_audiobook_continue": "audiobook_continue",
    "icon_menu_settings": "settings",
    "icon_menu_more": "more",
    "icon_menu_dac": "dac",
    "icon_menu_gearboy": "gearboy",
    "icon_menu_flappy_bird": "flappy_bird",
    "icon_menu_books": "books",
    "icon_menu_file_explorer": "file_explorer",
    "icon_menu_metronome": "metronome",
    "icon_dac_page": "dac",
    "icon_sonixlink_page": "sonixlink",
    "icon_bluetooth_receiver_page": "bluetooth_receiver",
    "icon_qobuz_badge": "qobuz",
    "icon_tidal_badge": "tidal",
    "icon_podcast_badge": "podcast",
}


def c_array(data):
    return "\n".join("\t" + ", ".join("0x%02x" % v for v in data[i:i + 12]) + ","
                     for i in range(0, len(data), 12))


# Descriptors of our own that Sonix has none of: made here at this size the
# first time, filled like the rest afterwards.
NEW = {"icon_menu_server": 112}


def add_descriptor(text, hpath, sym, px):
    text = text.rstrip("\n") + (
        "\n\n// %s, %dx%d\nstatic const uint8_t %s_data[] = {\n0\n};\n\n"
        "const lv_image_dsc_t %s = {\n\t.header = {\n\t\t.magic = LV_IMAGE_HEADER_MAGIC,\n"
        "\t\t.cf = LV_COLOR_FORMAT_ARGB8888,\n\t\t.w = %d,\n\t\t.h = %d,\n\t\t.stride = %d,\n\t},\n"
        "\t.data_size = sizeof(%s_data),\n\t.data = %s_data,\n};\n" % (sym, px, px, sym, sym, px, px, px * 4, sym, sym))
    h = open(hpath).read()
    if "lv_image_dsc_t %s;" % sym not in h:
        h = h.replace("\n\n#endif // ICONS_H", "\nextern const lv_image_dsc_t %s;\n\n#endif // ICONS_H" % sym)
        open(hpath, "w").write(h)
    return text


def main():
    path = os.path.join(sys.argv[1], "src/gui/shell/icons.c")
    hpath = os.path.join(sys.argv[1], "src/gui/shell/icons.h")
    text = open(path).read()
    for sym, name in MAP.items():
        # const until gen_eink_icons.py takes it off the ones it swaps
        pat_hdr = r"(?:const )?lv_image_dsc_t %s = \{.*?\.cf = (\w+),\s*\.w = (\d+),\s*\.h = (\d+)," % sym
        hdr = re.search(pat_hdr, text, re.S)
        if not hdr and sym in NEW:
            text = add_descriptor(text, hpath, sym, NEW[sym])
            hdr = re.search(pat_hdr, text, re.S)
        assert hdr, sym
        cf, w, h = hdr.group(1), int(hdr.group(2)), int(hdr.group(3))
        assert cf == "LV_COLOR_FORMAT_ARGB8888" and w == h, (sym, cf, w, h)
        raw = material_pack.icon(name, w).tobytes()
        bgra = bytearray(len(raw))
        bgra[0::4], bgra[1::4], bgra[2::4], bgra[3::4] = raw[2::4], raw[1::4], raw[0::4], raw[3::4]
        pat = re.compile(r"(static const uint8_t %s_data\[\] = \{\n).*?(\n\};)" % sym, re.S)
        assert len(pat.findall(text)) == 1, sym
        text = pat.sub(lambda m: m.group(1) + c_array(bgra) + m.group(2), text)
        print("%-32s %3d px  %s" % (sym, w, name))
    open(path, "w").write(text)
    print("ok: %d icons" % len(MAP))


if __name__ == "__main__":
    main()
