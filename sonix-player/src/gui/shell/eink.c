// The e-ink look -- see eink.h.
//
// A filter on the finished frame. Each pixel the display is about to receive
// is turned into what an e-ink panel would show for it:
//
//   greyscale  its brightness, put on one of sixteen greys between ink and
//              paper;
//   colour     its colour with the saturation the colour filter of a Kaleido
//              panel leaves (about half), each channel put on one of sixteen
//              levels between ink and paper.
//
// A value that falls between two levels is drawn with an 8x8 ordered
// (Bayer) dither, the regular fine dots of a reader's pictures. A value close
// to a level is put on it outright, so the flat colours of the interface --
// pages, cards, text -- stay clean and only pictures and gradients are dotted.
//
// The work is three table lookups a pixel; the tables are built when a mode is
// first chosen. Only the areas LVGL flushes are touched, each once, before the
// display's own flush runs.

#include "src/gui/shell/eink.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/src/display/lv_display_private.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

// Ink and paper: a dark grey, not black, and a light grey, not white -- the
// contrast a reader's panel actually has. The ink was 36 first; the user found
// that black "too dark" and asked for it toned down (2026-12-09).
#define INK 66
#define PAPER 218
// The paper's grain: this many pixels in a thousand sit one step lighter, and
// as many one step darker, fixed to the screen (the paper does not move when
// the page scrolls).
#define GRAIN_PER_MILLE 110
#define LEVELS 16
// How far from a level, in sixteenths of a step, a value is still put on it
// without dots. A theme colour a few units off a level (RGB565 cannot hold
// every grey) must not come out speckled.
#define SNAP 2
// Colour e-ink: how much of a colour's saturation is left, out of 256. 140
// first (a Kaleido panel's own muting); the user wanted the colour to read
// everywhere -- icons, the play button, the battery -- so it keeps more.
#define COLOUR_SAT 200

static lv_display_t *display;
static lv_display_flush_cb_t inner_flush;
static eink_mode_t mode = EINK_OFF;

// The 8x8 Bayer matrix: the order in which the dots of a mixture turn on.
static const uint8_t BAYER[64] = {
	0,	48, 12, 60, 3,	51, 15, 63, 32, 16, 44, 28, 35, 19, 47, 31, 8,	56, 4,	52, 11, 59, 7,	55, 40, 24, 36, 20, 43, 27, 39, 23,
	2,	50, 14, 62, 1,	49, 13, 61, 34, 18, 46, 30, 33, 17, 45, 29, 10, 58, 6,	54, 9,	57, 5,	53, 42, 26, 38, 22, 41, 25, 37, 21,
};

// The level (0..15) a value 0..255 lands on, for each of the 64 dither
// thresholds in turn (a place's threshold is its BAYER value).
static uint8_t *level_at; // [64][256]
// The panel's tone of each level, per channel.
static uint8_t tone_rg[LEVELS];
static uint8_t tone_b[LEVELS];
// Greyscale: brightness of every RGB565 value, and the finished pixel of each
// level.
static uint8_t *luma565; // [65536]
static uint16_t grey565[LEVELS][3]; // [level][grain: darker, as is, lighter]
// The grain, a 64 x 64 tile of 0 (a step darker), 1 (as is) and 2 (lighter).
static uint8_t grain[64 * 64];

static bool build_tables(void) {
	if (level_at) {
		return true;
	}
	level_at = malloc(64 * 256);
	luma565 = malloc(65536);
	if (!level_at || !luma565) {
		free(level_at);
		free(luma565);
		level_at = NULL;
		luma565 = NULL;
		return false;
	}
	for (int t = 0; t < 64; t++) {
		// Threshold t, centred: -0.5 .. +0.5 of a step, in 1/128ths.
		int offset = t * 2 + 1 - 64;
		for (int v = 0; v < 256; v++) {
			// v on the scale of levels, in 1/128ths of a step.
			int scaled = v * (LEVELS - 1) * 128 / 255;
			int nearest = (scaled + 64) / 128;
			int off = scaled - nearest * 128;
			int level;
			if (off > -SNAP * 8 && off < SNAP * 8) {
				level = nearest; // close enough: no dots
			} else {
				level = (scaled + offset + 64) / 128;
			}
			if (level < 0) {
				level = 0;
			}
			if (level > LEVELS - 1) {
				level = LEVELS - 1;
			}
			level_at[t * 256 + v] = (uint8_t)level;
		}
	}
	for (int q = 0; q < LEVELS; q++) {
		// A grey RGB565 holds exactly: green's six bits made from red's five,
		// so no level comes out a shade warmer or cooler than the next.
		int g = INK + (PAPER - INK) * q / (LEVELS - 1);
		int r5 = g >> 3;
		int r8 = (r5 << 3) | (r5 >> 2);
		tone_rg[q] = (uint8_t)r8;
		tone_b[q] = (uint8_t)r8;
		for (int k = 0; k < 3; k++) {
			int v5 = r5 + k - 1;
			v5 = v5 < 0 ? 0 : v5 > 31 ? 31 : v5;
			int v8 = (v5 << 3) | (v5 >> 2);
			grey565[q][k] = (uint16_t)((v5 << 11) | ((v8 >> 2) << 5) | v5);
		}
	}
	uint32_t seed = 0x2545F491u;
	for (int i = 0; i < 64 * 64; i++) {
		seed = seed * 1664525u + 1013904223u;
		int r = (int)((seed >> 8) % 1000);
		grain[i] = r < GRAIN_PER_MILLE ? 0 : r < 2 * GRAIN_PER_MILLE ? 2 : 1;
	}
	for (int c = 0; c < 65536; c++) {
		int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
		r = (r << 3) | (r >> 2);
		g = (g << 2) | (g >> 4);
		b = (b << 3) | (b >> 2);
		luma565[c] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
	}
	return true;
}

