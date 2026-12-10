import colorsys, os, re, sys, types
from PIL import Image
src = sys.argv[1]
icons = os.path.join(src, "assets/icons")
def shift(inp, out, deg, smul=1.0, vadd=0.0):
    im = Image.open(os.path.join(icons, inp)).convert("RGBA"); px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            h, s, v = colorsys.rgb_to_hsv(r/255, g/255, b/255)
            if s > 0.08:
                h = (h + deg / 360) % 1.0
                s = s * smul
                v = min(1.0, v + (1 - v) * vadd)
            px[x, y] = tuple(round(c*255) for c in colorsys.hsv_to_rgb(h, s, v)) + (a,)
    im.save(os.path.join(icons, out))
# (source, output, hue shift in degrees, C name)
SET = [("view-grid.png", "view-grid.png", 0, "view_grid", 34), ("view-list.png", "view-list.png", 0, "view_list", 34)]
sys.modules["cairosvg"] = types.ModuleType("cairosvg")
sys.path.insert(0, os.path.join(src, "tools"))
import svg_to_lvgl as t
cpath = os.path.join(src, "src/gui/shell/icons.c"); hpath = os.path.join(src, "src/gui/shell/icons.h")
c = open(cpath).read(); h = open(hpath).read()
for e in SET:
    out, name = e[1], e[3]
    data, w, hh = t.render_color(os.path.join(icons, out), e[4] if len(e) > 4 else t.SECTION_ICON_SIZE)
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
open(cpath, "w").write(c); open(hpath, "w").write(h)
print("ok")
