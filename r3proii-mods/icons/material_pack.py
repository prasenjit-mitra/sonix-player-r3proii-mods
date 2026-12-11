#!/usr/bin/env python3
"""The Springboard icon pack: round icons in the 2017-18 Pixel launcher style.

Modelled on the Pixel launcher icons (Gmail, Maps, Play Music, Calendar,
Contacts...). Each icon is drawn from
vector shapes, never from a bitmap:
  - a circle, in colour or white (88 px of the 96 px image),
  - a flat object in two or three tones of a colour,
  - a long 45-degree shadow behind the object (only on colour circles),
  - a light top edge, a darker bottom edge, a soft light from the top left,
  - a soft shadow under the circle.
Drawn at four times the size and reduced, so the edges stay crisp.
Tidal's mark is from Simple Icons (CC0). Everything else is drawn here.

    import material_pack; material_pack.icon("music", 96) -> PIL RGBA image
    python -I material_pack.py <font.otf> <sheet.png>   # every icon on one sheet
"""
import io, math, sys
import cairosvg
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

SC = 4                   # drawn at 4x, then reduced
CX, CY, R = 96, 92, 88   # the circle in a 192 x 192 design box

TIDAL = ('<g transform="translate(-44 -44) scale(3.667)" fill="#FFFFFF"><path d="M12.012 3.992L8.008 7.996 '
         '4.004 3.992 0 7.996 4.004 12l4.004-4.004L12.012 12l-4.004 4.004 4.004 4.004 4.004-4.004L12.012 12l4.004'
         '-4.004-4.004-4.004zM16.042 7.996l3.979-3.979L24 7.996l-3.979 3.979z"/></g>')


def gear(ro=46, ri=35, teeth=8, hole=15, col="#FFFFFF", holecol="#607D8B"):
    pts = []
    n = teeth * 4
    for i in range(n):
        a = 2 * math.pi * (i - 0.5) / n
        r = ro if (i % 4) in (0, 1) else ri
        pts.append("%.2f %.2f" % (r * math.cos(a), r * math.sin(a)))
    return ('<path d="M%s Z" fill="%s" stroke="%s" stroke-width="5" stroke-linejoin="round"/>'
            '<circle r="%d" fill="%s"/>' % (" L".join(pts), col, col, hole, holecol))


def sector(cx, cy, r, a1, a2, col):
    x1, y1 = cx + r * math.cos(math.radians(a1)), cy + r * math.sin(math.radians(a1))
    x2, y2 = cx + r * math.cos(math.radians(a2)), cy + r * math.sin(math.radians(a2))
    return ('<path d="M%g %g L%.2f %.2f A%g %g 0 0 1 %.2f %.2f Z" fill="%s" stroke="%s" '
            'stroke-width="7" stroke-linejoin="round"/>' % (cx, cy, x1, y1, r, r, x2, y2, col, col))


