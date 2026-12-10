#!/usr/bin/env python3
"""Makes the red accent's boot logos (light and dark) from the blue ones: every
pixel that is a blend of the background and Adwaita blue (#3584e4) becomes
the same blend of the background and the red accent (#e62d42). The white and
grey lettering is left as it is. Added with the red accent (2026-12-09).

    <python with numpy and Pillow> -I make_red_bootlogos.py <folder with the blue logos> <out folder>

The blue ones are the base image's /etc/boot-logo/*-theme-blue.jpeg. Baseline
JPEGs (cmd_jpeg_display reads those), like the originals.
"""
import os
import sys

import numpy as np
from PIL import Image

BLUE = np.array([53, 132, 228], float)
RED = np.array([230, 45, 66], float)

src, out_dir = sys.argv[1], sys.argv[2]
for theme in ("dark", "light"):
    im = np.asarray(Image.open(os.path.join(src, "%s-theme-blue.jpeg" % theme)).convert("RGB")).astype(float)
    bg = np.median(im[:20, :20].reshape(-1, 3), axis=0)
    axis = BLUE - bg
    rel = im - bg
    t = (rel @ axis) / (axis @ axis)
    resid = np.linalg.norm(rel - t[..., None] * axis, axis=2)
    # Blue's mark is blue standing well above red; grey lettering and its
    # soft edges have the background's own balance of the two.
    bg_lean = bg[2] - bg[0]
    lean = (im[..., 2] - im[..., 0]) - bg_lean
    on = (t > 0.04) & (resid < 30 + 50 * np.clip(t, 0, 1)) & (lean > 0.45 * t * (BLUE[2] - BLUE[0] - bg_lean))
    t = np.clip(t, 0, 1.05)
    out = im.copy()
    out[on] = bg + t[on][:, None] * (RED - bg) + (rel[on] - t[on][:, None] * axis)
    out = np.clip(out, 0, 255).astype(np.uint8)
    Image.fromarray(out).save(os.path.join(out_dir, "%s-theme-red.jpeg" % theme), quality=95,
                              progressive=False, subsampling=0)
    print(theme, int(on.sum()), "pixels recoloured")
