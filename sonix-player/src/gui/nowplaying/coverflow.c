#include "coverflow.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/library/playlistpage.h"
#include "src/gui/nowplaying/ratingcard.h"
#include "src/gui/nowplaying/trackmenu.h"
#include "src/gui/shell/popover.h"
#include "src/gui/shell/toast.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/coverflow_cap.h"
#include "src/gui/nowplaying/coverflow_span.h"
#include "src/gui/nowplaying/coverflow_tilt.h"
#include "src/gui/nowplaying/coverloader.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/scrolltext.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/library/library.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playlist.h"

// ---------------------------------------------------------------------------
// The row
//
// A horizontal carousel: the album in the middle faces the viewer, flat and
// large, with its reflection under it; the ones either side are turned away,
// their near edge facing out and their far edge tucked behind the middle one.
// Swiped left and right with a finger, or scrubbed with the track along the
// bottom.
//
// The look, the size and the track are Compas Player's cover flow
// (https://github.com/Starnished66/compas-player, GPL-3.0): the projection
// tables in coverflow_tilt.c, the overlap arithmetic in coverflow_span.c and the
// track's cap in coverflow_cap.c are taken from it, as are the layout and
// gesture code below. What stays Sonix's is everything around it: the sheet
// that comes up over the Music page, the artwork pipeline (coverloader and the
// thumbnail database, which read large embedded pictures that a plain decoder
// gives up on), and the turn: a tap on the middle cover flips it round to show
// the album's tracks on its back, on the same page.
//
// How it draws, in short. Every cover is decoded once, at CF_FACE_PX, and kept
// as a "face": RGB565 with room under it for the reflection. A turned cover is a
// warped copy of the face at one of COVER_FLOW_TILT_STEPS angles, with the
// page's solid colour baked into it, so LVGL only ever copies opaque pixels --
// no alpha, no transform. Only the columns a cover leaves uncovered by the ones
// nearer the middle are ever warped or drawn, and the work per frame is capped
// (CF_WARP_PX_PER_FRAME): a step that does not fit this frame borrows the
// nearest step already built and is made on a later one.
// ---------------------------------------------------------------------------

// The middle cover and the angle of the others. Compas Player's numbers, on the
// 480-wide panel both players have.
#define CF_FACE_PX 280		   // side of the flat middle cover
#define CF_FAR_WIDTH_PCT 22	   // projected width of a fully turned cover, % of the face
#define CF_SIDE_HEIGHT_PCT 80  // its outer (near) edge, % of the middle cover's height
#define CF_FAR_HEIGHT_PCT 75   // its inner (far) edge, % of its outer edge
#define CF_FAR_SHADE_PCT 35	   // darkening of its inner edge, %
#define CF_REFLECT_PCT 35	   // reflection height, % of the cover's height
#define CF_REFLECT_ALPHA_PCT 40 // reflection opacity at the cover's bottom edge, %
#define CF_GAP_PX 4			   // between the middle cover and the first turned one
#define CF_PITCH_FAR 11		   // spacing of the turned covers beyond the first
#define CF_STEP_PX ((CF_FACE_PX * 3) / 4) // finger travel per album
#define CF_WARP_PX_PER_FRAME 100000		  // pixels of new warps per frame, nearest the middle first
#define CF_TRIM_MS 2000					  // still this long: drop the in-between warps
#define CF_COAST_MS 300					  // how far a fling coasts, in ms of release velocity
#define CF_PUMP_MS 30

#define CF_FAR_WIDTH_PX (CF_FACE_PX * CF_FAR_WIDTH_PCT / 100)
#define CF_OFF1 (CF_FACE_PX / 2 + CF_GAP_PX + CF_FAR_WIDTH_PX / 2) // middle to the first turned centre

// Five either side of the middle: the row, at these sizes, is exactly the width
// of the panel.
#define CF_SLOTS 11
#define CF_CENTRE 5
#define CF_ONE COVER_FLOW_ONE
#define CF_HALF_STEP (COVER_FLOW_TILT_STEPS / 2)

// Decodes asked of the worker at once. The worker takes them lowest slot first,
// not nearest first, so the carousel keeps its own queue and feeds it the
// middle first and then outwards, two at a time.
#define CF_MAX_INFLIGHT 2

_Static_assert(CF_SLOTS <= COVERLOADER_COVERFLOW_COUNT, "the carousel has more covers than loader slots");

// The gesture.
#define CF_DRAG_COMMIT_PX 12 // travel that separates a tap from a drag
#define FLING_MIN_MS 160
#define FLING_MAX_MS 700
#define FLING_MAX_ITEMS 12
#define SAMPLE_WINDOW_MS 100 // velocity is read over the last stretch of the drag
#define MAX_PX_PER_S 8000
#define FINGER_STILL_MS 80 // a release this long after the last move starts no fling

// The scrub track along the bottom, and its letter bubble.
#define AZ_H 58
#define AZ_BOTTOM 12 // between the track's band and the bottom edge
#define GRIP_W 72	 // the cap is drawn at its design size and stretched to this
#define GRIP_H COVER_FLOW_CAP_HEIGHT
#define TRACK_H 8
#define TRACK_INSET 16
#define BUBBLE_W 48

// The band at the bottom of the Music page the opening pull has to start in,
// and the travel that hands the sheet over to the finger.
#define CF_EDGE_H 56
#define CF_EDGE_COMMIT_PX 12

// The grip at the top: how far down it sits and how big a target it is.
#define CF_BAR_TOP 2
#define CF_BAR_HIT_W 180
#define CF_BAR_HIT_H 46

// The slide, when the finger lets go part way.
#define CF_SHEET_MS 260

// The turn, and the card behind the cover.
#define CF_FLIP_MS 130
// The card is Sonix 1.3.2's: 380 wide, as tall as the album needs between
// CF_BACK_H_MIN and a list of CF_BACK_LIST_MAX, centred on the screen.
#define CF_BACK_W 380
#define CF_BACK_PAD 18
#define CF_BACK_BODY_W (CF_BACK_W - 2 * CF_BACK_PAD)
#define CF_BACK_H_MIN 120
#define CF_BACK_LIST_MAX 400
#define CF_BACK_ROW_H 50
#define CF_BACK_ROWS 64
#define CF_BACK_RADIUS 16

// ---------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------

// A warped bitmap of one cover at one angle.
typedef struct {
	uint16_t *buf;	 // opaque RGB565, the page colour baked in; step 0 borrows the face
	int left, right; // initialised destination columns [left, right)
	int side;		 // -1 left of the middle, +1 right, 0 flat
} cf_warp_t;

// What an album brings along: it moves between places as the row shifts, and
// with it its decode request, so a cover that is still being read keeps being
// read when the row moves by one.
typedef struct {
	int item;			// the album, -1 for none
	int loader;			// its coverloader slot, fixed for the life of this record
	uint16_t *face;		// CF_FACE_PX wide, out_h tall, big_alloc'd; NULL: not painted yet
	bool requested;		// a decode is asked for
	bool settled;		// the worker answered, one way or the other
	cf_warp_t warp[COVER_FLOW_TILT_STEPS + 1]; // [0] is the flat middle cover
} cf_content_t;

// The image object of one place.
typedef struct {
	lv_obj_t *img;
	lv_image_dsc_t dsc; // the visible columns of a warp, pointing into its buffer
	const void *data;	// what dsc points at now (NULL: set it again)
	bool shown;
	int32_t x;
	int32_t clip; // first column in the full warp
	int step, side;
} cf_view_t;

typedef struct {
	int32_t x;
	uint32_t t;
} cf_sample_t;

static cover_flow_tilt_t *tilt;
static int out_h;	// the face and its reflection
static uint16_t bg; // the page colour, as it is baked into every warp

static cf_content_t pool[CF_SLOTS];
static cf_content_t *slot[CF_SLOTS];
static cf_view_t view[CF_SLOTS];
static cf_content_t ph[2]; // the placeholder every faceless place shares: [0] flat and left, [1] right

static int32_t pos; // scroll position in albums, 16.16
static int base;	// album nearest the middle
static int label_item = -1;
static bool relayout_wanted; // a pass had to skip work; run it again
static int32_t warp_budget;
static uint32_t budget_tick;
static bool animating;
static uint32_t quiet_since;
static lv_timer_t *pump_timer;

// Geometry, from the panel.
static int screen_w;
static int cx;		   // the middle, in the viewport
static int cover_y;	   // the top of the covers, in the viewport
static int viewport_y; // the viewport's top on the sheet
static int strip_y;	   // the track's band on the sheet

static lv_obj_t *sheet; // the page itself, which slides in from the bottom edge
static lv_obj_t *viewport;
static lv_obj_t *bar_hit;
static lv_obj_t *title_label;
static lv_obj_t *sub_label;
// Under the artist: "12 tracks · 48 min", filled once the row has come to rest
// on an album (a database lookup per album flicked past would be wasted).
static lv_obj_t *info_label;
static int info_item = -1;
static lv_obj_t *empty_label;

// The back of the cover: the track list a tap on the middle cover turns it
// around to show.
static lv_obj_t *back_veil;
static lv_obj_t *back_card;
static lv_obj_t *back_clip; // the window the card shows through, under the status bar
static lv_obj_t *back_fade; // the card fading out under the bar, while it is lifted
static lv_obj_t *back_body;
static lv_obj_t *back_title;
static char back_album[256]; // the name as the library spells it, not as the title shows it
static lv_obj_t *back_sub;
static lv_obj_t *back_list;
static library_index_t *back_ix;
static int back_count;
static bool flipped;
static bool flipping;

static library_index_t *albums;
static int album_count;
static int sheet_h;
static bool sheet_open;
static bool sheet_ready; // the buffers are allocated and the album list is open

static bool enabled;
static bool enabled_loaded;

// The scrub track.
static struct {
	lv_obj_t *touch, *bubble, *bubble_label;
	lv_obj_t *track, *fill, *grip;
	lv_draw_buf_t *cap;
	lv_timer_t *poll;
	lv_indev_t *pointer;
	int32_t left, width, offset, start_x;
	bool moved;
	bool visible;	  // the track is faded in
	char text[2];
	char shown; // letter in the bubble, 0 none
	bool scrubbing;
} az;

// The gesture on the row.
static struct {
	bool tracking, pressed, dragging, sheet_drag, was_animating;
	lv_point_t start;
	int32_t grab_x, grab_pos;
	cf_sample_t sample[4];
	int sample_n;
} in;

// One window of album names, artists and paths around the middle, so drawing
// the row does not go to the database for every place every time.
#define CF_WINDOW 24
typedef struct {
	char name[192];
	char artist[128];
	char path[512];
	bool has_path;
} cf_row_t;
static cf_row_t window_rows[CF_WINDOW];
static int window_first = -1;
static int window_count;

static void layout_update(void);
static void sheet_park(void);
static void pump_kick(void);
static void az_update(void);
static void az_show(bool show);

// ---------------------------------------------------------------------------
// the setting
// ---------------------------------------------------------------------------

bool coverflow_enabled(void) {
	if (!enabled_loaded) {
		enabled_loaded = true;
		enabled = config_get_int("library", "coverflow", 0) != 0;
	}
	return enabled;
}

void coverflow_set_enabled(bool on) {
	if (coverflow_enabled() == on) {
		return;
	}
	enabled = on;
	config_set_int("library", "coverflow", on ? 1 : 0);
	config_save();
}

// ---------------------------------------------------------------------------
// the album window
// ---------------------------------------------------------------------------

typedef struct {
	int written;
} fill_t;