# name: (caption, circle colour, background extras, object, long shadow?)
ICONS = {
    "coverflow": ("Cover Flow", "#263238",
        '<defs><linearGradient id="cfr" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#FFF" stop-opacity="0.38"/>'
        '<stop offset="1" stop-color="#FFF" stop-opacity="0"/></linearGradient></defs>'
        '<rect x="-34" y="31" width="68" height="22" fill="url(#cfr)"/>',
        '<defs><linearGradient id="cfa" x1="0" x2="1"><stop offset="0" stop-color="#FFB74D"/><stop offset="1" stop-color="#C75B12"/></linearGradient>'
        '<linearGradient id="cfb" x1="0" x2="1"><stop offset="0" stop-color="#9575CD"/><stop offset="1" stop-color="#4527A0"/></linearGradient></defs>'
        '<path d="M-74 -31 L-56 -26 V14 L-74 19 Z" fill="url(#cfa)" stroke="url(#cfa)" stroke-width="3" stroke-linejoin="round"/><path d="M-60 -37 L-32 -29 V17 L-60 25 Z" fill="url(#cfb)" stroke="url(#cfb)" stroke-width="3" stroke-linejoin="round"/><g transform="scale(-1 1)"><path d="M-74 -31 L-56 -26 V14 L-74 19 Z" fill="url(#cfa)" stroke="url(#cfa)" stroke-width="3" stroke-linejoin="round"/><path d="M-60 -37 L-32 -29 V17 L-60 25 Z" fill="url(#cfb)" stroke="url(#cfb)" stroke-width="3" stroke-linejoin="round"/></g>'
        '<rect x="-34" y="-40" width="68" height="68" rx="4" fill="#FFFFFF"/>'
        '<circle cy="-6" r="23" fill="#263238"/><circle cy="-6" r="16" fill="none" stroke="#37474F" stroke-width="2"/>'
        '<circle cy="-6" r="8.5" fill="#FF7043"/><circle cy="-6" r="2.6" fill="#FFFFFF"/>', True),
    "podcast": ("Podcasts", "#7E57C2", "",
        '<path d="M-44 -48 A54 54 0 0 0 -44 14" fill="none" stroke="#B39DDB" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M44 -48 A54 54 0 0 1 44 14" fill="none" stroke="#B39DDB" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M-30 -2 A30 30 0 0 0 30 -2" fill="none" stroke="#EDE7F6" stroke-width="7" stroke-linecap="round"/>'
        '<rect x="-4" y="26" width="8" height="18" fill="#EDE7F6"/><rect x="-20" y="40" width="40" height="9" rx="4.5" fill="#EDE7F6"/>'
        '<rect x="-17" y="-52" width="34" height="62" rx="17" fill="#FFFFFF"/>'
        '<path d="M-17 -30 H17 M-17 -20 H17 M-17 -10 H17" stroke="#D1C4E9" stroke-width="3"/>', True),
    "tidal": ("Tidal", "#111214", "", TIDAL, True),
    "qobuz": ("Qobuz", "#111214", "",
        '<circle cx="-4" cy="-4" r="36" fill="none" stroke="#FFFFFF" stroke-width="14"/>'
        '<circle cx="-4" cy="-4" r="20" fill="none" stroke="#5F6368" stroke-width="2.5"/>'
        '<circle cx="-4" cy="-4" r="9" fill="#FFFFFF"/>'
        '<path d="M22 22 L44 44" stroke="#FFFFFF" stroke-width="15" stroke-linecap="round"/>', True),
    "wifi_settings": ("Wi-Fi", "#1E88E5", "",
        sector(0, 40, 80, -135, -45, "#90CAF9") + sector(0, 40, 57, -135, -45, "#BBDEFB")
        + sector(0, 40, 33, -135, -45, "#FFFFFF"), True),
    "bluetooth": ("Bluetooth", "#1565C0", "",
        '<path d="M-24 -22 L22 22 L0 46 V-46 L22 -22 L-24 22" fill="none" stroke="#FFFFFF" stroke-width="10" '
        'stroke-linejoin="round" stroke-linecap="round"/>', True),
    "airplay": ("AirPlay", "#FAFAFA", "",
        '<rect x="-48" y="-46" width="96" height="70" rx="8" fill="#37474F"/>'
        '<rect x="-40" y="-38" width="80" height="54" rx="3" fill="#29B6F6"/>'
        '<path d="M-40 -38 H24 L-40 16 Z" fill="#4FC3F7"/>'
        '<path d="M0 6 L32 46 H-32 Z" fill="#1E88E5" stroke="#FAFAFA" stroke-width="7" stroke-linejoin="round" paint-order="stroke"/>'
        '<path d="M0 6 L32 46 H-32 Z" fill="#1E88E5" stroke="#1E88E5" stroke-width="3" stroke-linejoin="round"/>', False),
    "wifi_transfer": ("Transfer", "#43A047", "",
        '<rect x="-25" y="-14" width="14" height="60" rx="3" fill="#FFFFFF"/>'
        '<path d="M-18 -48 L4 -16 H-40 Z" fill="#FFFFFF" stroke="#FFFFFF" stroke-width="6" stroke-linejoin="round"/>'
        '<rect x="11" y="-46" width="14" height="60" rx="3" fill="#C8E6C9"/>'
        '<path d="M18 48 L40 16 H-4 Z" fill="#C8E6C9" stroke="#C8E6C9" stroke-width="6" stroke-linejoin="round"/>', True),
    "navidrome": ("Navidrome", "#3949AB", "",
        '<circle r="56" fill="#1A1F4E"/>'
        '<circle r="47" fill="none" stroke="#283070" stroke-width="2.5"/><circle r="38" fill="none" stroke="#283070" stroke-width="2.5"/>'
        '<path d="M0 0 L39.6 -39.6 A56 56 0 0 1 56 0 Z" fill="#FFFFFF" fill-opacity="0.10"/>'
        '<circle r="23" fill="#8C9EFF"/><path d="M-23 0 A23 23 0 0 0 23 0 Z" fill="#536DFE"/>'
        '<circle r="4.5" fill="#1A1F4E"/>', True),
    # Any Subsonic server other than Navidrome: two rack units and a note.
    "server": ("Subsonic", "#00897B", "",
        '<rect x="-46" y="-44" width="92" height="38" rx="9" fill="#E0F2F1"/>'
        '<rect x="-46" y="2" width="92" height="38" rx="9" fill="#B2DFDB"/>'
        '<circle cx="-29" cy="-25" r="5.5" fill="#00897B"/><circle cx="-29" cy="21" r="5.5" fill="#00897B"/>'
        '<rect x="-14" y="-28" width="38" height="6" rx="3" fill="#80CBC4"/>'
        '<rect x="-14" y="18" width="20" height="6" rx="3" fill="#4DB6AC"/>'
        '<circle cx="36" cy="34" r="24" fill="#EF6C00"/>'
        # the note's own box measured and centred on the badge's centre
        '<g transform="translate(-3.2 2.2)">'
        '<rect x="38" y="16" width="5.5" height="25" rx="2" fill="#FFFFFF"/>'
        '<ellipse cx="33" cy="42" rx="9" ry="7" fill="#FFFFFF"/>'
        '<path d="M43.5 17 Q55 21 52 33" stroke="#FFFFFF" stroke-width="4.5" fill="none" stroke-linecap="round"/></g>', True),
    # The Subsonic servers' own logos, for the server list and "Add new server":
    # Navidrome's disc redrawn from its logo (navidrome/navidrome, GPL-3.0), the
    # others white on their brand colour from Simple Icons (CC0). The names are
    # their makers' trademarks, shown to say which server a row is.
    "srv_navidrome": ("Navidrome", "#0084FF", "", '<circle r="84" fill="none" stroke="#000000" stroke-width="8"/><path d="M-61.8 -16.6 A64 64 0 0 1 -8.9 -63.4" fill="none" stroke="#000000" stroke-width="7" stroke-linecap="round"/><path d="M-45.3 -21.1 A50 50 0 0 1 -15.5 -47.6" fill="none" stroke="#000000" stroke-width="7" stroke-linecap="round"/><path d="M61.8 16.6 A64 64 0 0 1 8.9 63.4" fill="none" stroke="#000000" stroke-width="7" stroke-linecap="round"/><path d="M45.3 21.1 A50 50 0 0 1 15.5 47.6" fill="none" stroke="#000000" stroke-width="7" stroke-linecap="round"/><circle r="30" fill="#FFFFFF" stroke="#000000" stroke-width="7"/><circle r="8" fill="#FFFFFF" stroke="#000000" stroke-width="5"/>', False),
    "srv_jellyfin": ("Jellyfin", "#00A4DC", "", '<g transform="translate(-40.8 -40.8) scale(3.40)"><path d="M12 .002C8.826.002-1.398 18.537.16 21.666c1.56 3.129 22.14 3.094 23.682 0C25.384 18.573 15.177 0 12 0zm7.76 18.949c-1.008 2.028-14.493 2.05-15.514 0C3.224 16.9 9.92 4.755 12.003 4.755c2.081 0 8.77 12.166 7.759 14.196zM12 9.198c-1.054 0-4.446 6.15-3.93 7.189.518 1.04 7.348 1.027 7.86 0 .511-1.027-2.874-7.19-3.93-7.19z" fill="#FFFFFF"/></g>', False),
    "srv_emby": ("Emby", "#52B54B", "", '<g transform="translate(-40.8 -40.8) scale(3.40)"><path d="M11.041 0c-.007 0-1.456 1.43-3.219 3.176L4.615 6.352l.512.513.512.512-2.819 2.791L0 12.961l1.83 1.848c1.006 1.016 2.438 2.46 3.182 3.209l1.351 1.359.508-.496c.28-.273.515-.498.524-.498.008 0 1.266 1.264 2.794 2.808L12.97 24l.187-.182c.23-.225 5.007-4.95 5.717-5.656l.52-.516-.502-.513c-.276-.282-.5-.52-.496-.53.003-.009 1.264-1.26 2.802-2.783 1.538-1.522 2.8-2.776 2.803-2.785.005-.012-3.617-3.684-6.107-6.193L17.65 4.6l-.505.505c-.279.278-.517.501-.53.497-.013-.005-1.27-1.267-2.793-2.805A449.655 449.655 0 0011.041 0zM9.223 7.367c.091.038 7.951 4.608 7.957 4.627.003.013-1.781 1.056-3.965 2.32a999.898 999.898 0 01-3.996 2.307c-.019.006-.026-1.266-.026-4.629 0-3.7.007-4.634.03-4.625Z" fill="#FFFFFF"/></g>', False),
    "srv_plex": ("Plex", "#1F1F1F", "", '<g transform="translate(-40.8 -40.8) scale(3.40)"><path d="M3.987 8.409c-.96 0-1.587.28-2.12.933v-.72H0v8.88s.038.018.127.037c.138.03.821.187 1.331-.249.441-.377.542-.814.542-1.318v-1.283c.533.573 1.147.813 2 .813 1.84 0 3.253-1.493 3.253-3.48 0-2.12-1.36-3.613-3.266-3.613Zm16.748 5.595.406.591c.391.614.894.906 1.492.908.621-.012 1.064-.562 1.226-.755 0 0-.307-.27-.686-.72-.517-.614-1.214-1.755-1.24-1.803l-1.198 1.779Zm-3.205-1.955c0-2.08-1.52-3.64-3.52-3.64s-3.467 1.587-3.467 3.573a3.48 3.48 0 0 0 3.507 3.52c1.413 0 2.626-.84 3.253-2.293h-2.04l-.093.093c-.427.4-.72.533-1.227.533-.787 0-1.373-.506-1.453-1.266h4.986c.04-.214.054-.307.054-.52Zm-7.671-.219c0 .769.11 1.701.868 2.722l.056.069c-.306.526-.742.88-1.248.88-.399 0-.814-.211-1.138-.579a2.177 2.177 0 0 1-.538-1.441V6.409H9.86l-.001 5.421Zm9.283 3.46h-2.39l2.247-3.332-2.247-3.335h2.39l2.248 3.335-2.248 3.332Zm1.593-1.286Zm-17.162-.342c-.933 0-1.68-.773-1.68-1.72s.76-1.666 1.68-1.666c.92 0 1.68.733 1.68 1.68 0 .946-.733 1.706-1.68 1.706Zm18.361-1.974L24 8.622h-2.391l-.87 1.293 1.195 1.773Zm-9.404-.466c.16-.706.72-1.133 1.493-1.133.773 0 1.373.467 1.507 1.133h-3Z" fill="#EBAF00"/></g>', False),
    "srv_nextcloud": ("Nextcloud Music", "#0082C9", "", '<g transform="translate(-40.8 -40.8) scale(3.40)"><path d="M12.018 6.537c-2.5 0-4.6 1.712-5.241 4.015-.56-1.232-1.793-2.105-3.225-2.105A3.569 3.569 0 0 0 0 12a3.569 3.569 0 0 0 3.552 3.553c1.432 0 2.664-.874 3.224-2.106.641 2.304 2.742 4.016 5.242 4.016 2.487 0 4.576-1.693 5.231-3.977.569 1.21 1.783 2.067 3.198 2.067A3.568 3.568 0 0 0 24 12a3.569 3.569 0 0 0-3.553-3.553c-1.416 0-2.63.858-3.199 2.067-.654-2.284-2.743-3.978-5.23-3.977zm0 2.085c1.878 0 3.378 1.5 3.378 3.378 0 1.878-1.5 3.378-3.378 3.378A3.362 3.362 0 0 1 8.641 12c0-1.878 1.5-3.378 3.377-3.378zm-8.466 1.91c.822 0 1.467.645 1.467 1.468s-.644 1.467-1.467 1.468A1.452 1.452 0 0 1 2.085 12c0-.823.644-1.467 1.467-1.467zm16.895 0c.823 0 1.468.645 1.468 1.468s-.645 1.468-1.468 1.468A1.452 1.452 0 0 1 18.98 12c0-.823.644-1.467 1.467-1.467z" fill="#FFFFFF"/></g>', False),
    "radio": ("Radio", "#F4511E", "",
        '<path d="M-26 -30 L22 -60" stroke="#FFFFFF" stroke-width="5" stroke-linecap="round"/>'
        '<circle cx="22" cy="-60" r="5" fill="#FFFFFF"/>'
        '<rect x="-56" y="-30" width="112" height="76" rx="12" fill="#FBE9E7"/>'
        '<circle cx="-22" cy="8" r="26" fill="#BF360C"/><circle cx="-22" cy="8" r="17" fill="#D84315"/>'
        '<circle cx="-22" cy="8" r="6" fill="#FF8A65"/>'
        '<rect x="10" y="-16" width="34" height="20" rx="3" fill="#FF7043"/>'
        '<path d="M16 -6 H38" stroke="#FBE9E7" stroke-width="2"/><path d="M30 -13 V1" stroke="#BF360C" stroke-width="3"/>'
        '<circle cx="18" cy="26" r="7" fill="#BF360C"/><circle cx="36" cy="26" r="7" fill="#FFAB91"/>', True),
    "audiobooks": ("Audiobooks", "#FFA000", "",
        '<path d="M0 -8 Q-22 -18 -42 -12 V40 Q-22 34 0 46 Z" fill="#FFFFFF"/>'
        '<path d="M0 -8 Q22 -18 42 -12 V40 Q22 34 0 46 Z" fill="#FFF3E0"/>'
        '<path d="M-58 18 A58 58 0 0 1 58 18" fill="none" stroke="#5D4037" stroke-width="9" stroke-linecap="round"/>'
        '<rect x="-68" y="2" width="20" height="40" rx="8" fill="#4E342E"/>'
        '<rect x="48" y="2" width="20" height="40" rx="8" fill="#4E342E"/>', True),
    "file_explorer": ("Files", "#FAFAFA", "",
        '<path d="M-52 -40 H-14 L-4 -30 H48 Q52 -30 52 -26 V40 H-52 Z" fill="#1565C0" stroke="#1565C0" stroke-width="6" stroke-linejoin="round"/>'
        '<rect x="-40" y="-26" width="78" height="50" rx="2" fill="#FFFFFF"/>'
        '<path d="M-28 -14 H26" stroke="#CFD8DC" stroke-width="3"/>'
        '<rect x="-55" y="-14" width="110" height="58" rx="6" fill="#2196F3"/>'
        '<path d="M-55 -8 Q-55 -14 -49 -14 H49 Q55 -14 55 -8 V0 H-55 Z" fill="#42A5F5"/>', False),
    "metronome": ("Metronome", "#546E7A", "",
        '<path d="M-16 -54 H16 L42 44 H-42 Z" fill="#A1887F" stroke="#A1887F" stroke-width="10" stroke-linejoin="round"/>'
        '<path d="M-9 -42 H9 L26 18 H-26 Z" fill="#FFF8E1" stroke="#FFF8E1" stroke-width="4" stroke-linejoin="round"/>'
        '<path d="M-5 -30 H5 M-8 -18 H8 M-11 -6 H11" stroke="#D7CCC8" stroke-width="2.5"/>'
        '<rect x="-48" y="24" width="96" height="26" rx="7" fill="#6D4C41"/>'
        '<path d="M0 30 L24 -44" stroke="#37474F" stroke-width="5" stroke-linecap="round"/>'
        '<rect x="7" y="-24" width="18" height="12" rx="3" fill="#FFB300" transform="rotate(-72 16 -18)"/>', True),
    "flappy_bird": ("Flappy Bird", "#4FC3F7",
        '<circle cx="-36" cy="-44" r="16" fill="#E1F5FE"/><circle cx="-16" cy="-48" r="20" fill="#E1F5FE"/>'
        '<rect x="-60" y="-48" width="62" height="16" rx="8" fill="#E1F5FE"/>'
        '<rect x="-100" y="50" width="200" height="60" fill="#7CB342"/><rect x="-100" y="50" width="200" height="8" fill="#9CCC65"/>',
        '<ellipse cx="-6" cy="4" rx="38" ry="33" fill="#FFCA28"/>'
        '<path d="M-40 18 A38 33 0 0 0 30 18 Z" fill="#FFB300"/>'
        '<ellipse cx="-20" cy="10" rx="14" ry="8" fill="#FFE082" transform="rotate(-15 -20 10)"/>'
        '<circle cx="12" cy="-12" r="12" fill="#FFFFFF"/><circle cx="16" cy="-12" r="5.5" fill="#212121"/>'
        '<path d="M26 0 L52 8 L26 18 Z" fill="#FF7043" stroke="#FF7043" stroke-width="5" stroke-linejoin="round"/>', True),
    "gearboy": ("Gearboy", "#5E35B1", "",
        '<path d="M-36 -56 H36 Q42 -56 42 -50 V40 Q42 56 26 56 H-36 Q-42 56 -42 50 V-50 Q-42 -56 -36 -56 Z" fill="#ECEFF1"/>'
        '<rect x="-32" y="-46" width="64" height="46" rx="5" fill="#546E7A"/>'
        '<rect x="-22" y="-39" width="44" height="32" fill="#AED581"/><path d="M-22 -39 H10 L-22 -11 Z" fill="#C5E1A5"/>'
        '<path d="M-24 20 H-8 M-16 12 V28" stroke="#37474F" stroke-width="7" stroke-linecap="round"/>'
        '<circle cx="14" cy="26" r="7" fill="#D81B60"/><circle cx="28" cy="16" r="7" fill="#D81B60"/>', True),
    "music_settings": ("Music settings", "#FF7043", "",
        '<path d="M-32 -46 V46 M0 -46 V46 M32 -46 V46" stroke="#FFCCBC" stroke-width="8" stroke-linecap="round"/>'
        '<circle cx="-32" cy="-12" r="14" fill="#FFFFFF"/><circle cx="0" cy="22" r="14" fill="#FFFFFF"/>'
        '<circle cx="32" cy="-28" r="14" fill="#FFFFFF"/>', True),
    "music": ("Music", "#E53935", "",
        # stems' outer edges sit exactly on each head's widest point; centred between outline and weight
        '<g transform="translate(-5.5 4.6)"><path d="M-17.97 30.00 V-36.00 Q-17.97 -40.00 -13.97 -40.85 L44.03 -53.15 Q48.03 -54.00 48.03 -50.00 V16.00 H38.03 V-31.88 L-7.97 -22.12 V30.00 Z" fill="#FFFFFF"/><ellipse cx="-26" cy="30" rx="18.5" ry="14" transform="rotate(-20 -26 30)" fill="#FFFFFF"/><ellipse cx="30" cy="16" rx="18.5" ry="14" transform="rotate(-20 30 16)" fill="#FFFFFF"/></g>', True),
    "now_playing": ("Now Playing", "#FAFAFA", "",
        '<path d="M-22 -44 L48 0 H-22 Z" fill="#FF4081" stroke="#FF4081" stroke-width="14" stroke-linejoin="round"/>'
        '<path d="M-22 0 H48 L-22 44 Z" fill="#C51162" stroke="#C51162" stroke-width="14" stroke-linejoin="round"/>', False),
    "books": ("Books", "#FB8C00", "",
        '<path d="M-58 -34 Q-28 -44 0 -30 Q28 -44 58 -34 V46 Q28 38 0 50 Q-28 38 -58 46 Z" fill="#6D4C41" stroke="#6D4C41" stroke-width="4" stroke-linejoin="round"/>'
        '<path d="M0 -26 Q-24 -38 -50 -32 V36 Q-24 30 0 42 Z" fill="#FFFFFF"/>'
        '<path d="M0 -26 Q24 -38 50 -32 V36 Q24 30 0 42 Z" fill="#FFF3E0"/>'
        '<path d="M-40 -16 Q-22 -20 -10 -14 M-40 -2 Q-22 -6 -10 0 M-40 12 Q-22 8 -10 14 M10 -14 Q22 -20 40 -16 M10 0 Q22 -6 40 -2 M10 14 Q22 8 40 12" '
        'fill="none" stroke="#FFCC80" stroke-width="3" stroke-linecap="round"/>', True),
    "settings": ("Settings", "#607D8B", "", gear(), True),
}