static void filter_grey(uint16_t *row, int32_t x1, int32_t w, int32_t y) {
	const uint8_t *dither_row = BAYER + (y & 7) * 8;
	const uint8_t *grain_row = grain + (y & 63) * 64;
	for (int32_t i = 0; i < w; i++) {
		int x = x1 + i;
		int t = dither_row[x & 7];
		row[i] = grey565[level_at[t * 256 + luma565[row[i]]]][grain_row[x & 63]];
	}
}

static void filter_colour(uint16_t *row, int32_t x1, int32_t w, int32_t y) {
	const uint8_t *dither_row = BAYER + (y & 7) * 8;
	const uint8_t *grain_row = grain + (y & 63) * 64;
	for (int32_t i = 0; i < w; i++) {
		uint16_t c = row[i];
		int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
		r = (r << 3) | (r >> 2);
		g = (g << 2) | (g >> 4);
		b = (b << 3) | (b >> 2);
		int l = luma565[c];
		// The colour filter's muting: each channel pulled towards the grey.
		r = l + ((r - l) * COLOUR_SAT >> 8);
		g = l + ((g - l) * COLOUR_SAT >> 8);
		b = l + ((b - l) * COLOUR_SAT >> 8);
		const uint8_t *levels = level_at + dither_row[(x1 + i) & 7] * 256;
		int qr = levels[r < 0 ? 0 : r > 255 ? 255 : r];
		int qg = levels[g < 0 ? 0 : g > 255 ? 255 : g];
		int qb = levels[b < 0 ? 0 : b > 255 ? 255 : b];
		int d = grain_row[(x1 + i) & 63] - 1; // the paper's grain, as on the grey panel
		int r5 = (tone_rg[qr] >> 3) + d, g6 = (tone_rg[qg] >> 2) + 2 * d, b5 = (tone_b[qb] >> 3) + d;
		r5 = r5 < 0 ? 0 : r5 > 31 ? 31 : r5;
		g6 = g6 < 0 ? 0 : g6 > 63 ? 63 : g6;
		b5 = b5 < 0 ? 0 : b5 > 31 ? 31 : b5;
		row[i] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
	}
}

// A window of RGB565 rows, `first` its top-left pixel, in the given kind.
static void filter_rows(uint16_t *first, uint32_t stride, int32_t x1, int32_t y1, int32_t w, int32_t h,
						eink_mode_t kind) {
	for (int32_t y = 0; y < h; y++) {
		uint16_t *row = (uint16_t *)((uint8_t *)first + (size_t)y * stride);
		if (kind == EINK_GREY) {
			filter_grey(row, x1, w, y1 + y);
		} else {
			filter_colour(row, x1, w, y1 + y);
		}
	}
}

bool eink_filter_pixels(uint16_t *px, int w, int h, int stride, eink_mode_t kind) {
	if (!px || kind == EINK_OFF || kind >= EINK_MODE_COUNT || !build_tables()) {
		return false;
	}
	filter_rows(px, (uint32_t)stride, 0, 0, w, h, kind);
	return true;
}