static bool window_fill_cb(const char *name, const char *path, const char *artist, void *user) {
	fill_t *fill = user;
	if (fill->written >= CF_WINDOW) {
		return false;
	}
	cf_row_t *row = &window_rows[fill->written++];
	snprintf(row->name, sizeof(row->name), "%s", name ? name : "");
	snprintf(row->artist, sizeof(row->artist), "%s", artist ? artist : "");
	row->has_path = path && path[0];
	snprintf(row->path, sizeof(row->path), "%s", row->has_path ? path : "");
	return true;
}

// Makes sure `index` is inside the cached window, re-reading it if not. A
// screenful at a time rather than a row at a time: the row is walked, so the
// next read is nearly always next to this one.
static void window_cover(int index) {
	if (!albums || album_count <= 0) {
		window_first = -1;
		window_count = 0;
		return;
	}
	if (window_first >= 0 && index >= window_first && index < window_first + window_count) {
		return;
	}

	int first = index - CF_WINDOW / 2;
	if (first + CF_WINDOW > album_count) {
		first = album_count - CF_WINDOW;
	}
	if (first < 0) {
		first = 0;
	}

	fill_t fill = {0};
	library_index_window(albums, first, CF_WINDOW, window_fill_cb, &fill);
	window_first = fill.written > 0 ? first : -1;
	window_count = fill.written;
}

static const cf_row_t *album_at(int index) {
	if (index < 0 || index >= album_count) {
		return NULL;
	}
	window_cover(index);
	if (window_first < 0 || index < window_first || index >= window_first + window_count) {
		return NULL;
	}
	return &window_rows[index - window_first];
}

// ---------------------------------------------------------------------------
// faces
// ---------------------------------------------------------------------------

static size_t face_bytes(void) { return (size_t)CF_FACE_PX * (size_t)out_h * 2; }

static uint16_t rgb565_of(lv_color_t c) {
	return (uint16_t)(((c.red & 0xF8) << 8) | ((c.green & 0xFC) << 3) | (c.blue >> 3));
}

// The card, over the square part of a face. The rows under it are the
// reflection's, written by the flat warp.
static void face_fill(uint16_t *face, lv_color_t colour) {
	uint16_t c = rgb565_of(colour);
	int n = CF_FACE_PX * CF_FACE_PX;
	for (int i = 0; i < n; i++) {
		face[i] = c;
	}
}