def render(svg_body, px):
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 192 192">%s</svg>'
           % (px, px, svg_body))
    return np.asarray(Image.open(io.BytesIO(cairosvg.svg2png(bytestring=svg.encode()))).convert("RGBA")).astype(np.float32) / 255


def over(dst, src):
    a = src[..., 3:4]
    out = dst.copy()
    out[..., :3] = src[..., :3] * a + dst[..., :3] * dst[..., 3:4] * (1 - a)
    out[..., 3:4] = a + dst[..., 3:4] * (1 - a)
    nz = out[..., 3:4] > 0
    out[..., :3] = np.where(nz, out[..., :3] / np.maximum(out[..., 3:4], 1e-6), 0)
    return out


def icon(name, outpx=96):
    _, col, bgx, obj, longsh = ICONS[name]
    P = outpx * SC
    g = '<g transform="translate(%d %d)">%%s</g>' % (CX, CY)
    clip = '<defs><clipPath id="c"><circle cx="%d" cy="%d" r="%d"/></clipPath></defs>' % (CX, CY, R)
    base = render(clip + '<g clip-path="url(#c)"><circle cx="%d" cy="%d" r="%d" fill="%s"/>%s</g>'
                  % (CX, CY, R, col, g % bgx), P)
    fg = render(g % obj, P)
    disc = render('<circle cx="%d" cy="%d" r="%d" fill="#000"/>' % (CX, CY, R), P)[..., 3]

    # long shadow: the object's outline dragged down-right to the edge, fading
    m = fg[..., 3]
    L = int(70 * SC / 2)
    sh = np.zeros_like(m)
    for k in range(1, L):
        s = np.zeros_like(m)
        s[k:, k:] = m[:-k, :-k]
        sh = np.maximum(sh, s * (1 - k / L))
    strength = 0.22 if longsh else 0.0
    shadow = np.zeros_like(fg)
    shadow[..., 3] = sh * strength * disc
    # a tight key shadow right under the object (on white circles this is all)
    key = Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6 * SC))
    key = np.asarray(key).astype(np.float32) / 255
    key = np.roll(key, int(1.5 * SC), axis=0)
    ks = np.zeros_like(fg)
    ks[..., 3] = key * (0.20 if longsh else 0.28) * disc

    face = over(over(over(base, shadow), ks), fg)
    # finish: a soft light from the top left, a tint on the top edge, a shade on the bottom edge
    fin = render(
        '<defs><radialGradient id="h" cx="0.3" cy="0.2" r="0.9"><stop offset="0" stop-color="#FFF" stop-opacity="0.12"/>'
        '<stop offset="1" stop-color="#FFF" stop-opacity="0"/></radialGradient>'
        '<linearGradient id="e" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#FFF" stop-opacity="0.35"/>'
        '<stop offset="0.5" stop-color="#FFF" stop-opacity="0"/><stop offset="0.5" stop-color="#000" stop-opacity="0"/>'
        '<stop offset="1" stop-color="#000" stop-opacity="0.30"/></linearGradient></defs>'
        '<circle cx="%d" cy="%d" r="%d" fill="url(#h)"/>'
        '<circle cx="%d" cy="%d" r="%g" fill="none" stroke="url(#e)" stroke-width="1.6"/>' % (CX, CY, R, CX, CY, R - 0.8), P)
    face = over(face, fin)

    # the circle's own shadow: ambient + key light from above
    dm = Image.fromarray((disc * 255).astype(np.uint8))
    amb = np.asarray(dm.filter(ImageFilter.GaussianBlur(1.0 * SC))).astype(np.float32) / 255
    kl = np.roll(np.asarray(dm.filter(ImageFilter.GaussianBlur(2.2 * SC))).astype(np.float32) / 255, int(2.5 * SC), axis=0)
    drop = np.zeros_like(face)
    drop[..., 3] = np.clip(amb * 0.18 + kl * 0.26, 0, 1)
    out = over(drop, face)
    im = Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8), "RGBA")
    return im.convert("RGBa").resize((outpx, outpx), Image.LANCZOS).convert("RGBA")



