# Navidrome's disc logo in Sonix's tile style: a solid circle behind, a
# translucent one in front that is the disc, its grooves and label in white.
import sys, math
from PIL import Image, ImageDraw
out = sys.argv[1]
W = 140; SS = 4
def grad_circle(cx, cy, r, top, bottom, alpha):
    im = Image.new('RGBA', (W*SS, W*SS), (0,0,0,0)); g = Image.new('RGBA', (W*SS, W*SS)); gd = ImageDraw.Draw(g)
    for y in range(W*SS):
        t = max(0, min(1, (y - (cy-r)*SS) / (2*r*SS)))
        gd.line([(0,y),(W*SS,y)], fill=tuple(int(top[i] + (bottom[i]-top[i])*t) for i in range(3)) + (alpha,))
    mask = Image.new('L', (W*SS, W*SS), 0); ImageDraw.Draw(mask).ellipse([(cx-r)*SS,(cy-r)*SS,(cx+r)*SS,(cy+r)*SS], fill=255)
    im.paste(g, (0,0), mask); return im
# Navidrome blue (#0A84FF-ish), lighter at the top like the other tiles
im = Image.alpha_composite(grad_circle(52, 55, 44, (90, 175, 255), (10, 110, 235), 255),
                           grad_circle(82, 80, 48, (150, 205, 255), (40, 130, 240), 150))
d = ImageDraw.Draw(im)
INK = (255, 255, 255, 240); cx, cy = 82, 80; sw = 3.2
def arc(r, a0, a1):
    box = [(cx-r)*SS, (cy-r)*SS, (cx+r)*SS, (cy+r)*SS]
    d.arc(box, a0, a1, fill=INK, width=int(sw*SS))
    for a in (a0, a1):  # round caps
        x = cx + r*math.cos(math.radians(a)); y = cy + r*math.sin(math.radians(a))
        d.ellipse([(x-sw/2)*SS, (y-sw/2)*SS, (x+sw/2)*SS, (y+sw/2)*SS], fill=INK)
def dot(r, a, size):
    x = cx + r*math.cos(math.radians(a)); y = cy + r*math.sin(math.radians(a))
    d.ellipse([(x-size)*SS, (y-size)*SS, (x+size)*SS, (y+size)*SS], fill=INK)
# the label and its hole
d.ellipse([(cx-9)*SS, (cy-9)*SS, (cx+9)*SS, (cy+9)*SS], outline=INK, width=int(sw*SS))
d.ellipse([(cx-2.2)*SS, (cy-2.2)*SS, (cx+2.2)*SS, (cy+2.2)*SS], fill=INK)
# grooves: two arcs top-left, two bottom-right, a dot past each pair, as in the logo
for r in (17, 24):
    arc(r, 185, 262)
    arc(r, 5, 82)
dot(24, 172, 1.8); dot(24, -8, 1.8)
im.resize((W, W), Image.LANCZOS).save(out)