// Lays an ARGB8888 glyph over the card, tinted, with its own alpha, at its own
// size: enlarging a small icon puts a staircase on every curve.
static void face_draw_glyph(uint16_t *face, const lv_image_dsc_t *glyph, lv_color_t tint, unsigned opa) {
	int gw = (int)glyph->header.w;
	int gh = (int)glyph->header.h;
	if (gw <= 0 || gh <= 0 || gw > CF_FACE_PX || gh > CF_FACE_PX) {
		return;
	}
	int ox = (CF_FACE_PX - gw) / 2;
	int oy = (CF_FACE_PX - gh) / 2;
	unsigned tr = tint.red, tg = tint.green, tb = tint.blue;

	for (int y = 0; y < gh; y++) {
		const uint8_t *srow = glyph->data + (size_t)y * glyph->header.stride;
		uint16_t *drow = face + (size_t)(oy + y) * CF_FACE_PX + ox;
		for (int x = 0; x < gw; x++) {
			unsigned a = srow[x * 4 + 3] * opa / 255;
			if (!a) {
				continue;
			}
			uint16_t c = drow[x];
			unsigned r = ((c >> 11) & 0x1F) << 3;
			unsigned g = ((c >> 5) & 0x3F) << 2;
			unsigned b = (c & 0x1F) << 3;
			r = (tr * a + r * (255 - a)) / 255;
			g = (tg * a + g * (255 - a)) / 255;
			b = (tb * a + b * (255 - a)) / 255;
			drow[x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
		}
	}
}

// The artwork, centred on the card, whatever size it came back at: a sleeve
// that is not square keeps its shape and the card shows around it.
static void face_draw_cover(uint16_t *face, const cover_image_t *cover) {
	int w = (int)cover->dsc.header.w;
	int h = (int)cover->dsc.header.h;
	if (!cover->pixels || w <= 0 || h <= 0) {
		return;
	}
	int stride = (int)cover->dsc.header.stride / 2;
	int ox = (CF_FACE_PX - w) / 2;
	int oy = (CF_FACE_PX - h) / 2;
	int x0 = ox < 0 ? -ox : 0;
	int y0 = oy < 0 ? -oy : 0;
	int x1 = ox + w > CF_FACE_PX ? CF_FACE_PX - ox : w;
	int y1 = oy + h > CF_FACE_PX ? CF_FACE_PX - oy : h;

	for (int y = y0; y < y1; y++) {
		const uint16_t *srow = (const uint16_t *)cover->pixels + (size_t)y * stride;
		uint16_t *drow = face + (size_t)(oy + y) * CF_FACE_PX + ox;
		memcpy(drow + x0, srow + x0, (size_t)(x1 - x0) * 2);
	}
}

static uint16_t *face_from_cover(const cover_image_t *cover) {
	uint16_t *face = big_alloc(face_bytes());
	if (!face) {
		return NULL;
	}
	face_fill(face, theme_dark()->surface);
	face_draw_cover(face, cover);
	return face;
}

// ---------------------------------------------------------------------------
// warps (Compas Player's cover_flow_warp.c, on big_alloc so that putting the
// sheet away gives the pages back to the kernel)
// ---------------------------------------------------------------------------

static size_t warp_bytes(int step) { return cover_flow_tilt_bytes(tilt, step); }

// Keeps one initialised interval, filling gaps when a hidden slice appears.
// Returns the number of columns newly warped, or -1 on failure.
static int warp_require(cf_warp_t *w, int step, int side, uint16_t *src, int left, int right) {
	if (left < 0) {
		left = 0;
	}
	if (right > tilt->steps[step].width) {
		right = tilt->steps[step].width;
	}
	if (left >= right) {
		return 0;
	}
	if (step == 0) {
		w->buf = src;
	} else if (!w->buf) {
		w->buf = big_alloc(warp_bytes(step));
	}
	if (!w->buf) {
		return -1;
	}
	if (w->side != side || w->left == w->right) {
		w->left = w->right = left;
	}
	int from = left < w->left ? left : w->left;
	int to = right > w->right ? right : w->right;
	int columns = (w->left - from) + (to - w->right);
	if (from < w->left) {
		cover_flow_tilt_warp_columns(tilt, step, side < 0, src, w->buf, bg, from, w->left);
	}
	if (to > w->right) {
		cover_flow_tilt_warp_columns(tilt, step, side < 0, src, w->buf, bg, w->right, to);
	}
	w->left = from;
	w->right = to;
	w->side = side;
	return columns;
}

static bool warp_build(cf_warp_t *w, int step, int side, uint16_t *src) {
	return warp_require(w, step, side, src, 0, tilt->steps[step].width) >= 0;
}

static void warp_free(cf_warp_t *w, int step) {
	if (step && w->buf) {
		big_free(w->buf, warp_bytes(step));
	}
	memset(w, 0, sizeof(*w));
}

// Frees what an album brought, lets go of its decode, and rebinds the record to
// `item`.
static void content_clear(cf_content_t *c, int item) {
	if (c->requested) {
		coverloader_release(c->loader);
	}
	if (c->face) {
		big_free(c->face, face_bytes());
	}
	for (int s = 0; s <= COVER_FLOW_TILT_STEPS; s++) {
		warp_free(&c->warp[s], s);
	}
	int loader = c->loader;
	memset(c, 0, sizeof(*c));
	c->loader = loader;
	c->item = item;
}

// ---------------------------------------------------------------------------
// the placeholder
// ---------------------------------------------------------------------------

// The card and the album glyph. Its flat warp and the two full turns are made
// at once; the steps in between when first needed.
static bool placeholder_create(void) {
	uint16_t *src = big_alloc(face_bytes());
	if (!src) {
		return false;
	}
	face_fill(src, theme_dark()->surface);
	face_draw_glyph(src, &icon_album_big, theme_dark()->text_secondary, 90);
	ph[0].face = ph[1].face = src; // [0] owns it
	ph[0].item = ph[1].item = -1;
	bool ok = warp_build(&ph[0].warp[0], 0, 0, src);
	for (int side = 0; ok && side < 2; side++) {
		ok = warp_build(&ph[side].warp[COVER_FLOW_TILT_STEPS], COVER_FLOW_TILT_STEPS, side ? 1 : -1, src);
	}
	return ok;
}

static void placeholder_destroy(void) {
	ph[1].face = NULL; // the same pixels as ph[0]'s
	ph[0].loader = ph[1].loader = -1;
	ph[0].requested = ph[1].requested = false;
	content_clear(&ph[0], -1);
	content_clear(&ph[1], -1);
}

// ---------------------------------------------------------------------------
// layout (Compas Player's cover_flow_layout.c)
// ---------------------------------------------------------------------------

// The k-th place counting outward from the middle: 0, +1, -1, +2, -2, ...
static inline int centre_out(int k) { return CF_CENTRE + ((k & 1) ? (k + 1) / 2 : -(k / 2)); }

static void hide_view(cf_view_t *v) {
	if (!v->shown) {
		return;
	}
	lv_obj_set_hidden(v->img, true);
	v->data = NULL;
	v->shown = false;
}

static void views_hide_all(void) {
	for (int i = 0; i < CF_SLOTS; i++) {
		hide_view(&view[i]);
		view[i].data = NULL;
		if (view[i].img) {
			lv_image_set_src(view[i].img, NULL);
		}
	}
}

static void slots_reset(int new_base) {
	base = new_base;
	for (int i = 0; i < CF_SLOTS; i++) {
		content_clear(slot[i], new_base + i - CF_CENTRE);
		view[i].data = NULL;
	}
}

// The intermediate steps are only reachable by the places next to the middle,
// and only in the part of the range their distance allows. Step 0 belongs to
// the face and stays.
static bool step_cacheable(int i, int step) {
	int o = i - CF_CENTRE;
	if (o == 0) {
		return step <= CF_HALF_STEP;
	}
	return (o == 1 || o == -1) && step >= CF_HALF_STEP;
}

static void trim_caches(void) {
	for (int i = 0; i < CF_SLOTS; i++) {
		for (int s = 1; s < COVER_FLOW_TILT_STEPS; s++) {
			if (!step_cacheable(i, s)) {
				warp_free(&slot[i]->warp[s], s);
			}
		}
	}
}

// The row moved by `shift` albums: the records rotate with their albums and the
// ones that wrapped round are rebound to the new edge albums.
static void shift_slots(int new_base) {
	int shift = new_base - base;
	if (shift >= CF_SLOTS || shift <= -CF_SLOTS) {
		slots_reset(new_base);
		return;
	}
	cf_content_t *old[CF_SLOTS];
	memcpy(old, slot, sizeof(old));
	for (int i = 0; i < CF_SLOTS; i++) {
		slot[i] = old[((i + shift) % CF_SLOTS + CF_SLOTS) % CF_SLOTS];
		view[i].data = NULL;
		bool wrapped = shift > 0 ? i >= CF_SLOTS - shift : i < -shift;
		if (wrapped) {
			content_clear(slot[i], new_base + i - CF_CENTRE);
		}
	}
	base = new_base;
	trim_caches();
}

static bool warp_ready(const cf_warp_t *w, int side) { return w->buf && w->side == side; }

// The nearest already built step to `step`, or NULL.
static const uint16_t *nearest_ready(const cf_content_t *c, int step, int side, int *picked) {
	for (int d = 1; d < COVER_FLOW_TILT_STEPS; d++) {
		int lo = step - d, hi = step + d;
		if (lo >= 1 && warp_ready(&c->warp[lo], side)) {
			*picked = lo;
			return c->warp[lo].buf;
		}
		if (hi < COVER_FLOW_TILT_STEPS + 1 && warp_ready(&c->warp[hi], side)) {
			*picked = hi;
			return c->warp[hi].buf;
		}
	}
	return NULL;
}

// A plain RGB565 image of `w` columns read from `data`, whose rows are `stride`
// bytes apart.
static void dsc_init(lv_image_dsc_t *d, int w, int h, uint32_t stride, const void *data) {
	memset(d, 0, sizeof(*d));
	d->header.magic = LV_IMAGE_HEADER_MAGIC;
	d->header.cf = LV_COLOR_FORMAT_RGB565;
	d->header.w = (uint32_t)w;
	d->header.h = (uint32_t)h;
	d->header.stride = stride;
	d->data = data;
	d->data_size = stride * (uint32_t)h; // LVGL checks stride * h; a clipped view reads less
}

// Pixels a build writes. The flat warp is the face itself, so only its
// reflection counts.
static int32_t warp_cost(int step) {
	return tilt->steps[step].width * (step ? tilt->out_h : tilt->out_h - tilt->face_px);
}

// Choose the cached angle before clipping, so the fallback's geometry decides
// the visible span.
static cf_content_t *pick_content(int i, int step, int side, int *picked) {
	cf_content_t *c = slot[i];
	if (!c->face) {
		c = &ph[side > 0];
	}
	*picked = step;
	if (!warp_ready(&c->warp[step], side) && warp_cost(step) > warp_budget) {
		if (nearest_ready(c, step, side, picked)) {
			relayout_wanted = true;
		}
	}
	if (!warp_ready(&c->warp[*picked], side)) {
		warp_budget -= warp_cost(*picked);
	}
	return c;
}

// One place in this pass, before the covers in front clip it.
typedef struct {
	cf_content_t *content; // NULL: nothing to show
	cover_flow_span_t ext; // its columns on screen
	int step, side;
} cf_placed_t;

static void place_slot(int i, cf_placed_t *out) {
	int item = base + i - CF_CENTRE;
	memset(out, 0, sizeof(*out));
	if (item < 0 || item >= album_count) {
		return;
	}
	int32_t d = item * CF_ONE - pos;
	int32_t ad = d < 0 ? -d : d;
	int step = cover_flow_step_for(ad), side = step ? (d < 0 ? -1 : 1) : 0;
	out->content = pick_content(i, step, side, &step);
	int width = tilt->steps[step].width;
	int32_t off = cover_flow_offset_for(ad, CF_OFF1, CF_PITCH_FAR);
	int32_t x = cx + (d < 0 ? -off : off) - width / 2;
	out->ext.from = x;
	out->ext.to = x + width;
	out->step = step;
	out->side = step ? side : 0;
}

// Builds only the columns the covers in front leave open, keeping them as they
// move.
static const uint16_t *visible_pixels(const cf_placed_t *pl, cover_flow_span_t vis) {
	cf_warp_t *w = &pl->content->warp[pl->step];
	int columns =
		warp_require(w, pl->step, pl->side, pl->content->face, vis.from - pl->ext.from, vis.to - pl->ext.from);
	if (columns < 0) {
		relayout_wanted = true;
		return NULL;
	}
	int height = pl->step ? tilt->out_h : tilt->out_h - tilt->face_px;
	warp_budget -= columns * height;
	return w->buf + (vis.from - pl->ext.from);
}

// Shows columns `vis` of the placed bitmap: a descriptor over the same pixels,
// no copy.
static void show_view(int i, const cf_placed_t *pl, cover_flow_span_t vis) {
	cf_view_t *v = &view[i];
	if (vis.to <= vis.from || !pl->content) {
		hide_view(v);
		return;
	}
	const void *data = visible_pixels(pl, vis);
	if (!data) {
		hide_view(v);
		return;
	}
	uint32_t w = (uint32_t)(vis.to - vis.from), stride = (uint32_t)(pl->ext.to - pl->ext.from) * 2;
	lv_obj_set_pos(v->img, vis.from, cover_y); // before the source, so only the final place is invalidated
	if (v->data != data || v->side != pl->side || v->dsc.header.w != w || v->dsc.header.stride != stride) {
		dsc_init(&v->dsc, (int)w, tilt->out_h, stride, data);
		lv_image_set_src(v->img, &v->dsc);
		v->data = data;
	}
	if (!v->shown) {
		lv_obj_set_hidden(v->img, false);
		v->shown = true;
	}
	v->x = vis.from;
	v->clip = vis.from - pl->ext.from;
	v->step = pl->step;
	v->side = pl->side;
}

// Each shown cover keeps only the columns the ones nearer the middle leave
// open.
static void apply_visible(const cf_placed_t *pl) {
	cover_flow_span_t ext[CF_SLOTS], vis[CF_SLOTS];
	for (int i = 0; i < CF_SLOTS; i++) {
		ext[i] = pl[i].ext; // empty for a place with nothing to show
	}
	cover_flow_visible(ext, CF_SLOTS, CF_CENTRE, vis);
	for (int k = 0; k < CF_SLOTS; k++) {
		int i = centre_out(k);
		if (vis[i].from < 0) {
			vis[i].from = 0;
		}
		if (vis[i].to > screen_w) {
			vis[i].to = screen_w;
		}
		show_view(i, &pl[i], vis[i]);
	}
}

static void trim_steps(cf_content_t *c) {
	for (int s = 1; s < COVER_FLOW_TILT_STEPS; s++) {
		warp_free(&c->warp[s], s);
	}
}

// Frees the in-between warps once the covers rest: they show only the flat or
// the full turn.
static void trim_idle(void) {
	for (int i = 0; i < CF_SLOTS; i++) { // a view still on an in-between step would lose its pixels
		if (view[i].shown && view[i].step % COVER_FLOW_TILT_STEPS) {
			return;
		}
	}
	for (int i = 0; i < CF_SLOTS; i++) {
		trim_steps(slot[i]);
	}
	trim_steps(&ph[0]);
	trim_steps(&ph[1]);
}

// Refilled at most once per half refresh period, so every layout pass of one
// loop pass shares the same budget.
static void refill_budget(void) {
	if (lv_tick_elaps(budget_tick) < LV_DEF_REFR_PERIOD / 2) {
		return;
	}
	budget_tick = lv_tick_get();
	warp_budget = CF_WARP_PX_PER_FRAME;
}

static void update_labels(void) {
	if (label_item == base || base < 0 || base >= album_count) {
		return;
	}
	label_item = base;
	const cf_row_t *album = album_at(base);
	// The row's name is the album's value (name and key, see library.h).
	char shown[256];
	library_album_title(album ? album->name : "", shown, sizeof(shown));
	scrolltext_set(title_label, shown);
	scrolltext_set(sub_label, album ? album->artist : "");
	if (info_item != base) {
		scrolltext_set(info_label, ""); // until the row settles on it
	}
}

// The middle album's length, looked up once the row is still on it.
static void update_info(void) {
	if (info_item == base || base < 0 || base >= album_count || !info_label) {
		return;
	}
	info_item = base;
	const cf_row_t *album = album_at(base);
	library_album_info_t info;
	char summary[96] = "";
	if (album && library_album_info(album->name, &info)) {
		library_album_summary(&info, summary, sizeof(summary));
	}
	scrolltext_set(info_label, summary);
}

static void layout_update(void) {
	if (!sheet_ready || album_count <= 0) {
		return;
	}
	// The cover in the middle is the one being turned over: nothing may move or
	// swap its pixels until it is back.
	if (flipped || flipping) {
		relayout_wanted = true;
		return;
	}
	int32_t max_pos = (album_count - 1) * CF_ONE;
	if (pos < 0) {
		pos = 0;
	}
	if (pos > max_pos) {
		pos = max_pos;
	}
	int new_base = (pos + CF_ONE / 2) / CF_ONE;
	if (new_base != base) {
		shift_slots(new_base);
		update_labels();
		pump_kick();
	}
	relayout_wanted = false;
	refill_budget();
	int32_t budget = warp_budget;
	cf_placed_t placed[CF_SLOTS];
	for (int k = 0; k < CF_SLOTS; k++) { // middle outward, so the budget goes to what is seen first
		int i = centre_out(k);
		place_slot(i, &placed[i]);
	}
	warp_budget = budget;
	apply_visible(placed);
	az_update();
	if (relayout_wanted) {
		pump_kick();
	}
}

// The place whose cover is at (x, y) in the viewport, or -1.
static int slot_at(int32_t x, int32_t y) {
	for (int i = 0; i < CF_SLOTS; i++) { // the shown parts never overlap
		const cf_view_t *v = &view[i];
		if (!v->shown || x < v->x || x >= v->x + (int32_t)v->dsc.header.w) {
			continue;
		}
		int col = v->clip + x - v->x;
		const cover_flow_tilt_step_t *st = &tilt->steps[v->step];
		if (v->side >= 0) {
			col = st->width - 1 - col;
		}
		if (col < 0 || col >= st->width) {
			continue;
		}
		const cover_flow_tilt_col_t *c = &st->cols[col];
		int row = y - cover_y;
		if (row >= c->top && row < c->top + c->height) {
			return i;
		}
	}
	return -1;
}

// ---------------------------------------------------------------------------
// the pump: takes finished covers from the worker and asks for the next ones
// ---------------------------------------------------------------------------

static bool settled_now(void) { return !in.pressed && !animating && !az.scrubbing; }

static void pump_kick(void) {
	if (!pump_timer || !sheet_ready) {
		return;
	}
	quiet_since = lv_tick_get();
	lv_timer_resume(pump_timer);
}

// A decoded cover arrived for record `c`: printed onto its face, and the views
// showing the placeholder in its place are told to look again.
static void face_arrived(cf_content_t *c, const cover_image_t *image) {
	if (c->face) {
		return;
	}
	c->face = face_from_cover(image);
	if (!c->face) {
		return; // out of memory: the placeholder stays
	}
	for (int i = 0; i < CF_SLOTS; i++) {
		if (slot[i] == c) {
			view[i].data = NULL;
		}
	}
	relayout_wanted = true;
}

static void reap(void) {
	for (int i = 0; i < CF_SLOTS; i++) {
		cf_content_t *c = &pool[i];
		if (!c->requested || c->settled) {
			continue;
		}
		cover_image_t image;
		bool finished = false;
		if (coverloader_take(c->loader, &image, &finished)) {
			image.dsc.data = image.pixels;
			face_arrived(c, &image);
			cover_free(&image);
			c->settled = true;
		} else if (finished) {
			c->settled = true; // no artwork: the placeholder stays
		}
	}
}

// The album the middle has come to rest on is the one being looked at: if its
// cover is already in the thumbnail database there is no reason for it to wait
// behind the worker. cover_thumb_cached() never decodes, so a hit is one read.
static void shortcut_centre(void) {
	cf_content_t *c = slot[CF_CENTRE];
	if (c->face || c->settled || c->item < 0) {
		return;
	}
	const cf_row_t *album = album_at(c->item);
	if (!album || !album->has_path) {
		return;
	}
	cover_image_t cached;
	if (cover_thumb_cached(album->path, CF_FACE_PX, &cached)) {
		face_arrived(c, &cached);
		cover_free(&cached);
		if (c->requested) {
			coverloader_release(c->loader);
			c->requested = false;
		}
		c->settled = true;
	}
}

// Asks for the covers still missing, the middle first and then outwards, never
// more than CF_MAX_INFLIGHT at once. True while anything is outstanding.
static bool submit(void) {
	int inflight = 0;
	for (int i = 0; i < CF_SLOTS; i++) {
		if (pool[i].requested && !pool[i].settled) {
			inflight++;
		}
	}
	bool wanting = false;
	for (int k = 0; k < CF_SLOTS; k++) {
		cf_content_t *c = slot[centre_out(k)];
		if (c->item < 0 || c->item >= album_count || c->face || c->settled || c->requested) {
			continue;
		}
		if (inflight >= CF_MAX_INFLIGHT) {
			wanting = true;
			break;
		}
		const cf_row_t *album = album_at(c->item);
		if (!album || !album->has_path) {
			c->settled = true;
			continue;
		}
		coverloader_request(c->loader, album->path, CF_FACE_PX);
		c->requested = true;
		inflight++;
	}
	return inflight > 0 || wanting;
}

static void pump_cb(lv_timer_t *timer) {
	(void)timer;
	if (!sheet_ready) {
		lv_timer_pause(pump_timer);
		return;
	}
	reap();
	bool settled = settled_now();
	if (settled && !flipped && !flipping) {
		shortcut_centre();
		update_info();
	}
	if (relayout_wanted && !animating && !flipped && !flipping) {
		layout_update(); // an animation lays out every frame
	}
	bool busy = submit();
	if (busy || (relayout_wanted && !flipped && !flipping)) {
		quiet_since = lv_tick_get();
		return;
	}
	if (!settled || flipped || flipping) {
		lv_timer_pause(pump_timer); // the end of the gesture, or of the turn, wakes it
	} else if (lv_tick_elaps(quiet_since) >= CF_TRIM_MS) {
		trim_idle();
		lv_timer_pause(pump_timer);
	}
}

// ---------------------------------------------------------------------------
// scrolling (Compas Player's cover_flow_input.c)
// ---------------------------------------------------------------------------

static void anim_exec_cb(void *var, int32_t v) {
	(void)var;
	pos = v;
	layout_update();
}

static void anim_done_cb(lv_anim_t *a) {
	(void)a;
	animating = false;
	az_show(false);
	pump_kick();
}

static void stop_anim(void) {
	lv_anim_delete(&pos, anim_exec_cb);
	animating = false;
}

static void animate_to(int32_t target, uint32_t ms) {
	stop_anim();
	if (target == pos) {
		pump_kick();
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, &pos);
	lv_anim_set_values(&a, pos, target);
	lv_anim_set_duration(&a, ms);
	lv_anim_set_exec_cb(&a, anim_exec_cb);
	lv_anim_set_completed_cb(&a, anim_done_cb);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	animating = true;
	lv_anim_start(&a);
}

// Animates the row to `item`.
static void scroll_to(int item) {
	if (item < 0 || item >= album_count) {
		return;
	}
	int32_t dist = abs(item * CF_ONE - pos) / CF_ONE;
	uint32_t ms = FLING_MIN_MS + (uint32_t)dist * 60;
	animate_to(item * CF_ONE, ms > FLING_MAX_MS ? FLING_MAX_MS : ms);
}

static void add_sample(int32_t x) {
	if (in.sample_n == 4) {
		for (int i = 1; i < 4; i++) {
			in.sample[i - 1] = in.sample[i];
		}
		in.sample_n = 3;
	}
	in.sample[in.sample_n].x = x;
	in.sample[in.sample_n].t = lv_tick_get();
	in.sample_n++;
}

// Release velocity in albums per second, 16.16, positive towards higher albums.
static int32_t release_velocity(void) {
	if (in.sample_n < 2) {
		return 0;
	}
	const cf_sample_t *last = &in.sample[in.sample_n - 1];
	if (lv_tick_elaps(last->t) > FINGER_STILL_MS) {
		return 0;
	}
	const cf_sample_t *first = last;
	for (int i = in.sample_n - 2; i >= 0; i--) {
		if (last->t - in.sample[i].t > SAMPLE_WINDOW_MS) {
			break;
		}
		first = &in.sample[i];
	}
	uint32_t dt = last->t - first->t;
	if (dt == 0) {
		return 0;
	}
	int32_t px_per_s = (last->x - first->x) * 1000 / (int32_t)dt;
	if (px_per_s > MAX_PX_PER_S) {
		px_per_s = MAX_PX_PER_S;
	}
	if (px_per_s < -MAX_PX_PER_S) {
		px_per_s = -MAX_PX_PER_S;
	}
	return -(px_per_s * CF_ONE) / CF_STEP_PX; // dragging left moves to higher albums
}

// Coasts with the release velocity, then lands on an album.
static void fling(void) {
	int32_t v = release_velocity();
	int32_t coast = v * CF_COAST_MS / 1000; // 16.16 albums
	int32_t target = (pos + coast + CF_ONE / 2) / CF_ONE;
	int32_t from = (pos + CF_ONE / 2) / CF_ONE;
	if (target > from + FLING_MAX_ITEMS) {
		target = from + FLING_MAX_ITEMS;
	}
	if (target < from - FLING_MAX_ITEMS) {
		target = from - FLING_MAX_ITEMS;
	}
	if (target < 0) {
		target = 0;
	}
	if (target > album_count - 1) {
		target = album_count - 1;
	}
	scroll_to(target);
}

// ---------------------------------------------------------------------------
// The back of the cover
//
// A tap on the middle cover turns it round: the cover narrows to nothing about
// its middle, reflection and all, and the back opens out of nothing in its
// place, the same way. Closing runs the two steps backwards.
//
// The back carries the album's tracks and nothing else. It is built out of the
// same pieces popover.c uses: a black veil at sixty per cent, a surface-coloured
// card with a sixteen-pixel radius, rows separated by a hairline of the
// secondary text colour at twenty per cent.
// ---------------------------------------------------------------------------

typedef struct {
	int written;
	char artist[192];
	// Each row's length label and its track, filled in by back_fill_durations()
	// once the window is read: library_index_window() calls track_fill_cb with
	// the library lock held, and library_track_duration() takes the same,
	// non-recursive lock.
	lv_obj_t *duration[CF_BACK_ROWS];
	// And its stars (a gold one and the number), on rated tracks only, the
	// same as in the library lists.
	lv_obj_t *rating[CF_BACK_ROWS];
	char *path[CF_BACK_ROWS];
} track_fill_t;

// The track each row stands for, and its name, for the long-press menu.
// Replaced whenever the card is filled again.
static char *back_path[CF_BACK_ROWS];
static char *back_name[CF_BACK_ROWS];
static lv_obj_t *back_rating[CF_BACK_ROWS]; // each row's stars (track_fill_t.rating)

// A row's stars from the index: the gold one and "4.5", or nothing when the
// track has no rating.
static void back_show_rating(lv_obj_t *rating, const char *path) {
	if (!rating) {
		return;
	}
	int halves = path ? library_track_rating(path) : 0;
	if (halves <= 0) {
		lv_obj_set_hidden(rating, true);
		return;
	}
	lv_obj_t *number = lv_obj_get_child(rating, 1);
	if (halves % 2) {
		lv_label_set_text_fmt(number, "%d.5", halves / 2);
	} else {
		lv_label_set_text_fmt(number, "%d", halves / 2);
	}
	lv_obj_set_hidden(rating, false);
}

void coverflow_rating_changed(const char *path) {
	for (int i = 0; path && i < CF_BACK_ROWS; i++) {
		if (back_path[i] && back_rating[i] && strcmp(back_path[i], path) == 0) {
			back_show_rating(back_rating[i], path);
		}
	}
}

// The track's length on the right of its row, as the scan stored it (the same
// lookup and format as the library lists since 1.3.3). Hidden when the scan could
// not read it: no length is better than a wrong "0:00".
static void back_fill_durations(track_fill_t *fill) {
	for (int i = 0; i < fill->written; i++) {
		back_show_rating(fill->rating[i], fill->path[i]);
		back_rating[i] = fill->rating[i];
		long seconds = fill->path[i] ? library_track_duration(fill->path[i]) : -1;
		if (seconds > 0 && fill->duration[i]) {
			char text[16];
			formatDoubleSeconds((double)seconds, text, sizeof(text));
			lv_label_set_text(fill->duration[i], text);
			lv_obj_set_hidden(fill->duration[i], false);
		}
		// Kept for the row's long-press menu (back_row_menu_cb).
		back_path[i] = fill->path[i];
		fill->path[i] = NULL;
	}
}

static void back_rows_forget(void) {
	for (int i = 0; i < CF_BACK_ROWS; i++) {
		free(back_path[i]);
		free(back_name[i]);
		back_path[i] = NULL;
		back_name[i] = NULL;
		back_rating[i] = NULL;
	}
}

// The long-press menu on a row: the same actions as a track's menu in the
// library lists (medialist.c), minus "Show album" -- the card is the album.
static int menu_row = -1;

static const char *menu_track(void) {
	return menu_row >= 0 && menu_row < CF_BACK_ROWS ? back_path[menu_row] : NULL;
}

static void menu_fav_action(void *user) {
	(void)user;
	const char *path = menu_track();
	if (path) {
		library_fav_toggle(path, back_name[menu_row] ? back_name[menu_row] : "", "");
	}
}

static void menu_queue_action(void *user) {
	(void)user;
	const char *path = menu_track();
	if (path && playlist_enqueue(path)) {
		device_state_queue_changed();
		toast_success("added_to_the_queue");
	}
}

// The playlist picker and the details are pages: the sheet sits over every
// page, so it is put away first and the page comes up where it can be seen.
static void menu_playlist_action(void *user) {
	(void)user;
	const char *path = menu_track();
	if (path) {
		char keep[1024];
		snprintf(keep, sizeof(keep), "%s", path);
		coverflow_close();
		playlistpage_add_track(keep);
	}
}

static void menu_rate_action(void *user) {
	(void)user;
	const char *path = menu_track();
	if (path) {
		ratingcard_open(path, back_name[menu_row] ? back_name[menu_row] : "");
	}
}

static void menu_details_action(void *user) {
	(void)user;
	const char *path = menu_track();
	if (path) {
		char keep[1024];
		snprintf(keep, sizeof(keep), "%s", path);
		coverflow_close();
		trackmenu_details_open(keep);
	}
}

// The long-press menu opens under its row, never above it and never over the
// status bar or the scrub track. A row too low for that lifts the whole card
// first, just far enough, and the card settles back when the menu closes.
#define CF_LIFT_UP_MS 220
#define CF_LIFT_DOWN_MS 200
#define CF_LIFT_GAP 8	   // between the menu and the scrub track
#define CF_LIFT_FADE_H 28  // how far under the status bar a lifted card fades out
static int32_t top_bar_h;  // the status bar, kept from coverflow_init()
static lv_obj_t *lift_row; // the row the menu is for, while the card is lifted

static void lift_cb(void *obj, int32_t v) {
	lv_obj_set_style_translate_y(obj, v, 0);
	lv_obj_set_hidden(back_fade, v == 0);
	if (v != 0) {
		lv_obj_move_foreground(back_fade);
	}
}

static void lift_done_cb(lv_anim_t *a) {
	(void)a;
	if (lift_row) {
		popover_reveal_below(lift_row);
	}
}

static void lift_to(int32_t y, uint32_t ms, lv_anim_path_cb_t path, lv_anim_completed_cb_t done) {
	lv_anim_delete(back_card, lift_cb);
	int32_t from = lv_obj_get_style_translate_y(back_card, 0);
	if (from == y) {
		if (done) {
			done(NULL);
		}
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, back_card);
	lv_anim_set_exec_cb(&a, lift_cb);
	lv_anim_set_values(&a, from, y);
	lv_anim_set_duration(&a, ms);
	lv_anim_set_path_cb(&a, path);
	lv_anim_set_completed_cb(&a, done);
	lv_anim_start(&a);
}

static void lift_settle_cb(void) {
	lift_row = NULL;
	lift_to(0, CF_LIFT_DOWN_MS, lv_anim_path_ease_in_out, NULL);
}

// Straight back to rest, for a card that is being put away or refilled.
static void lift_reset(void) {
	lift_row = NULL;
	lv_anim_delete(back_card, lift_cb);
	lift_cb(back_card, 0);
}

// How far up the card has to go for `room` pixels under `row`, 0 when they are
// there already, or -1 when no lift can make them.
static int32_t lift_needed(lv_obj_t *row, int32_t room) {
	lv_area_t r, t;
	lv_obj_get_coords(row, &r);
	lv_obj_get_coords(az.touch, &t);
	int32_t bottom = t.y1 - CF_LIFT_GAP;
	int32_t top = top_bar_h + CF_LIFT_FADE_H; // the row itself stays clear of the fade
	int32_t up = r.y2 + room - bottom;
	if (up <= 0) {
		return 0;
	}
	return r.y1 - up >= top ? up : -1;
}

static void back_row_menu_cb(lv_event_t *e) {
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return;
	}
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (index < 0 || index >= CF_BACK_ROWS || !back_path[index]) {
		return;
	}
	// The lift that ends this press would otherwise arrive as a click and
	// play the track.
	lv_indev_t *indev = lv_indev_active();
	if (indev) {
		lv_indev_wait_release(indev);
	}
	menu_row = index;
	popover_item_t items[5];
	int n = 0;
	items[n++] = (popover_item_t){
		library_fav_contains(back_path[index]) ? "remove_from_favourites" : "medialist_add_to_favourites",
		menu_fav_action, NULL};
	items[n++] = (popover_item_t){"add_to_queue", menu_queue_action, NULL};
	items[n++] = (popover_item_t){"add_to_playlist", menu_playlist_action, NULL};
	items[n++] = (popover_item_t){"rate_track", menu_rate_action, NULL};
	items[n++] = (popover_item_t){"details", menu_details_action, NULL};
	lv_obj_t *row = lv_event_get_current_target(e);
	int32_t room = popover_prepare(items, n);
	int32_t up = lift_needed(row, room);
	if (up < 0) {
		// Taller than the page has room for under any row: Sonix's own
		// placement, the menu by the row wherever it fits.
		popover_close();
		popover_show(row, items, n);
		return;
	}
	popover_on_close(lift_settle_cb);
	lift_row = row;
	lift_to(-up, CF_LIFT_UP_MS, lv_anim_path_ease_out, lift_done_cb);
}