# Icons whose object is already dark on its colour circle (Navidrome's disc):
# turned over like the others they come out pale, so they keep their tones.
EINK_KEEP_TONES = {"navidrome", "srv_navidrome"}


def icon_eink(name, outpx=96):
    """The same icon as an e-book reader would draw it (the e-ink look,
    modelled on Kindle and Kobo readers): a paper
    circle inside a thin ink ring, the object in ink and greys, and nothing
    else -- no colour, no long shadow, no light, no drop shadow. On a colour
    circle the object was light on dark, so its tones are turned over (white
    becomes ink); on a white circle it was dark on light and keeps its tones.
    """
    _, col, bgx, obj, longsh = ICONS[name]
    P = outpx * SC
    g = '<g transform="translate(%d %d)">%%s</g>' % (CX, CY)
    # A soft ring: thin, and a dark grey rather than black, which looked too
    # harsh. Thicker in the design box on
    # the small copies, so it still shows at 22 px.
    ring = 4.0 if outpx >= 40 else 9.0
    RING_INK = "#666666"  # one of the e-ink filter's sixteen greys, so it is drawn smooth
    OBJ_INK = 34 / 255  # the object's darkest tone, on one of those greys: e-ink black, not pure black
    base = render('<circle cx="%d" cy="%d" r="%g" fill="#FFFFFF"/>' % (CX, CY, R - ring / 2), P)
    fg = render(g % obj, P)
    rgb = fg[..., :3]
    lum = rgb[..., 0] * 0.299 + rgb[..., 1] * 0.587 + rgb[..., 2] * 0.114
    c = col.lstrip("#")
    circle_lum = (int(c[0:2], 16) * 0.299 + int(c[2:4], 16) * 0.587 + int(c[4:6], 16) * 0.114) / 255
    if circle_lum > 0.8 or name in EINK_KEEP_TONES:
        tone = OBJ_INK + np.clip(lum, 0, 1) * (1 - OBJ_INK) * 0.92  # dark on light already: keep it
    else:
        tone = np.clip(1.0 - lum, 0, 1)  # light on a colour: white becomes ink
        tone = np.where(lum > 0.86, 0.0, tone)  # the white of the object: full ink
        tone = OBJ_INK + tone * (1 - OBJ_INK)
    ink = fg.copy()
    ink[..., 0] = ink[..., 1] = ink[..., 2] = tone
    face = over(base, ink)
    rim = render('<circle cx="%d" cy="%d" r="%g" fill="none" stroke="%s" stroke-width="%g"/>'
                 % (CX, CY, R - ring / 2, RING_INK, ring), P)
    face = over(face, rim)
    im = Image.fromarray((np.clip(face, 0, 1) * 255).astype(np.uint8), "RGBA")
    return im.convert("RGBa").resize((outpx, outpx), Image.LANCZOS).convert("RGBA")




