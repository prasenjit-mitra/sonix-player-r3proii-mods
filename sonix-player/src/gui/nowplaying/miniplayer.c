// The mini player -- see miniplayer.h.
#include "src/gui/nowplaying/miniplayer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/coverflow.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/scrolltext.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/system/bluetooth/btreceiver.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/library/metadata.h"
#include "src/system/playback/device_state.h"

#define BAR_H_MIN 64 // the bar, at the least: as tall as its two lines need with large text
static int32_t bar_h = BAR_H_MIN;
#define BAR_H bar_h
#define BAR_SIDE 10	  // ... in from the screen's sides
#define BAR_BOTTOM 12 // ... and up from its foot
#define BAR_RADIUS 14
#define COVER_PX 48 // the cover on it
#define COVER_RADIUS 8
#define BUTTON_PX 52				  // play or pause, and next: as large as a finger needs
#define ROOM (BAR_H + BAR_BOTTOM + 8) // what a page's list gets at its end while the bar is up
#define POLL_MS 250
#define SHOW_MS 200
#define HIDE_MS 120
#define SHOW_RISE 16 // the bar comes up this far as it fades in

static gui_config_t *g_cfg;
static lv_obj_t *bar;
static lv_obj_t *cover_img;
static lv_obj_t *title_label;
static lv_obj_t *artist_label;
static lv_obj_t *play_icon;
static bool shown;	 // up, or on its way up
static bool leaving; // on its way down after a tap: not to come straight back

static uint8_t *cover_buf;
static lv_image_dsc_t cover_dsc;
static uint64_t cover_id;
static bool cover_ok;
static char last_title[256], last_artist[256];
static int last_playing = -1;

// ---------------------------------------------------------------------------
// The pages' lists: room at their ends while the bar is up
//
// A style of its own, applied by a state, rather than a change to the lists'
// own padding: some lists set that themselves (the album list makes room for
// its delete button), and the two would overwrite each other. A style for a
// state outranks the list's own for the default state, and goes when the state
// does.
// ---------------------------------------------------------------------------

#define ROOM_STATE LV_STATE_USER_4
#define MAX_PADDED 48

static lv_style_t room_style;
#define MAX_STRIPS 64
static lv_obj_t *strips[MAX_STRIPS];	 // miniplayer_shorten_with()
static int32_t strip_height[MAX_STRIPS]; // ... each one's own, put back
static bool strip_short[MAX_STRIPS];

static void strip_deleted_cb(lv_event_t *e) {
	lv_obj_t *obj = lv_event_get_target(e);
	for (int i = 0; i < MAX_STRIPS; i++) {
		if (strips[i] == obj) {
			strips[i] = NULL;
			strip_short[i] = false;
		}
	}
}

void miniplayer_shorten_with(lv_obj_t *obj) {
	for (int i = 0; i < MAX_STRIPS; i++) {
		if (!strips[i]) {
			strips[i] = obj;
			lv_obj_add_event_cb(obj, strip_deleted_cb, LV_EVENT_DELETE, NULL);
			return;
		}
	}
	LV_LOG_WARN("miniplayer: no room to note another A-Z strip");
}

static int strip_index(lv_obj_t *obj) {
	for (int i = 0; i < MAX_STRIPS; i++) {
		if (strips[i] == obj) {
			return i;
		}
	}
	return -1;
}

// A strip is sized once, when it is made: its height is set straight, and put
// back the same way. (A style for a state would not do: a hidden strip is not
// measured again when it changes, and the strip is hidden until the list moves.)
static void shorten(int i, bool on) {
	if (on == strip_short[i] || !strips[i]) {
		return;
	}
	if (on) {
		strip_height[i] = lv_obj_get_style_height(strips[i], 0);
		lv_obj_set_height(strips[i], strip_height[i] - ROOM);
	} else {
		lv_obj_set_height(strips[i], strip_height[i]);
	}
	strip_short[i] = on;
}
static lv_obj_t *padded[MAX_PADDED];

static void padded_deleted_cb(lv_event_t *e) {
	lv_obj_t *obj = lv_event_get_target(e);
	for (int i = 0; i < MAX_PADDED; i++) {
		if (padded[i] == obj) {
			padded[i] = NULL;
		}
	}
}

static void shorten(int i, bool on);