static void track_clicked_cb(lv_event_t *e) {
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return; // a swipe across the list, not a tap
	}
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (!back_ix || index < 0 || index >= back_count) {
		return;
	}

	// The queue is this album, so next and previous walk the record rather than
	// the folder the file happens to live in. The handle is cloned, not handed
	// over: the card keeps its own to draw from.
	if (device_state_play_index(library_index_clone(back_ix), index)) {
		// Say which record is playing: "play consecutive albums" needs to know
		// what is ending to pick what comes next. The name comes from back_album
		// and not from the title label, which may hold dots instead of its end.
		playlist_set_album(back_album);
		player_refresh_now_playing();
	}
	sheet_park();
	switch_screen(player_screen);
}

static bool track_fill_cb(const char *name, const char *path, const char *artist, void *user) {
	track_fill_t *fill = user;
	if (fill->written >= CF_BACK_ROWS) {
		return false;
	}
	if (fill->written == 0 && artist && artist[0]) {
		snprintf(fill->artist, sizeof(fill->artist), "%s", artist);
	}
	int number = ++fill->written;

	lv_obj_t *row = lv_obj_create(back_list);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), CF_BACK_ROW_H);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(row, 12, 0);
	lv_obj_set_style_radius(row, 8, 0);
	lv_obj_add_style(row, &theme_style_dark_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_clickable(row, true);
	lv_obj_add_event_cb(row, track_clicked_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(number - 1));
	lv_obj_add_event_cb(row, back_row_menu_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)(number - 1));
	back_name[number - 1] = name && name[0] ? strdup(name) : NULL;

	// The running number stands in for the artwork the rows do not carry.
	lv_obj_t *num = lv_label_create(row);
	lv_obj_set_width(num, 26);
	lv_obj_set_style_text_align(num, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_add_style(num, &theme_style_dark_text_dim, 0);
	lv_obj_set_style_text_font(num, &font_ui_18, 0);
	lv_label_set_text_fmt(num, "%d", number);

	lv_obj_t *label = lv_label_create(row);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_flex_grow(label, 1);
	// One line, always: LV_LABEL_LONG_DOT wraps before it truncates.
	lv_obj_set_height(label, lv_font_get_line_height(&font_ui_20));
	lv_obj_set_style_text_color(label, theme_dark()->text_primary, 0);
	lv_obj_set_style_text_font(label, &font_ui_20, 0);
	lv_label_set_text(label, name ? name : "");

	// The stars, before the length; filled in with it (back_fill_durations).
	lv_obj_t *rating = lv_obj_create(row);
	lv_obj_remove_style_all(rating);
	lv_obj_set_size(rating, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(rating, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(rating, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(rating, 3, 0);
	lv_obj_set_scrollable(rating, false);
	lv_obj_set_clickable(rating, false);
	lv_obj_set_event_bubble(rating, true);
	lv_obj_t *star = lv_image_create(rating);
	lv_image_set_src(star, &icon_star_filled);
	lv_obj_set_size(star, 16, 16);
	lv_image_set_inner_align(star, LV_IMAGE_ALIGN_STRETCH);
	lv_obj_set_style_image_recolor(star, lv_color_make(0xF5, 0xB4, 0x00), 0);
	lv_obj_set_style_image_recolor_opa(star, LV_OPA_COVER, 0);
	lv_obj_set_clickable(star, false);
	lv_obj_t *stars = lv_label_create(rating);
	lv_label_set_text(stars, "");
	lv_obj_add_style(stars, &theme_style_dark_text_dim, 0);
	lv_obj_set_style_text_font(stars, &font_ui_18, 0);
	lv_obj_set_hidden(rating, true);
	fill->rating[number - 1] = rating;

	// The length, against the right edge; the title is cut before it. Before
	// the hairline, which has to stay the row's last child (see back_fill).
	lv_obj_t *duration = lv_label_create(row);
	lv_obj_add_style(duration, &theme_style_dark_text_dim, 0);
	lv_obj_set_style_text_font(duration, &font_ui_18, 0);
	lv_label_set_text(duration, "");
	lv_obj_set_hidden(duration, true);
	fill->duration[number - 1] = duration;
	fill->path[number - 1] = path && path[0] ? strdup(path) : NULL;

	// A hairline under every row but the last, a child of the row so it
	// travels with it.
	lv_obj_t *sep = lv_obj_create(row);
	lv_obj_remove_style_all(sep);
	lv_obj_set_size(sep, lv_pct(100), 1);
	lv_obj_set_style_bg_color(sep, theme_dark()->text_secondary, 0);
	lv_obj_set_style_bg_opa(sep, LV_OPA_20, 0);
	lv_obj_set_ignore_layout(sep, true);
	lv_obj_align(sep, LV_ALIGN_BOTTOM_MID, 0, 0);
	return true;
}

static void back_close_index(void) {
	if (back_ix) {
		library_index_close(back_ix);
		back_ix = NULL;
	}
	back_count = 0;
}

static void back_fill(const char *album) {
	lv_obj_clean(back_list);
	back_close_index();
	back_rows_forget();
	snprintf(back_album, sizeof(back_album), "%s", album ? album : "");
	char shown[sizeof(back_album)];
	library_album_title(back_album, shown, sizeof(shown));
	lv_label_set_text(back_title, shown);
	lv_label_set_text(back_sub, "");
	if (!back_album[0]) {
		return;
	}

	back_ix =
		library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_ALBUM, back_album, LIBRARY_ORDER_DEFAULT, false);
	if (!back_ix) {
		return;
	}
	track_fill_t fill = {0};
	library_index_window(back_ix, 0, CF_BACK_ROWS, track_fill_cb, &fill);
	back_fill_durations(&fill); // the lock is free again; frees the paths
	back_count = library_index_count(back_ix);

	if (fill.artist[0]) {
		lv_label_set_text(back_sub, fill.artist);
	}
	if (fill.written > 0) {
		// The last row keeps no hairline.
		lv_obj_t *last = lv_obj_get_child(back_list, fill.written - 1);
		if (last) {
			lv_obj_t *sep = lv_obj_get_child(last, -1);
			if (sep) {
				lv_obj_set_hidden(sep, true);
			}
		}
	}

	lv_obj_scroll_to_y(back_list, 0, LV_ANIM_OFF);

	// How tall the card has to be, worked out once, here: only its width moves
	// during the turn.
	lv_obj_update_layout(back_body);
	int height = lv_obj_get_height(back_body) + 2 * CF_BACK_PAD;
	if (height < CF_BACK_H_MIN) {
		height = CF_BACK_H_MIN;
	}
	lift_reset();
	lv_obj_set_height(back_card, height);
	lv_obj_align(back_card, LV_ALIGN_CENTER, 0, -top_bar_h / 2);
}

// Both halves of the turn narrow an object about its own middle.
static void card_width_cb(void *obj, int32_t v) {
	lv_obj_set_width((lv_obj_t *)obj, v);
	lv_obj_align((lv_obj_t *)obj, LV_ALIGN_CENTER, 0, 0);
}

// The middle cover narrowing: a horizontal scale about the image's own centre,
// which is the middle of the flat cover once the row is at rest.
//
// Never a scale near zero. LVGL turns 0 into 1 (1/256), and at that scale its
// software transform steps 65536 source pixels per screen pixel: the bounds of
// the "safe" part of the row overflow and it reads far before the start of the
// picture -- a SIGSEGV, which the crash handler turns into a frozen screen. It
// only happened when a frame was drawn at exactly the start of the turn back,
// which is why it came and went. Narrower than CF_FLIP_MIN_W the cover is simply
// hidden, which is what it looks like anyway.
#define CF_FLIP_MIN_W 24
static void record_width_cb(void *obj, int32_t v) {
	lv_obj_t *image = (lv_obj_t *)obj;
	if (v < CF_FLIP_MIN_W) {
		lv_obj_set_hidden(image, true);
		return;
	}
	lv_image_set_scale_x(image, (uint32_t)((int64_t)LV_SCALE_NONE * v / CF_FACE_PX));
	if (view[CF_CENTRE].shown) {
		lv_obj_set_hidden(image, false);
	}
}

static void back_grown_cb(lv_anim_t *a) {
	(void)a;
	flipping = false;
}

static void record_narrowed_cb(lv_anim_t *a) {
	(void)a;
	lv_obj_set_hidden(view[CF_CENTRE].img, true);

	card_width_cb(back_card, 0);
	lv_obj_set_hidden(back_veil, false);
	lv_obj_move_foreground(back_veil);

	lv_anim_t g;
	lv_anim_init(&g);
	lv_anim_set_var(&g, back_card);
	lv_anim_set_exec_cb(&g, card_width_cb);
	lv_anim_set_values(&g, 0, CF_BACK_W);
	lv_anim_set_duration(&g, CF_FLIP_MS);
	lv_anim_set_completed_cb(&g, back_grown_cb);
	lv_anim_start(&g);
}

static void flip_open(void) {
	const cf_row_t *album = album_at(base);
	if (!album || flipping || flipped || album_count <= 0 || !view[CF_CENTRE].shown) {
		return;
	}
	stop_anim();
	az_show(false);
	flipping = true;
	flipped = true;
	back_fill(album->name);

	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, view[CF_CENTRE].img);
	lv_anim_set_exec_cb(&a, record_width_cb);
	lv_anim_set_values(&a, CF_FACE_PX, 0);
	lv_anim_set_duration(&a, CF_FLIP_MS);
	lv_anim_set_completed_cb(&a, record_narrowed_cb);
	lv_anim_start(&a);
}

static void record_widened_cb(lv_anim_t *a) {
	(void)a;
	lv_image_set_scale_x(view[CF_CENTRE].img, LV_SCALE_NONE);
	if (view[CF_CENTRE].shown) {
		lv_obj_set_hidden(view[CF_CENTRE].img, false);
	}
	flipping = false;
	layout_update();
	pump_kick();
}

static void card_shrunk_cb(lv_anim_t *a) {
	(void)a;
	lv_obj_set_hidden(back_veil, true);
	// Still hidden: record_width_cb shows it once it is wide enough to draw.

	lv_anim_t a2;
	lv_anim_init(&a2);
	lv_anim_set_var(&a2, view[CF_CENTRE].img);
	lv_anim_set_exec_cb(&a2, record_width_cb);
	lv_anim_set_values(&a2, 0, CF_FACE_PX);
	lv_anim_set_duration(&a2, CF_FLIP_MS);
	lv_anim_set_completed_cb(&a2, record_widened_cb);
	lv_anim_start(&a2);
}

static void flip_close(bool animate) {
	if (!flipped) {
		// Already on its way back: when the caller needs it settled now (the
		// sheet going away, the theme changing), finish the turn at once.
		if (flipping && !animate) {
			lv_anim_delete(back_card, card_width_cb);
			lv_anim_delete(view[CF_CENTRE].img, record_width_cb);
			lv_obj_set_hidden(back_veil, true);
			record_widened_cb(NULL);
		}
		return;
	}
	flipped = false;
	lv_anim_delete(back_card, card_width_cb);
	lv_anim_delete(view[CF_CENTRE].img, record_width_cb);

	if (!animate) {
		lv_obj_set_hidden(back_veil, true);
		lv_image_set_scale_x(view[CF_CENTRE].img, LV_SCALE_NONE);
		if (view[CF_CENTRE].shown) {
			lv_obj_set_hidden(view[CF_CENTRE].img, false);
		}
		flipping = false;
		back_close_index();
		layout_update();
		return;
	}

	flipping = true;
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, back_card);
	lv_anim_set_exec_cb(&a, card_width_cb);
	lv_anim_set_values(&a, lv_obj_get_width(back_card), 0);
	lv_anim_set_duration(&a, CF_FLIP_MS);
	lv_anim_set_completed_cb(&a, card_shrunk_cb);
	lv_anim_start(&a);
}