def person(cx, cy, s, head, body):
    return ('<path d="M%g %g a%g %g 0 0 1 %g 0 v%g h%g Z" fill="%s"/><circle cx="%g" cy="%g" r="%g" fill="%s"/>'
            % (cx - 34 * s, cy + 46 * s, 34 * s, 30 * s, 68 * s, 6 * s, -68 * s, body, cx, cy - 4 * s, 21 * s, head))


ICONS.update({
    "all": ("All tracks", "#1E88E5", "",
        '<circle cx="-40" cy="-30" r="7" fill="#BBDEFB"/><circle cx="-40" cy="0" r="7" fill="#BBDEFB"/><circle cx="-40" cy="30" r="7" fill="#BBDEFB"/>'
        '<rect x="-24" y="-37" width="72" height="14" rx="7" fill="#FFFFFF"/><rect x="-24" y="-7" width="60" height="14" rx="7" fill="#FFFFFF"/>'
        '<rect x="-24" y="23" width="66" height="14" rx="7" fill="#FFFFFF"/>', True),
    "album": ("Albums", "#43A047", "",
        '<rect x="-30" y="-52" width="80" height="80" rx="5" fill="#A5D6A7"/>'
        '<rect x="-48" y="-32" width="80" height="80" rx="5" fill="#FFFFFF"/>'
        '<circle cx="-8" cy="8" r="27" fill="#2E7D32"/><circle cx="-8" cy="8" r="19" fill="none" stroke="#388E3C" stroke-width="2"/>'
        '<circle cx="-8" cy="8" r="10" fill="#C5E1A5"/><circle cx="-8" cy="8" r="3" fill="#FFFFFF"/>', True),
    "artist": ("Artists", "#00897B", "",
        person(-6, -8, 1.25, "#FFFFFF", "#B2DFDB")
        + '<circle cx="36" cy="34" r="20" fill="#FFCA28"/>'
          '<path d="M33 44 V22 L46 19" fill="none" stroke="#5D4037" stroke-width="4" stroke-linecap="round" stroke-linejoin="round"/>'
          '<circle cx="29" cy="44" r="5.5" fill="#5D4037"/>', True),
    "album_artist": ("Album artists", "#8E24AA", "",
        person(18, -14, 1.0, "#CE93D8", "#BA68C8") + person(-14, 0, 1.15, "#FFFFFF", "#F3E5F5"), True),
    "genre": ("Genres", "#00ACC1", "",
        '<path d="M8 -8 L44 -44" stroke="#5D4037" stroke-width="10" stroke-linecap="round"/>'
        '<rect x="36" y="-58" width="18" height="24" rx="4" fill="#4E342E" transform="rotate(45 45 -46)"/>'
        '<circle cx="-12" cy="-2" r="24" fill="#FFB74D"/><circle cx="-26" cy="20" r="30" fill="#FFB74D"/>'
        '<circle cx="-18" cy="10" r="10" fill="#4E342E"/>'
        '<path d="M-36 30 L-28 22" stroke="#4E342E" stroke-width="6" stroke-linecap="round"/>'
        '<path d="M-14 6 L40 -48" stroke="#FFF3E0" stroke-width="1.5"/>', True),
    "year": ("Years", "#FAFAFA", "",
        '<rect x="-46" y="-40" width="92" height="88" rx="9" fill="#42A5F5"/>'
        '<path d="M-46 -31 Q-46 -40 -37 -40 H37 Q46 -40 46 -31 V-14 H-46 Z" fill="#1E88E5"/>'
        '<rect x="-30" y="-52" width="9" height="22" rx="4.5" fill="#1565C0"/><rect x="21" y="-52" width="9" height="22" rx="4.5" fill="#1565C0"/>'
        + "".join('<rect x="%d" y="%d" width="14" height="12" rx="2" fill="%s"/>' % (-36 + c * 19, -4 + r * 17,
                  "#FFFFFF" if (r, c) != (1, 2) else "#FFCA28") for r in range(3) for c in range(4)), False),
    "favourites": ("Favourites", "#FAFAFA", "",
        '<path d="M0 46 C-30 22 -54 4 -54 -18 C-54 -36 -40 -48 -24 -48 C-12 -48 -4 -42 0 -34 C4 -42 12 -48 24 -48 '
        'C40 -48 54 -36 54 -18 C54 4 30 22 0 46 Z" fill="#E91E63"/>'
        '<path d="M0 -34 C4 -42 12 -48 24 -48 C40 -48 54 -36 54 -18 C54 4 30 22 0 46 Z" fill="#FF4F7B"/>', False),
    "most_played": ("Most played", "#26A69A", "",
        '<rect x="-48" y="6" width="24" height="40" rx="4" fill="#B2DFDB"/>'
        '<rect x="-12" y="-16" width="24" height="62" rx="4" fill="#E0F2F1"/>'
        '<rect x="24" y="-40" width="24" height="86" rx="4" fill="#FFFFFF"/>'
        '<path d="M-50 -20 L-14 -46 L4 -34 L30 -58" fill="none" stroke="#FFEB3B" stroke-width="7" stroke-linecap="round" stroke-linejoin="round"/>', True),
    "playlist": ("Playlists", "#3F51B5", "",
        '<rect x="-48" y="-40" width="70" height="13" rx="6.5" fill="#FFFFFF"/><rect x="-48" y="-14" width="70" height="13" rx="6.5" fill="#FFFFFF"/>'
        '<rect x="-48" y="12" width="40" height="13" rx="6.5" fill="#C5CAE9"/>'
        '<path d="M8 6 L48 30 L8 54 Z" fill="#FF4081" stroke="#FF4081" stroke-width="8" stroke-linejoin="round"/>', True),
    "explorer": ("Browse", "#FAFAFA", "",
        '<path d="M-52 -40 H-14 L-4 -30 H48 Q52 -30 52 -26 V40 H-52 Z" fill="#F57C00" stroke="#F57C00" stroke-width="6" stroke-linejoin="round"/>'
        '<rect x="-40" y="-26" width="78" height="50" rx="2" fill="#FFFFFF"/>'
        '<rect x="-55" y="-14" width="110" height="58" rx="6" fill="#FFB300"/>'
        '<path d="M-55 -8 Q-55 -14 -49 -14 H49 Q55 -14 55 -8 V0 H-55 Z" fill="#FFCA28"/>'
        '<circle cx="8" cy="18" r="13" fill="none" stroke="#FFFFFF" stroke-width="6"/>'
        '<path d="M18 28 L28 38" stroke="#FFFFFF" stroke-width="7" stroke-linecap="round"/>', False),
    "smart": ("Smart playlists", "#8E24AA", "",
        '<path d="M-8 -54 Q-2 -14 34 -8 Q-2 -2 -8 38 Q-14 -2 -50 -8 Q-14 -14 -8 -54 Z" fill="#FFFFFF"/>'
        '<path d="M34 12 Q37 30 52 33 Q37 36 34 54 Q31 36 16 33 Q31 30 34 12 Z" fill="#E1BEE7"/>'
        '<path d="M34 -56 Q36 -46 44 -44 Q36 -42 34 -32 Q32 -42 24 -44 Q32 -46 34 -56 Z" fill="#CE93D8"/>', True),
    "sonixlink": ("SonixLink", "#00897B", "",
        '<rect x="-56" y="-22" width="64" height="44" rx="22" fill="none" stroke="#80CBC4" stroke-width="13" transform="rotate(-45 -12 0)"/>'
        '<rect x="-8" y="-22" width="64" height="44" rx="22" fill="none" stroke="#FFFFFF" stroke-width="13" transform="rotate(-45 12 0)"/>', True),
    "dlna": ("DLNA", "#0097A7", "",
        '<path d="M-48 -18 H-28 L0 -44 V44 L-28 18 H-48 Q-54 18 -54 12 V-12 Q-54 -18 -48 -18 Z" fill="#FFFFFF" stroke="#FFFFFF" stroke-width="5" stroke-linejoin="round"/>'
        '<path d="M-28 -18 L0 -44 V44 L-28 18 Z" fill="#E0F7FA"/>'
        '<path d="M16 -18 A26 26 0 0 1 16 18" fill="none" stroke="#B2EBF2" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M30 -36 A48 48 0 0 1 30 36" fill="none" stroke="#80DEEA" stroke-width="8" stroke-linecap="round"/>', True),
    "dac": ("DAC", "#455A64", "",
        '<rect x="-56" y="-30" width="112" height="62" rx="10" fill="#ECEFF1"/>'
        '<rect x="-56" y="16" width="112" height="16" rx="0" fill="#CFD8DC"/><rect x="-56" y="22" width="112" height="10" rx="8" fill="#CFD8DC"/>'
        '<circle cx="24" cy="-2" r="17" fill="#FF7043"/><circle cx="24" cy="-2" r="11" fill="#FF8A65"/>'
        '<path d="M24 -2 L24 -12" stroke="#FFFFFF" stroke-width="3" stroke-linecap="round"/>'
        '<circle cx="-38" cy="-12" r="4" fill="#66BB6A"/>'
        '<circle cx="-36" cy="10" r="6" fill="#37474F"/><circle cx="-16" cy="10" r="6" fill="#37474F"/>', True),
})