static void unpad_all(void) {
	for (int i = 0; i < MAX_STRIPS; i++) {
		shorten(i, false);
	}
	for (int i = 0; i < MAX_PADDED; i++) {
		if (padded[i]) {
			lv_obj_remove_state(padded[i], ROOM_STATE);
			lv_obj_remove_event_cb(padded[i], padded_deleted_cb);
			padded[i] = NULL;
		}
	}
}

static void pad_one(lv_obj_t *obj) {
	for (int i = 0; i < MAX_PADDED; i++) {
		if (padded[i] == obj) {
			return;
		}
	}
	for (int i = 0; i < MAX_PADDED; i++) {
		if (!padded[i]) {
			padded[i] = obj;
			lv_obj_add_style(obj, &room_style, ROOM_STATE); // once per object: LVGL keeps a list
			lv_obj_add_state(obj, ROOM_STATE);
			lv_obj_add_event_cb(obj, padded_deleted_cb, LV_EVENT_DELETE, NULL);
			return;
		}
	}
}

// Every list on `obj` that scrolls up and down and runs to the screen's foot:
// what the bar would otherwise sit over the end of.
static void pad_lists(lv_obj_t *obj, int depth) {
	if (!obj || depth > 6) {
		return;
	}
	int strip = depth > 0 ? strip_index(obj) : -1;
	if (strip >= 0) { // hidden or not: it shows as the list moves, already short
		shorten(strip, true);
		return;
	}
	if (lv_obj_is_hidden(obj)) {
		return;
	}
	if (depth > 0 && lv_obj_is_scrollable(obj) && (lv_obj_get_scroll_dir(obj) & LV_DIR_VER)) {
		lv_area_t a;
		lv_obj_get_coords(obj, &a);
		if (a.y2 >= (int32_t)g_cfg->screen_height - 8 && lv_area_get_height(&a) > 120) {
			pad_one(obj);
		}
	}
	uint32_t n = lv_obj_get_child_count(obj);
	for (uint32_t i = 0; i < n; i++) {
		pad_lists(lv_obj_get_child(obj, (int32_t)i), depth + 1);
	}
}

// ---------------------------------------------------------------------------
// What the bar shows
// ---------------------------------------------------------------------------

// The player's cover with its corners already round: RGB565 and an alpha
// plane, so the bar needs no clipping layer for it.
static void take_cover(void) {
	cover_image_t img;
	uint64_t id = 0;
	if (!player_cover_copy(COVER_PX, &img, &id)) {
		if (cover_ok) {
			lv_image_set_src(cover_img, &icon_music_note);
			cover_ok = false;
			cover_id = 0;
		}
		return;
	}
	int s = COVER_PX;
	if (id == cover_id && cover_ok) {
		cover_free(&img);
		return;
	}
	if ((int)img.dsc.header.w != s || (int)img.dsc.header.h != s) {
		cover_free(&img);
		return;
	}
	if (!cover_buf) {
		cover_buf = malloc((size_t)s * s * 3);
		if (!cover_buf) {
			cover_free(&img);
			return;
		}
	}
	int stride = img.dsc.header.stride ? (int)img.dsc.header.stride : s * 2;
	for (int y = 0; y < s; y++) {
		memcpy(cover_buf + (size_t)y * s * 2, img.pixels + (size_t)y * stride, (size_t)s * 2);
	}
	cover_free(&img);
	uint8_t *alpha = cover_buf + (size_t)s * s * 2;
	memset(alpha, 0xFF, (size_t)s * s);
	const float r = COVER_RADIUS;
	for (int y = 0; y < COVER_RADIUS; y++) {
		for (int x = 0; x < COVER_RADIUS; x++) {
			float dx = r - (float)x - 0.5f, dy = r - (float)y - 0.5f;
			float cov = r - sqrtf(dx * dx + dy * dy) + 0.5f;
			uint8_t a = cov <= 0 ? 0 : cov >= 1 ? 255 : (uint8_t)(cov * 255);
			alpha[y * s + x] = a;
			alpha[y * s + (s - 1 - x)] = a;
			alpha[(s - 1 - y) * s + x] = a;
			alpha[(s - 1 - y) * s + (s - 1 - x)] = a;
		}
	}
	memset(&cover_dsc, 0, sizeof(cover_dsc));
	cover_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	cover_dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
	cover_dsc.header.w = (uint32_t)s;
	cover_dsc.header.h = (uint32_t)s;
	cover_dsc.header.stride = (uint32_t)s * 2;
	cover_dsc.data = cover_buf;
	cover_dsc.data_size = (uint32_t)s * s * 3;
	lv_image_cache_drop(&cover_dsc);
	lv_image_set_src(cover_img, &cover_dsc);
	lv_obj_invalidate(cover_img);
	cover_id = id;
	cover_ok = true;
}