static void back_veil_clicked_cb(lv_event_t *e) {
	(void)e;
	flip_close(true);
}

// ---------------------------------------------------------------------------
// the scrub track (Compas Player's cover_flow_az.c)
// ---------------------------------------------------------------------------

static int32_t scrub_pos(int32_t x) { return cover_flow_scrub_pos(x, az.left, az.width, album_count); }
static int32_t scrub_x(int32_t p) { return cover_flow_scrub_x(p, az.left, az.width, album_count); }

static lv_obj_t *rect(lv_obj_t *parent, int w, int h, lv_color_t color, int radius) {
	lv_obj_t *obj = lv_obj_create(parent);
	lv_obj_remove_style_all(obj);
	lv_obj_set_clickable(obj, false);
	lv_obj_set_scrollable(obj, false);
	lv_obj_set_size(obj, w, h);
	lv_obj_set_style_bg_color(obj, color, 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(obj, radius, 0);
	return obj;
}

static void az_update(void) {
	if (!az.touch) {
		return;
	}
	int32_t x = scrub_x(pos);
	lv_obj_set_x(az.grip, x - GRIP_W / 2);
	lv_obj_set_width(az.fill, x - TRACK_INSET);
	lv_obj_set_x(az.bubble, x - BUBBLE_W / 2);
	if (!az.scrubbing || album_count <= 0) {
		return;
	}
	const cf_row_t *album = album_at(base);
	char shown[256];
	library_album_title(album ? album->name : "", shown, sizeof(shown));
	char letter = library_index_letter(shown);
	if (letter == LIBRARY_INDEX_PAST_Z || !letter) {
		letter = '#';
	}
	if (letter == az.shown) {
		return;
	}
	az.shown = letter;
	az.text[0] = letter;
	az.text[1] = '\0';
	lv_label_set_text_static(az.bubble_label, az.text);
	lv_obj_center(az.bubble_label);
}

static void set_opa(void *obj, int32_t opa) { lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)opa, 0); }