def _book(x, y, w, h, col, band):
    return ('<rect x="%g" y="%g" width="%g" height="%g" rx="3" fill="%s"/>'
            '<rect x="%g" y="%g" width="%g" height="6" fill="%s"/><rect x="%g" y="%g" width="%g" height="6" fill="%s"/>'
            % (x, y, w, h, col, x, y + 10, w, band, x, y + h - 16, w, band))


ICONS.update({
    "streaming": ("Streaming", "#7C4DFF", "",
        '<g fill="#FFFFFF"><circle cx="-28" cy="12" r="22"/><circle cx="2" cy="-8" r="32"/><circle cx="32" cy="12" r="22"/>'
        '<rect x="-28" y="10" width="60" height="24"/></g>'
        '<path d="M-28 34 H32 A22 22 0 0 0 52 22 H-48 A22 22 0 0 0 -28 34 Z" fill="#EDE7F6"/>'
        '<path d="M-8 -10 L18 5 L-8 20 Z" fill="#7C4DFF" stroke="#7C4DFF" stroke-width="6" stroke-linejoin="round"/>', True),
    "wireless": ("Wireless", "#0288D1", "",
        '<path d="M-26 -30 A40 40 0 0 0 -26 26 M26 -30 A40 40 0 0 1 26 26" fill="none" stroke="#B3E5FC" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M-46 -48 A66 66 0 0 0 -46 44 M46 -48 A66 66 0 0 1 46 44" fill="none" stroke="#4FC3F7" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M0 -2 L-16 50 H16 Z" fill="#E1F5FE" stroke="#E1F5FE" stroke-width="5" stroke-linejoin="round"/>'
        '<circle cx="0" cy="-2" r="14" fill="#FFFFFF"/>', True),
    "more": ("More", "#607D8B", "",
        '<rect x="-46" y="-46" width="40" height="40" rx="11" fill="#FFFFFF"/><rect x="6" y="-46" width="40" height="40" rx="11" fill="#FFCC80"/>'
        '<rect x="-46" y="6" width="40" height="40" rx="11" fill="#80DEEA"/><rect x="6" y="6" width="40" height="40" rx="11" fill="#F48FB1"/>', True),
    "audiobook_library": ("Library", "#FFA000", "",
        _book(-46, -40, 22, 84, "#6D4C41", "#A1887F") + _book(-20, -50, 26, 94, "#FFFFFF", "#FFCC80")
        + '<g transform="rotate(16 30 44)">' + _book(14, -40, 22, 84, "#4E342E", "#8D6E63") + '</g>'
        + '<rect x="-56" y="44" width="112" height="8" rx="4" fill="#FFF3E0"/>', True),
    "audiobook_series": ("Series", "#F57C00", "",
        '<rect x="-46" y="22" width="92" height="22" rx="4" fill="#FFFFFF"/><rect x="-36" y="22" width="6" height="22" fill="#FFCC80"/>'
        '<rect x="-40" y="-2" width="84" height="22" rx="4" fill="#5D4037"/><rect x="30" y="-2" width="6" height="22" fill="#A1887F"/>'
        '<rect x="-48" y="-26" width="88" height="22" rx="4" fill="#FFE0B2"/><rect x="-38" y="-26" width="6" height="22" fill="#FB8C00"/>'
        '<path d="M-30 -50 H22 V-28 H-30 Z" fill="#FFFFFF" transform="rotate(-8 0 -38)"/>', True),
    "audiobook_author": ("Authors", "#FF8F00", "",
        person(-16, -14, 1.15, "#FFFFFF", "#FFE0B2")
        + '<rect x="6" y="10" width="50" height="40" rx="4" fill="#5D4037"/>'
          '<path d="M31 16 Q20 11 10 14 V44 Q20 41 31 46 Z" fill="#FFF8E1"/>'
          '<path d="M31 16 Q42 11 52 14 V44 Q42 41 31 46 Z" fill="#FFECB3"/>', True),
    "audiobook_continue": ("Continue", "#FFB300", "",
        '<path d="M0 -24 Q-24 -36 -50 -30 V30 Q-24 24 0 36 Z" fill="#FFFFFF"/>'
        '<path d="M0 -24 Q24 -36 50 -30 V30 Q24 24 0 36 Z" fill="#FFF3E0"/>'
        '<path d="M28 -32 V-6 L36 -12 L44 -6 V-32" fill="#E53935"/>'
        '<circle cx="0" cy="4" r="20" fill="#E53935"/><path d="M-6 -6 L10 4 L-6 14 Z" fill="#FFFFFF" stroke="#FFFFFF" stroke-width="3" stroke-linejoin="round"/>', True),
    "smart_added": ("Recently added", "#26A69A", "",
        '<rect x="-48" y="-36" width="62" height="13" rx="6.5" fill="#FFFFFF"/><rect x="-48" y="-10" width="50" height="13" rx="6.5" fill="#FFFFFF"/>'
        '<rect x="-48" y="16" width="36" height="13" rx="6.5" fill="#B2DFDB"/>'
        '<circle cx="28" cy="22" r="24" fill="#FFCA28"/><path d="M28 10 V34 M16 22 H40" stroke="#FFFFFF" stroke-width="7" stroke-linecap="round"/>', True),
    # Recently played: the round arrow concentric with the circle, and the clock
    # concentric with the arrow, the same gap all round between the two.
    "smart_played": ("Recently played", "#5C6BC0", "",
        '<path d="M-43.6 -6.1 A44 44 0 1 1 -34.2 27.7" fill="none" stroke="#C5CAE9" stroke-width="9" stroke-linecap="round"/>'
        '<path d="M-59.6 -16.1 L-43.6 1.9 L-27.6 -16.1 Z" fill="#C5CAE9" stroke="#C5CAE9" stroke-width="5" stroke-linejoin="round"/>'
        '<circle r="31" fill="#FFFFFF"/>'
        '<path d="M0 -18 V0 L13 9" fill="none" stroke="#3949AB" stroke-width="7" stroke-linecap="round" stroke-linejoin="round"/>', True),
    "smart_rated": ("Top rated", "#FB8C00", "",
        '<path d="M0 -50 L14 -18 L48 -15 L22 8 L30 42 L0 24 L-30 42 L-22 8 L-48 -15 L-14 -18 Z" fill="#FFFFFF" stroke="#FFFFFF" stroke-width="6" stroke-linejoin="round"/>'
        '<path d="M0 -50 L14 -18 L48 -15 L22 8 L30 42 L0 24 Z" fill="#FFE0B2" stroke="#FFE0B2" stroke-width="6" stroke-linejoin="round"/>', True),
    "smart_never": ("Never played", "#78909C", "",
        '<circle r="46" fill="none" stroke="#CFD8DC" stroke-width="8" stroke-dasharray="14 10"/>'
        '<path d="M-12 -24 L24 0 L-12 24 Z" fill="#FFFFFF" stroke="#FFFFFF" stroke-width="8" stroke-linejoin="round"/>', True),
    "bluetooth_receiver": ("Bluetooth receiver", "#3949AB", "",
        '<path d="M-36 -24 A40 40 0 0 0 -36 24 M36 -24 A40 40 0 0 1 36 24" fill="none" stroke="#9FA8DA" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M-56 -40 A66 66 0 0 0 -56 40 M56 -40 A66 66 0 0 1 56 40" fill="none" stroke="#7986CB" stroke-width="8" stroke-linecap="round"/>'
        '<path d="M-18 -16 L16 16 L0 34 V-34 L16 -16 L-18 16" fill="none" stroke="#FFFFFF" stroke-width="9" stroke-linejoin="round" stroke-linecap="round"/>', True),
})