// Title, artist, play or pause and the cover, for whatever is loaded: a file
// from the card, a streamed or downloaded track, a podcast, a book, a station.
static void refresh(const device_state_t *state) {
	const char *title, *artist;
	if (state->live) {
		title = state->metadata.title[0] ? state->metadata.title : tr("quickpanel_no_track");
		artist = state->metadata.artist;
	} else {
		const char *slash = strrchr(state->current_file, '/');
		title = state->metadata.title[0] ? state->metadata.title : (slash ? slash + 1 : state->current_file);
		artist = metadata_shown_artist(&state->metadata);
	}
	if (!artist) {
		artist = "";
	}
	if (strcmp(title, last_title) != 0) {
		lv_snprintf(last_title, sizeof(last_title), "%s", title);
		scrolltext_set(title_label, title);
	}
	if (strcmp(artist, last_artist) != 0) {
		lv_snprintf(last_artist, sizeof(last_artist), "%s", artist);
		scrolltext_set(artist_label, artist);
	}
	int playing = state->status == AUDIO_STATUS_PLAYING;
	if (playing != last_playing) {
		last_playing = playing;
		lv_image_set_src(play_icon, playing ? &icon_pause : &icon_play);
	}
	take_cover();
}

// ---------------------------------------------------------------------------
// Up and down
// ---------------------------------------------------------------------------

// Whether the bar belongs on the screen now.
// Whether the page has something of its own where the bar would sit that no
// scrolling can move out of its way: a button, a switch, a slider, a field,
// a line of text, fixed to the foot of the page (an Apply under a list of
// lyrics, a page's own play bar). A list reaching the foot is not such a
// thing -- it is given room at its end (pad_lists) and scrolls clear -- so
// nothing inside one is looked at, which also keeps the walk short.
static bool list_gets_room(lv_obj_t *obj) {
	if (!lv_obj_is_scrollable(obj) || !(lv_obj_get_scroll_dir(obj) & LV_DIR_VER)) {
		return false;
	}
	lv_area_t a;
	lv_obj_get_coords(obj, &a);
	return a.y2 >= (int32_t)g_cfg->screen_height - 8 && lv_area_get_height(&a) > 120;
}

static bool blocked_walk(lv_obj_t *obj, const lv_area_t *zone, int depth) {
	if (!obj || depth > 8 || lv_obj_is_hidden(obj)) {
		return false;
	}
	if (depth > 0 && (list_gets_room(obj) || strip_index(obj) >= 0)) {
		return false; // scrolls clear, or is made short for the bar
	}
	lv_area_t a;
	lv_obj_get_coords(obj, &a);
	bool overlaps = a.x1 <= zone->x2 && a.x2 >= zone->x1 && a.y1 <= zone->y2 && a.y2 >= zone->y1;
	if (!overlaps) {
		// Nothing of it there, and a child outside its parent is not drawn.
		return false;
	}
	// A control, or words: something that would be covered. A container as
	// tall as half the screen is a page's frame, not a control at its foot.
	bool control = lv_obj_is_clickable(obj) && lv_area_get_height(&a) < (int32_t)g_cfg->screen_height / 2;
	bool words = lv_obj_check_type(obj, &lv_label_class) && lv_label_get_text(obj)[0];
	if (depth > 0 && (control || words)) {
		return true;
	}
	uint32_t n = lv_obj_get_child_count(obj);
	for (uint32_t i = 0; i < n; i++) {
		if (blocked_walk(lv_obj_get_child(obj, (int32_t)i), zone, depth + 1)) {
			return true;
		}
	}
	return false;
}

static bool page_blocks_bar(lv_obj_t *screen) {
	lv_area_t zone = {BAR_SIDE, (int32_t)g_cfg->screen_height - BAR_BOTTOM - BAR_H, (int32_t)g_cfg->screen_width - BAR_SIDE - 1,
					  (int32_t)g_cfg->screen_height - BAR_BOTTOM - 1};
	return blocked_walk(screen, &zone, 0);
}