// The track is always on screen (Compas Player hides it until touched; here it
// stays, so it can be found without guessing). Only the letter bubble comes and
// goes, with the scrub.
static void fade(bool fade_in) {
	(void)fade_in;
	lv_anim_delete(az.touch, set_opa);
	lv_obj_set_style_opa(az.touch, LV_OPA_COVER, 0);
	az.visible = true;
}

static void cancel_scrub(void) {
	az.scrubbing = false;
	az.pointer = NULL;
	az.shown = 0;
	if (az.poll) {
		lv_timer_pause(az.poll);
	}
	if (az.bubble) {
		lv_obj_set_hidden(az.bubble, true);
	}
}

// Covers swiped: the track shows while they move and hides once they settle.
static void az_show(bool show) {
	if (az.touch && !az.scrubbing) {
		fade(show);
	}
}

// Leaving: stop any scrub now.
static void az_cancel(void) {
	cancel_scrub();
	if (az.touch) {
		fade(true);
	}
}

static void end_scrub(bool lost) {
	if (!az.scrubbing) {
		return;
	}
	int target = (pos + CF_ONE / 2) / CF_ONE;
	// A tap on the track jumps there.
	if (!az.moved && !lost) {
		target = (scrub_pos(az.start_x - az.offset) + CF_ONE / 2) / CF_ONE;
	}
	cancel_scrub();
	fade(false);
	scroll_to(target);
	pump_kick();
}

static void scrub_at(int32_t x) {
	if (!az.moved && abs(x - az.start_x) < 3) {
		return;
	}
	az.moved = true;
	int32_t p = scrub_pos(x - az.offset);
	if (p == pos) {
		return;
	}
	pos = p;
	layout_update();
}

static void az_poll_cb(lv_timer_t *timer) {
	(void)timer;
	if (!az.scrubbing || !az.pointer) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(az.pointer, &p);
	scrub_at(p.x);
	if (lv_indev_get_state(az.pointer) == LV_INDEV_STATE_RELEASED) {
		end_scrub(false);
	}
}

static void start_scrub(lv_indev_t *pointer, int32_t x) {
	stop_anim();
	in.pressed = in.dragging = false;
	int32_t handle = scrub_x(pos);
	az.offset = abs(x - handle) <= GRIP_W / 2 ? x - handle : 0;
	az.start_x = x;
	az.moved = false;
	az.pointer = pointer;
	az.scrubbing = true;
	fade(true);
	az.shown = 0;
	az_update();
	lv_obj_set_hidden(az.bubble, false);
	lv_obj_move_foreground(az.bubble);
	lv_timer_resume(az.poll);
}

static void strip_cb(lv_event_t *e) {
	if (!sheet_ready || album_count <= 0 || flipped || flipping) {
		return;
	}
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		if (code == LV_EVENT_RELEASED && az.pointer) {
			lv_point_t p;
			lv_indev_get_point(az.pointer, &p);
			scrub_at(p.x);
		}
		end_scrub(code == LV_EVENT_PRESS_LOST);
		return;
	}
	lv_indev_t *pointer = lv_indev_active();
	if (!pointer) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(pointer, &p);
	if (code == LV_EVENT_PRESSED) {
		start_scrub(pointer, p.x);
	} else if (code == LV_EVENT_PRESSING && az.scrubbing) {
		scrub_at(p.x);
	}
}