static void eink_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
	if (mode != EINK_OFF && level_at && lv_display_get_color_format(disp) == LV_COLOR_FORMAT_RGB565) {
		int32_t w = lv_area_get_width(area);
		int32_t h = lv_area_get_height(area);
		uint16_t *first;
		uint32_t stride;
		if (disp->render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
			// The buffer holds the area alone.
			stride = lv_draw_buf_width_to_stride((uint32_t)w, LV_COLOR_FORMAT_RGB565);
			first = (uint16_t *)px;
		} else {
			// The buffer is the whole screen; the area is a window on it.
			stride = disp->buf_act && disp->buf_act->header.stride
						 ? disp->buf_act->header.stride
						 : lv_draw_buf_width_to_stride((uint32_t)lv_display_get_horizontal_resolution(disp),
													   LV_COLOR_FORMAT_RGB565);
			first = (uint16_t *)(px + (size_t)area->y1 * stride) + area->x1;
		}
		filter_rows(first, stride, area->x1, area->y1, w, h, mode);
	}
	inner_flush(disp, area, px);
}

void eink_attach_display(lv_display_t *disp) {
	if (!disp || display || !disp->flush_cb) {
		return;
	}
	display = disp;
	inner_flush = disp->flush_cb;
	lv_display_set_flush_cb(disp, eink_flush_cb);
}

// On the greyscale panel the round icons become a reader's: paper, an ink
// ring, the object in ink. The colour panel keeps the coloured ones, muted by
// the filter like everything else (the user, 2026-12-09: colour e-ink is
// colour everywhere).
// The descriptors keep their size and format, only the pixels they point at
// change, so every page that shows one follows without knowing.
static const uint8_t **icon_normal;

// eink_icon_show_as(): icons drawn with another icon's pixels.
#define ICON_ALIAS_MAX 4
static struct {
	lv_image_dsc_t *dsc;
	const lv_image_dsc_t *as;
} icon_alias[ICON_ALIAS_MAX];

static void redraw_all(void);

static void icons_apply(bool eink) {
	if (EINK_ICON_COUNT <= 0) {
		return;
	}
	if (!icon_normal) {
		icon_normal = malloc((size_t)EINK_ICON_COUNT * sizeof(*icon_normal));
		if (!icon_normal) {
			return;
		}
		for (int i = 0; i < EINK_ICON_COUNT; i++) {
			icon_normal[i] = EINK_ICONS[i].dsc->data;
		}
	}
	for (int i = 0; i < EINK_ICON_COUNT; i++) {
		EINK_ICONS[i].dsc->data = eink ? EINK_ICONS[i].eink : icon_normal[i];
		lv_image_cache_drop(EINK_ICONS[i].dsc);
	}
	// Then the icons shown as another (eink_icon_show_as), from that one's
	// pixels in the look just chosen.
	for (int i = 0; i < ICON_ALIAS_MAX; i++) {
		if (icon_alias[i].dsc && icon_alias[i].as) {
			icon_alias[i].dsc->data = icon_alias[i].as->data;
			lv_image_cache_drop(icon_alias[i].dsc);
		}
	}
}

void eink_icon_show_as(lv_image_dsc_t *dsc, const lv_image_dsc_t *as) {
	if (!dsc || (as && (as->header.w != dsc->header.w || as->header.h != dsc->header.h || as->header.cf != dsc->header.cf))) {
		return;
	}
	int slot = -1;
	for (int i = 0; i < ICON_ALIAS_MAX && slot < 0; i++) {
		if (icon_alias[i].dsc == dsc) {
			slot = i;
		}
	}
	for (int i = 0; i < ICON_ALIAS_MAX && slot < 0; i++) {
		if (!icon_alias[i].dsc) {
			slot = i;
		}
	}
	if (slot < 0 || icon_alias[slot].as == as) {
		return;
	}
	icon_alias[slot].dsc = dsc;
	icon_alias[slot].as = as;
	// Every swapped icon put back as the look has it, then the aliases on top:
	// that is also how one taken away (as == NULL) gets its own pixels back.
	icons_apply(mode == EINK_GREY);
	if (!as) {
		icon_alias[slot].dsc = NULL;
	}
	redraw_all();
}

// Everything on the panel was drawn in the old mode: all of it again.
static void redraw_all(void) {
	if (display) {
		lv_obj_invalidate(lv_display_get_screen_active(display));
	}
}

void eink_filter_set(eink_mode_t m) {
	if (m < EINK_OFF || m >= EINK_MODE_COUNT) {
		m = EINK_OFF;
	}
	if (m != EINK_OFF && !build_tables()) {
		m = EINK_OFF; // no memory for the tables: plain is better than nothing
	}
	if (m == mode) {
		return;
	}
	bool icons_were = mode == EINK_GREY;
	mode = m;
	if (icons_were != (m == EINK_GREY)) {
		icons_apply(m == EINK_GREY);
	}
	redraw_all();
}

eink_mode_t eink_filter_mode(void) { return mode; }