static bool wanted(const device_state_t *state) {
	if (!state->live && !state->current_file[0]) {
		return false; // nothing loaded
	}
	if (player_sheet_is_open()) {
		return false;
	}
	lv_obj_t *screen = lv_screen_active();
	if (screen == main_menu_screen || coverflow_is_open()) {
		return false; // the dock, the slider
	}
	if (btreceiver_is_active() || back_btn_is_forced_hidden() || topbar_is_hidden()) {
		return false; // the sound is somebody else's; a page has taken the whole screen
	}
	if (keyboard_visible_on(screen) || screensaver_is_visible()) {
		return false;
	}
	if (page_blocks_bar(screen)) {
		return false; // the page has its own things at its foot
	}
	return true;
}

static void anim_rise_cb(void *obj, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t *)obj, v, 0); }

static void anim_opa_cb(void *obj, int32_t v) { lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0); }

static void hidden_cb(lv_anim_t *a) {
	(void)a;
	if (!shown) {
		lv_obj_set_hidden(bar, true);
	}
	leaving = false;
}

static void show(void) {
	if (shown) {
		return;
	}
	shown = true;
	lv_anim_delete(bar, anim_opa_cb);
	lv_anim_delete(bar, anim_rise_cb);
	lv_obj_set_hidden(bar, false); // left where it was made: under the control centre and the menus
	int32_t from_opa = lv_obj_get_style_opa(bar, 0);
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, bar);
	lv_anim_set_duration(&a, SHOW_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_exec_cb(&a, anim_opa_cb);
	lv_anim_set_values(&a, from_opa, LV_OPA_COVER);
	lv_anim_start(&a);
	// Coming up out of nowhere it rises a little; where the player has just
	// come down to it, it is already in place.
	lv_anim_set_exec_cb(&a, anim_rise_cb);
	lv_anim_set_values(&a, player_sheet_moving() ? 0 : SHOW_RISE, 0);
	lv_anim_start(&a);
}

static void hide(bool animate) {
	if (!shown) {
		return;
	}
	shown = false;
	unpad_all();
	lv_anim_delete(bar, anim_opa_cb);
	lv_anim_delete(bar, anim_rise_cb);
	if (!animate) {
		lv_obj_set_style_opa(bar, LV_OPA_TRANSP, 0);
		lv_obj_set_hidden(bar, true);
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, bar);
	lv_anim_set_duration(&a, HIDE_MS);
	lv_anim_set_exec_cb(&a, anim_opa_cb);
	lv_anim_set_values(&a, lv_obj_get_style_opa(bar, 0), LV_OPA_TRANSP);
	lv_anim_set_completed_cb(&a, hidden_cb);
	lv_anim_start(&a);
}

void miniplayer_sync(void) {
	if (!bar) {
		return;
	}
	device_state_t state;
	device_state_get(&state);
	if (!leaving && wanted(&state)) {
		refresh(&state);
		show();
		pad_lists(lv_screen_active(), 0); // a page opened since, or a list built since
	} else {
		hide(!player_sheet_is_open());
	}
}

int miniplayer_dock_top(void) { return (int)g_cfg->screen_height - BAR_BOTTOM - BAR_H; }

int miniplayer_top(void) { return shown ? (int)g_cfg->screen_height - BAR_BOTTOM - BAR_H : (int)g_cfg->screen_height; }

static void poll_cb(lv_timer_t *t) {
	(void)t;
	miniplayer_sync();
}

// ---------------------------------------------------------------------------
// Presses
// ---------------------------------------------------------------------------

static void open_cb(lv_event_t *e) {
	if (lv_event_get_target(e) != bar || !shown) {
		return;
	}
	leaving = true;
	hide(true);
	player_sheet_expand();
}

static void play_cb(lv_event_t *e) {
	(void)e;
	player_key_play_pause();
}

static void next_cb(lv_event_t *e) {
	(void)e;
	player_screen_next();
}