static void az_build(int strip_h) {
	az.touch = lv_obj_create(sheet);
	lv_obj_remove_style_all(az.touch);
	lv_obj_set_pos(az.touch, 0, strip_y);
	lv_obj_set_size(az.touch, screen_w, strip_h);
	lv_obj_set_scrollable(az.touch, false);
	lv_obj_set_clickable(az.touch, true);
	lv_obj_add_event_cb(az.touch, strip_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(az.touch, strip_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(az.touch, strip_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(az.touch, strip_cb, LV_EVENT_PRESS_LOST, NULL);
	lv_obj_set_style_opa(az.touch, LV_OPA_COVER, 0);
	az.visible = true;

	int32_t grip_y = (strip_h - GRIP_H) / 2;
	int32_t track_y = grip_y + 17 - TRACK_H / 2;
	az.left = TRACK_INSET + GRIP_W / 2;
	az.width = screen_w - 2 * az.left;
	az.track = rect(az.touch, screen_w - 2 * TRACK_INSET, TRACK_H, lv_color_hex(0x3a3e46), LV_RADIUS_CIRCLE);
	lv_obj_set_pos(az.track, TRACK_INSET, track_y);
	az.fill = rect(az.touch, 0, TRACK_H, lv_color_hex(0x848890), LV_RADIUS_CIRCLE);
	lv_obj_set_pos(az.fill, TRACK_INSET, track_y);

	az.cap = lv_draw_buf_create(GRIP_W, GRIP_H, LV_COLOR_FORMAT_ARGB8888, 0);
	if (az.cap) {
		az.grip = lv_image_create(az.touch);
		lv_obj_set_clickable(az.grip, false);
		cover_flow_cap_render(az.cap->data, GRIP_W, GRIP_H, (int)az.cap->header.stride);
		lv_image_set_src(az.grip, az.cap);
		lv_obj_set_y(az.grip, grip_y);
	} else {
		az.grip = rect(az.touch, GRIP_W, 28, lv_color_hex(0x26282d), 5);
		lv_obj_set_y(az.grip, grip_y + 3);
	}

	az.bubble = rect(sheet, BUBBLE_W, BUBBLE_W, lv_color_hex(0x2c2f36), 14);
	lv_obj_set_style_border_width(az.bubble, 1, 0);
	lv_obj_set_style_border_color(az.bubble, lv_color_hex(0x969aa2), 0);
	lv_obj_set_y(az.bubble, strip_y - BUBBLE_W);
	az.bubble_label = lv_label_create(az.bubble);
	lv_obj_set_style_text_color(az.bubble_label, lv_color_hex(0xf0f0f2), 0);
	lv_obj_set_style_text_font(az.bubble_label, &font_ui_28, 0);
	lv_obj_set_hidden(az.bubble, true);
	az.shown = 0;
	az.poll = lv_timer_create(az_poll_cb, CF_PUMP_MS, NULL);
	lv_timer_pause(az.poll);
}

// ---------------------------------------------------------------------------
// The sheet
//
// Not a page. It comes up over the Music grid the way the control centre comes
// down over whatever is underneath, from the Cover Flow tile or by the pull from
// the bottom edge, and goes back down by the grip at the top or a downward drag
// on the covers. Its buffers exist only while it is up, and come from
// big_alloc() so that "exist only while it is up" means the kernel gets the
// pages back.
// ---------------------------------------------------------------------------

// The album in the middle when the row was last put away, by its value rather
// than its place, so albums added or removed in between do not move it. Kept in
// [library] coverflow_album across restarts.
static char remembered[256];
static bool remembered_loaded;

static void remember_centre(void) {
	const cf_row_t *row = album_at(base);
	if (!row || !row->name[0] || strcmp(row->name, remembered) == 0) {
		return;
	}
	snprintf(remembered, sizeof(remembered), "%s", row->name);
	config_set("library", "coverflow_album", remembered);
	config_save();
}

// Everything on the row goes, and is asked for again: the page colour is baked
// into every bitmap, and the card into every face.
static void buffers_free(void) {
	views_hide_all();
	for (int i = 0; i < CF_SLOTS; i++) {
		content_clear(&pool[i], -1);
	}
	placeholder_destroy();
}

static bool buffers_alloc(void) {
	bg = rgb565_of(theme_dark()->screen_bg);
	if (!placeholder_create()) {
		buffers_free();
		return false;
	}
	return true;
}

static bool sheet_prepare(void) {
	if (sheet_ready) {
		return true;
	}
	if (!tilt) {
		return false;
	}
	if (!library_is_open()) {
		gui_notify_no_card();
		return false;
	}
	if (!buffers_alloc()) {
		return false;
	}

	albums = library_index_open(LIBRARY_LIST_ALBUMS, LIBRARY_FILTER_NONE, NULL, LIBRARY_ORDER_DEFAULT, false);
	album_count = albums ? library_index_count(albums) : 0;
	window_first = -1;
	window_count = 0;
	if (!remembered_loaded) {
		remembered_loaded = true;
		snprintf(remembered, sizeof(remembered), "%s", config_get("library", "coverflow_album", ""));
	}
	int at = remembered[0] && albums ? library_index_find_name(albums, remembered) : -1;
	if (at < 0 || at >= album_count) {
		at = 0;
	}
	sheet_ready = true;

	pos = (int32_t)at * CF_ONE;
	label_item = -1;
	info_item = -1;
	warp_budget = CF_WARP_PX_PER_FRAME;
	budget_tick = lv_tick_get();
	memset(&in, 0, sizeof(in));
	slots_reset(at);
	layout_update();
	update_labels();
	az_cancel();
	az_update();
	lv_obj_set_hidden(empty_label, album_count > 0);
	lv_obj_set_hidden(az.touch, album_count <= 0);
	if (album_count <= 0) {
		scrolltext_set(title_label, "");
		scrolltext_set(sub_label, "");
		scrolltext_set(info_label, "");
	}
	pump_kick();

	lv_obj_set_hidden(sheet, false);
	lv_obj_move_foreground(sheet);
	// The clock, battery and volume belong over the sheet, not under it.
	topbar_bring_to_front();
	// Dark in either theme, as the sheet is, and the bar with it.
	topbar_tint_overlay(true, theme_dark()->panel, theme_dark()->text_primary);
	return true;
}

// Puts everything down. Called when the sheet has finished sliding away, and
// when something else takes the screen from under it.
static void sheet_park(void) {
	lv_anim_delete(sheet, NULL);
	stop_anim();
	sheet_open = false;
	lv_obj_set_y(sheet, sheet_h);
	lv_obj_set_hidden(sheet, true);
	if (!sheet_ready) {
		return;
	}
	topbar_tint_overlay(false, lv_color_black(), lv_color_white());
	flip_close(false);
	back_close_index();
	remember_centre();
	az_cancel();
	in.pressed = in.dragging = in.tracking = in.sheet_drag = false;
	lv_timer_pause(pump_timer);
	buffers_free();
	if (albums) {
		library_index_close(albums);
		albums = NULL;
	}
	album_count = 0;
	window_first = -1;
	window_count = 0;
	sheet_ready = false;
}

static void sheet_anim_y_cb(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }

static void sheet_parked_cb(lv_anim_t *a) {
	(void)a;
	if (!sheet_open) {
		sheet_park();
	}
}

static void sheet_slide_to(int y, bool animate) {
	lv_anim_delete(sheet, sheet_anim_y_cb);
	if (!animate) {
		lv_obj_set_y(sheet, y);
		if (!sheet_open) {
			sheet_park();
		}
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, sheet);
	lv_anim_set_exec_cb(&a, sheet_anim_y_cb);
	lv_anim_set_values(&a, lv_obj_get_y(sheet), y);
	lv_anim_set_duration(&a, CF_SHEET_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, sheet_parked_cb);
	lv_anim_start(&a);
}

static int drag_from_y;
static bool sheet_dragging;

static bool sheet_drag_begin(void) {
	if (sheet_dragging) {
		return true;
	}
	lv_anim_delete(sheet, sheet_anim_y_cb);
	if (!sheet_open && !sheet_prepare()) {
		return false;
	}
	sheet_dragging = true;
	drag_from_y = sheet_open ? 0 : sheet_h;
	lv_obj_set_y(sheet, drag_from_y);
	return true;
}

static void sheet_drag_update(int dy) {
	if (!sheet_dragging) {
		return;
	}
	int y = drag_from_y + dy;
	if (y < 0) {
		y = 0;
	}
	if (y > sheet_h) {
		y = sheet_h;
	}
	lv_obj_set_y(sheet, y);
}

static void sheet_drag_end(void) {
	if (!sheet_dragging) {
		return;
	}
	sheet_dragging = false;

	// A quarter of the travel decides it, in whichever direction the gesture
	// started: the same point of no return as the control centre.
	int y = lv_obj_get_y(sheet);
	int travel = y - drag_from_y;
	bool open = drag_from_y == 0 ? travel < sheet_h / 4 : travel < -sheet_h / 4;

	sheet_open = open;
	sheet_slide_to(open ? 0 : sheet_h, true);
}

bool coverflow_is_open(void) { return sheet && !lv_obj_is_hidden(sheet); }

lv_obj_t *coverflow_sheet_obj(void) { return sheet; }

void coverflow_close(void) {
	if (!coverflow_is_open()) {
		return;
	}
	sheet_dragging = false;
	sheet_open = false;
	sheet_park();
}

void coverflow_open(void) {
	if (sheet_open) {
		return;
	}
	if (!sheet_prepare()) {
		return;
	}
	sheet_open = true;
	lv_obj_set_y(sheet, sheet_h);
	sheet_slide_to(0, true);
}

// ---------------------------------------------------------------------------
// the gesture on the row
//
// Sideways moves the row (and a tap picks: the middle cover turns over, a side
// cover is scrolled to). Downwards takes the sheet with it, the way out.
// ---------------------------------------------------------------------------

static void on_tap(lv_point_t p) {
	if (in.was_animating) { // the tap only stopped a fling
		scroll_to(base);
		return;
	}
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return;
	}
	lv_area_t at;
	lv_obj_get_coords(viewport, &at);
	int i = slot_at(p.x - at.x1, p.y - at.y1);
	if (i < 0) {
		return;
	}
	int item = slot[i]->item;
	int32_t d = abs(item * CF_ONE - pos);
	if (item == base && d < CF_ONE / 4) {
		flip_open();
	} else {
		scroll_to(item);
	}
}

static void row_cb(lv_event_t *e) {
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(indev, &p);
	lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_PRESSED) {
		in.tracking = sheet_ready && !flipped && !flipping && !az.scrubbing;
		if (!in.tracking) {
			return;
		}
		in.was_animating = animating;
		stop_anim();
		in.pressed = true;
		in.dragging = false;
		in.sheet_drag = false;
		in.start = p;
		in.sample_n = 0;
		add_sample(p.x);
		return;
	}
	if (!in.tracking) {
		return;
	}

	if (code == LV_EVENT_PRESSING) {
		if (in.sheet_drag) {
			sheet_drag_update(p.y - in.start.y);
			return;
		}
		if (!in.pressed) {
			return;
		}
		add_sample(p.x);
		if (!in.dragging) {
			int adx = abs(p.x - in.start.x), ady = abs(p.y - in.start.y);
			if (adx < CF_DRAG_COMMIT_PX && ady < CF_DRAG_COMMIT_PX) {
				return;
			}
			if (ady > adx) {
				if (p.y > in.start.y && sheet_drag_begin()) {
					// Downwards: the sheet follows the finger, as from the grip.
					in.sheet_drag = true;
					in.pressed = false;
					sheet_drag_update(p.y - in.start.y);
				}
				return; // upwards is nothing
			}
			if (album_count <= 0) {
				return;
			}
			in.dragging = true;
			az_show(true);
			in.grab_x = p.x; // follow from here, so crossing the dead zone does not jump
			in.grab_pos = pos;
		}
		int32_t np = in.grab_pos - (p.x - in.grab_x) * CF_ONE / CF_STEP_PX;
		if (np == pos && !relayout_wanted) {
			return;
		}
		pos = np;
		layout_update();
		return;
	}

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		bool lost = code == LV_EVENT_PRESS_LOST;
		in.tracking = false;
		if (in.sheet_drag) {
			in.sheet_drag = false;
			sheet_drag_end();
			return;
		}
		if (!in.pressed) {
			return;
		}
		in.pressed = false;
		if (in.dragging) {
			in.dragging = false;
			fling();
			if (!animating) {
				az_show(false);
			}
		} else if (!lost && album_count > 0) {
			on_tap(p);
		} else if (album_count > 0) {
			scroll_to(base);
		}
		pump_kick();
	}
}

// ---------------------------------------------------------------------------
// the grip at the top
//
// The sheet follows the finger down and stays wherever it is let go of,
// exactly as it followed the finger up on the way in.
// ---------------------------------------------------------------------------

static void bar_drag_cb(lv_event_t *e) {
	static lv_point_t start;
	static bool tracking;

	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &start);
		tracking = !flipping;
		return;
	}
	if (!tracking) {
		return;
	}

	lv_point_t p;
	lv_indev_get_point(indev, &p);

	if (code == LV_EVENT_PRESSING) {
		if (!sheet_dragging) {
			flip_close(false);
			sheet_drag_begin();
		}
		sheet_drag_update(p.y - start.y);
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		tracking = false;
		sheet_drag_end();
	}
}

// ---------------------------------------------------------------------------
// the pull that brings the sheet up
//
// There is no strip along the bottom of the Music page: an object pinned to the
// bottom edge would eat the taps on the two bottom tiles. The gesture lives on
// the grid itself instead and refuses to start unless the finger went down in
// the bottom band. A tap is untouched either way.
// ---------------------------------------------------------------------------

// True from the moment the upward pull is recognised until one tick after the
// gesture's last event. The pull starts on a tile, and that tile gets its
// CLICKED all the same when the finger lifts.
static bool edge_committed;

bool coverflow_drag_active(void) { return edge_committed; }

static void edge_committed_clear_cb(void *unused) {
	(void)unused;
	edge_committed = false;
}

// While a press that started in the band is being watched, the page is made
// unscrollable, so the pull moves the sheet alone.
static lv_obj_t *held_page;
static bool held_scrollable;
static bool held_chain_ver;

static void page_hold(lv_obj_t *page) {
	held_page = page;
	held_scrollable = lv_obj_is_scrollable(page);
	held_chain_ver = lv_obj_is_scroll_chain_ver(page);
	lv_obj_set_scrollable(page, false);
	lv_obj_set_scroll_chain_ver(page, false);
}

static void page_release(void) {
	if (!held_page) {
		return;
	}
	lv_obj_set_scrollable(held_page, held_scrollable);
	lv_obj_set_scroll_chain_ver(held_page, held_chain_ver);
	held_page = NULL;
}

static void edge_drag_cb(lv_event_t *e) {
	static bool tracking;
	static bool armed;
	static lv_point_t start;

	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_event_code_t code = lv_event_get_code(e);
	int band = (int)(uintptr_t)lv_event_get_user_data(e);

	if (code == LV_EVENT_PRESSED) {
		page_release();
		lv_indev_get_point(indev, &start);
		tracking = coverflow_enabled() && !sheet_open && start.y >= band;
		armed = false;
		if (tracking) {
			page_hold(lv_event_get_current_target(e));
		}
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		page_release();
	}
	if (!tracking) {
		return;
	}

	lv_point_t p;
	lv_indev_get_point(indev, &p);
	int dy = p.y - start.y;

	if (code == LV_EVENT_PRESSING) {
		if (!armed) {
			if (dy >= CF_EDGE_COMMIT_PX) {
				tracking = false;
				page_release();
				return;
			}
			int dx = p.x - start.x;
			int adx = dx < 0 ? -dx : dx;
			if (dy > -CF_EDGE_COMMIT_PX || -dy <= adx) {
				return;
			}
			if (!sheet_drag_begin()) {
				tracking = false;
				page_release();
				return;
			}
			armed = true;
			edge_committed = true;
		}
		sheet_drag_update(dy);
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		tracking = false;
		if (armed) {
			armed = false;
			sheet_drag_end();
			lv_async_call(edge_committed_clear_cb, NULL);
		}
	}
}