# Objects moved so they sit in the middle of their circle (measured; a few set by eye)
SHIFT = {'artist': (-3.6, -8.8), 'album_artist': (0.6, -10.2), 'playlist': (-1.9, -8.9), 'most_played': (2.9, 7.9), 'books': (0.1, -5.8), 'genre': (-0.9, 4.8), 'metronome': (0.1, 4.6), 'dlna': (3.2, 0.1), 'qobuz': (-2.1, -2.1), 'album': (-0.9, 2.1), 'year': (0.1, 2.1), 'now_playing': (-6.5, 0), 'flappy_bird': (-2.5, -2.2), 'radio': (0, 4.5), 'streaming': (-1.9, 3.1), 'audiobook_series': (1.1, 4.6), 'audiobook_author': (-0.4, -3.5), 'smart_added': (-1.9, -4.9), 'smart_rated': (0.1, 2.1)}
for _n, (_dx, _dy) in SHIFT.items():
    _c, _col, _bg, _obj, _ls = ICONS[_n]
    ICONS[_n] = (_c, _col, _bg, '<g transform="translate(%g %g)">%s</g>' % (_dx, _dy, _obj), _ls)


if __name__ == "__main__":
    font, out = sys.argv[1], sys.argv[2]
    names = list(ICONS)
    cols = 6
    W = cols * 120 + 20
    H = ((len(names) + cols - 1) // cols) * 130 + 20
    sheet = Image.new("RGBA", (W, H), (60, 40, 110, 255))
    d = ImageDraw.Draw(sheet)
    f = ImageFont.truetype(font, 15)
    for i, n in enumerate(names):
        x, y = 10 + (i % cols) * 120, 10 + (i // cols) * 130
        sheet.alpha_composite(icon(n, 96), (x + 12, y))
        d.text((x + 60, y + 100), ICONS[n][0], font=f, fill="white", anchor="mt")
    sheet.convert("RGB").save(out)
    print("ok", len(names), "icons")