static lv_obj_t *bar_button(const lv_image_dsc_t *glyph, lv_event_cb_t cb, lv_obj_t **icon_out) {
	lv_obj_t *b = lv_obj_create(bar);
	lv_obj_remove_style_all(b);
	lv_obj_set_size(b, BUTTON_PX, BUTTON_PX);
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b, theme()->text_primary, 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
	lv_obj_set_style_bg_opa(b, 40, LV_STATE_PRESSED);
	lv_obj_set_scrollable(b, false);
	lv_obj_add_event_cb(b, cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_t *icon = lv_image_create(b);
	lv_image_set_src(icon, glyph);
	lv_obj_add_style(icon, &theme_style_icon, 0);
	lv_image_set_scale(icon, 256 * 28 / 40); // the 40 px glyphs at 28
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (icon_out) {
		*icon_out = icon;
	}
	return b;
}

static void theme_refresh(void) {
	if (!bar) {
		return;
	}
	lv_obj_set_style_bg_color(bar, theme()->surface, 0);
	lv_obj_set_style_text_color(title_label, theme()->text_primary, 0);
	lv_obj_set_style_text_color(artist_label, theme()->text_secondary, 0);
}

// The bar's height and its two lines, for the text size in force: the title
// over the artist, the pair centred, the bar as tall as they need and never
// less than BAR_H_MIN. Again on every change of size (fonts_register_change),
// with the room the pages give it.
static void bar_fit(void) {
	int32_t title_h = lv_font_get_line_height(&font_ui_20_bold);
	int32_t artist_h = lv_font_get_line_height(&font_ui_18);
	int32_t need = title_h + artist_h - 4 + 10; // the lines' own leading overlaps a little; 5 above and below
	bool was_shown = shown;
	if (was_shown) {
		unpad_all(); // given back with the old height, taken again with the new
	}
	bar_h = need > BAR_H_MIN ? need : BAR_H_MIN;
	lv_style_set_pad_bottom(&room_style, ROOM);
	lv_obj_set_height(bar, BAR_H);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -BAR_BOTTOM);
	int32_t w = lv_obj_get_width(bar);
	int pad = (BAR_H_MIN - COVER_PX) / 2;
	int text_x = pad + COVER_PX + 12;
	int text_w = (int)w - text_x - 4 - 2 * BUTTON_PX - 4;
	int32_t block = title_h + artist_h - 4;
	lv_obj_set_size(title_label, text_w, title_h);
	lv_obj_align(title_label, LV_ALIGN_LEFT_MID, text_x, -block / 2 + title_h / 2);
	lv_obj_set_size(artist_label, text_w, artist_h);
	lv_obj_align(artist_label, LV_ALIGN_LEFT_MID, text_x, block / 2 - artist_h / 2);
	if (was_shown) {
		pad_lists(lv_screen_active(), 0);
	}
}

void miniplayer_init(gui_config_t *cfg) {
	if (bar) {
		return;
	}
	g_cfg = cfg;
	lv_style_init(&room_style);
	lv_style_set_pad_bottom(&room_style, ROOM);

	int w = (int)cfg->screen_width - 2 * BAR_SIDE;
	bar = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(bar);
	lv_obj_set_size(bar, w, BAR_H);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -BAR_BOTTOM);
	lv_obj_set_style_radius(bar, BAR_RADIUS, 0);
	lv_obj_set_style_bg_color(bar, theme()->surface, 0);
	lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(bar, 24, 0);
	lv_obj_set_style_shadow_color(bar, lv_color_black(), 0);
	lv_obj_set_style_shadow_opa(bar, LV_OPA_40, 0);
	lv_obj_set_style_opa(bar, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollable(bar, false);
	lv_obj_set_clickable(bar, true);
	lv_obj_add_event_cb(bar, open_cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_set_hidden(bar, true);

	int pad = (BAR_H_MIN - COVER_PX) / 2;
	cover_img = lv_image_create(bar);
	lv_image_set_src(cover_img, &icon_music_note);
	lv_obj_set_size(cover_img, COVER_PX, COVER_PX);
	lv_image_set_inner_align(cover_img, LV_IMAGE_ALIGN_CENTER);
	lv_obj_align(cover_img, LV_ALIGN_LEFT_MID, pad, 0);
	lv_obj_set_clickable(cover_img, false);

	lv_obj_t *next = bar_button(&icon_skip_forward, next_cb, NULL);
	lv_obj_align(next, LV_ALIGN_RIGHT_MID, -4, 0);
	lv_obj_t *play = bar_button(&icon_play, play_cb, &play_icon);
	lv_obj_align(play, LV_ALIGN_RIGHT_MID, -4 - BUTTON_PX, 0);

	title_label = lv_label_create(bar);
	lv_obj_set_style_text_font(title_label, &font_ui_20_bold, 0);
	lv_obj_set_clickable(title_label, false);
	scrolltext_apply(title_label);

	artist_label = lv_label_create(bar);
	lv_obj_set_style_text_font(artist_label, &font_ui_18, 0);
	lv_obj_set_clickable(artist_label, false);
	scrolltext_apply(artist_label);
	bar_fit();
	fonts_register_change(bar_fit);
	theme_refresh();
	theme_register_refresh(theme_refresh);

	power_pause_in_standby(lv_timer_create(poll_cb, POLL_MS, NULL)); // nobody to see it
}