void coverflow_attach_edge(lv_obj_t *grid, gui_config_t *cfg) {
	if (!grid) {
		return;
	}
	void *band = (void *)(uintptr_t)(cfg->screen_height - CF_EDGE_H);
	lv_obj_add_event_cb(grid, edge_drag_cb, LV_EVENT_PRESSED, band);
	lv_obj_add_event_cb(grid, edge_drag_cb, LV_EVENT_PRESSING, band);
	lv_obj_add_event_cb(grid, edge_drag_cb, LV_EVENT_RELEASED, band);
	lv_obj_add_event_cb(grid, edge_drag_cb, LV_EVENT_PRESS_LOST, band);
}

// ---------------------------------------------------------------------------
// building it
// ---------------------------------------------------------------------------

// The theme changed under the page. The labels follow on their own (shared
// styles); the covers do not -- the page colour is baked into every bitmap and
// the card into every face -- so the row is thrown away and asked for again,
// which is a handful of reads from the thumbnail database.
static void refresh_theme(void) {
	if (!sheet_ready) {
		return;
	}
	topbar_tint_overlay(true, theme_dark()->panel, theme_dark()->text_primary);
	flip_close(false);
	stop_anim();
	buffers_free();
	if (!buffers_alloc()) {
		sheet_park();
		return;
	}
	label_item = -1;
	info_item = -1;
	slots_reset(base);
	layout_update();
	update_labels();
	pump_kick();
}

static lv_obj_t *make_label(const lv_font_t *font, lv_style_t *style) {
	lv_obj_t *label = lv_label_create(sheet);
	lv_obj_set_width(label, screen_w - 32);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(label, style, 0);
	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_clickable(label, false);
	scrolltext_apply(label);
	lv_obj_set_x(label, 16);
	return label;
}

void coverflow_init(gui_config_t *cfg) {
	static const cover_flow_tilt_params_t params = {CF_FAR_WIDTH_PCT, CF_SIDE_HEIGHT_PCT, CF_FAR_HEIGHT_PCT,
													 CF_FAR_SHADE_PCT, CF_REFLECT_PCT,	   CF_REFLECT_ALPHA_PCT};
	sheet_h = cfg->screen_height;
	screen_w = cfg->screen_width;
	tilt = cover_flow_tilt_create(CF_FACE_PX, &params);
	out_h = tilt ? tilt->out_h : CF_FACE_PX;
	for (int i = 0; i < CF_SLOTS; i++) {
		pool[i].loader = COVERLOADER_COVERFLOW_BASE + i;
		pool[i].item = -1;
		slot[i] = &pool[i];
	}

	sheet = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(sheet);
	lv_obj_add_style(sheet, &theme_style_dark_screen, 0);
	lv_obj_set_size(sheet, cfg->screen_width, cfg->screen_height);
	lv_obj_set_pos(sheet, 0, sheet_h);
	lv_obj_set_scrollable(sheet, false);
	lv_obj_set_hidden(sheet, true);
	// The sheet covers the page underneath: a press that lands on it must not
	// reach through to whatever it is covering.
	lv_obj_set_clickable(sheet, true);

	// The grip. It sits just under the status bar, above everything.
	bar_hit = lv_obj_create(sheet);
	lv_obj_remove_style_all(bar_hit);
	lv_obj_set_size(bar_hit, CF_BAR_HIT_W, CF_BAR_HIT_H);
	lv_obj_align(bar_hit, LV_ALIGN_TOP_MID, 0, cfg->top_bar_height + CF_BAR_TOP);
	lv_obj_set_scrollable(bar_hit, false);
	lv_obj_set_clickable(bar_hit, true);
	lv_obj_add_event_cb(bar_hit, bar_drag_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(bar_hit, bar_drag_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(bar_hit, bar_drag_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(bar_hit, bar_drag_cb, LV_EVENT_PRESS_LOST, NULL);

	lv_obj_t *bar = lv_image_create(bar_hit);
	lv_image_set_src(bar, &icon_control_center_line);
	lv_obj_add_style(bar, &theme_style_dark_icon, 0);
	lv_obj_set_style_image_opa(bar, LV_OPA_60, 0);
	lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);

	// The vertical layout: the grip, then the covers and their reflection with
	// the album and artist under them, centred in what is left above the track.
	viewport_y = cfg->top_bar_height + CF_BAR_TOP + CF_BAR_HIT_H;
	top_bar_h = cfg->top_bar_height;
	strip_y = (int)cfg->screen_height - AZ_H - AZ_BOTTOM;
	int title_h = lv_font_get_line_height(&font_ui_24);
	int sub_h = lv_font_get_line_height(&font_ui_18);
	int area_h = strip_y - viewport_y;
	int block = out_h + 8 + title_h + sub_h;
	cover_y = area_h > block ? (area_h - block) / 2 : 0;
	cx = screen_w / 2;

	// Everything that moves lives in here and is clipped to it.
	viewport = lv_obj_create(sheet);
	lv_obj_remove_style_all(viewport);
	lv_obj_set_size(viewport, screen_w, area_h);
	lv_obj_set_pos(viewport, 0, viewport_y);
	lv_obj_set_scrollable(viewport, false);
	lv_obj_set_clickable(viewport, true);
	lv_obj_add_event_cb(viewport, row_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(viewport, row_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(viewport, row_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(viewport, row_cb, LV_EVENT_PRESS_LOST, NULL);

	// Images are not clickable, so a press on a cover reaches the viewport.
	for (int i = 0; i < CF_SLOTS; i++) {
		view[i].img = lv_image_create(viewport);
		lv_obj_set_clickable(view[i].img, false);
		lv_obj_set_hidden(view[i].img, true);
	}

	int label_y = viewport_y + cover_y + out_h + 8;
	title_label = make_label(&font_ui_24, &theme_style_dark_text);
	lv_obj_set_y(title_label, label_y);
	sub_label = make_label(&font_ui_18, &theme_style_dark_text_dim);
	lv_obj_set_y(sub_label, label_y + title_h);
	info_label = make_label(&font_ui_18, &theme_style_dark_text_dim);
	lv_obj_set_y(info_label, label_y + title_h + lv_font_get_line_height(&font_ui_18) + 4);

	empty_label = lv_label_create(sheet);
	lv_label_set_long_mode(empty_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(empty_label, cfg->screen_width - 2 * cfg->padding);
	lv_obj_set_style_text_align(empty_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(empty_label, &theme_style_dark_text_dim, 0);
	lv_label_set_text(empty_label, tr("library_empty_note"));
	lv_obj_align(empty_label, LV_ALIGN_CENTER, 0, 0);
	lv_obj_set_hidden(empty_label, true);

	az_build(AZ_H);

	// The back of the cover. Built once and kept hidden: it is the same card
	// every time, only its contents change.
	back_veil = lv_obj_create(sheet);
	lv_obj_remove_style_all(back_veil);
	lv_obj_set_size(back_veil, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(back_veil, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(back_veil, LV_OPA_60, 0);
	lv_obj_set_scrollable(back_veil, false);
	lv_obj_set_clickable(back_veil, true);
	lv_obj_set_hidden(back_veil, true);
	lv_obj_add_event_cb(back_veil, back_veil_clicked_cb, LV_EVENT_CLICKED, NULL);

	// The card lives in a window that starts under the status bar, so a card
	// lifted for the long-press menu passes behind the bar instead of over it,
	// fading out on its way (back_fade, up only while it is lifted).
	lv_obj_update_layout(sheet);
	back_clip = lv_obj_create(back_veil);
	lv_obj_remove_style_all(back_clip);
	lv_obj_set_size(back_clip, lv_pct(100), lv_obj_get_height(sheet) - top_bar_h);
	lv_obj_set_pos(back_clip, 0, top_bar_h);
	lv_obj_set_scrollable(back_clip, false);
	lv_obj_set_clickable(back_clip, false); // a tap beside the card is still the veil's

	back_card = lv_obj_create(back_clip);
	lv_obj_add_style(back_card, &theme_style_dark_card, 0);
	lv_obj_set_size(back_card, CF_BACK_W, CF_BACK_H_MIN);
	lv_obj_set_style_radius(back_card, CF_BACK_RADIUS, 0);
	// theme_style_card sets three colours and nothing else, so what LVGL's own
	// default put on the object is still there until it is taken off by hand.
	lv_obj_set_style_border_width(back_card, 0, 0);
	lv_obj_set_style_outline_width(back_card, 0, 0);
	lv_obj_set_style_shadow_width(back_card, 0, 0);
	lv_obj_set_style_pad_all(back_card, 0, 0);
	lv_obj_align(back_card, LV_ALIGN_CENTER, 0, -top_bar_h / 2); // centred on the screen, not the window
	lv_obj_set_scrollable(back_card, false);
	// A tap on the card is not a tap on the veil.
	lv_obj_set_event_bubble(back_card, false);
	lv_obj_set_clickable(back_card, true);

	back_fade = lv_obj_create(back_clip);
	lv_obj_remove_style_all(back_fade);
	lv_obj_set_size(back_fade, lv_pct(100), CF_LIFT_FADE_H);
	lv_obj_set_pos(back_fade, 0, 0);
	lv_obj_set_style_bg_color(back_fade, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_color(back_fade, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_dir(back_fade, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(back_fade, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_main_opa(back_fade, LV_OPA_60, 0); // the veil's own dark at the bar
	lv_obj_set_style_bg_grad_opa(back_fade, LV_OPA_TRANSP, 0);
	lv_obj_set_clickable(back_fade, false);
	lv_obj_set_hidden(back_fade, true);

	// What is printed on the back, at a width that never changes: the card
	// narrows over it and clips it, which is what turning looks like.
	back_body = lv_obj_create(back_card);
	lv_obj_remove_style_all(back_body);
	lv_obj_set_width(back_body, CF_BACK_BODY_W);
	lv_obj_set_height(back_body, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(back_body, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(back_body, 0, 0);
	lv_obj_align(back_body, LV_ALIGN_CENTER, 0, 0);
	lv_obj_set_scrollable(back_body, false);
	lv_obj_set_event_bubble(back_body, true);

	back_title = lv_label_create(back_body);
	lv_label_set_long_mode(back_title, LV_LABEL_LONG_DOT);
	lv_obj_set_width(back_title, lv_pct(100));
	lv_obj_add_style(back_title, &theme_style_dark_text, 0);
	lv_obj_set_style_text_font(back_title, &font_ui_24_bold, 0);

	back_sub = lv_label_create(back_body);
	lv_label_set_long_mode(back_sub, LV_LABEL_LONG_DOT);
	lv_obj_set_width(back_sub, lv_pct(100));
	lv_obj_add_style(back_sub, &theme_style_dark_text_dim, 0);
	lv_obj_set_style_text_font(back_sub, &font_ui_18, 0);
	lv_obj_set_style_pad_top(back_sub, 2, 0);
	lv_obj_set_style_pad_bottom(back_sub, 12, 0);

	back_list = lv_obj_create(back_body);
	lv_obj_remove_style_all(back_list);
	lv_obj_set_width(back_list, lv_pct(100));
	lv_obj_set_height(back_list, LV_SIZE_CONTENT);
	// Short records make a short card; long ones stop here and scroll.
	lv_obj_set_style_max_height(back_list, CF_BACK_LIST_MAX, 0);
	lv_obj_set_flex_flow(back_list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(back_list, 0, 0);
	lv_obj_set_scroll_dir(back_list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(back_list, LV_SCROLLBAR_MODE_OFF);

	pump_timer = lv_timer_create(pump_cb, CF_PUMP_MS, NULL);
	lv_timer_pause(pump_timer);

	theme_register_refresh(refresh_theme);

	coverloader_start();
}
