#include "springboard.h"
#include "src/gui/shell/scrolltext.h"

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/lvgl.h"
#include "lvgl/src/indev/lv_indev_scroll.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/metronomepage.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/ebook/ebookpage.h"
#include "src/gui/flappybird/flappybird.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/gearboy/gearboypage.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/library/filespage.h"
#include "src/gui/library/music.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/musicsettings.h"
#include "src/gui/settings/settings.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/gui/streaming/navidromepage.h"
#include "src/gui/streaming/podcastpage.h"
#include "src/gui/streaming/qobuzpage.h"
#include "src/gui/streaming/radiopage.h"
#include "src/gui/streaming/tidalpage.h"
#include "src/gui/wireless/airplay.h"
#include "src/gui/wireless/dlna.h"
#include "src/gui/wireless/sonixlink.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/wireless/wifitransfer.h"
#include "src/system/audio/audio.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/library/metadata.h"
#include "src/system/playback/device_state.h"
#include "src/system/streaming/radio.h"

// ---------------------------------------------------------------------------
// Smoothness, which is the point of most of what follows
//
// The X1600E draws everything in software into an RGB565 framebuffer, so the
// rule is: nothing is scaled, blurred or clipped while a page moves.
//   - The icons are 96 px copies made at build time (icon_sb_*), drawn 1:1.
//   - The gradient wallpapers are LVGL's own vertical gradient: one colour per
//     row, the cheapest fill there is. The cover wallpaper is made once per
//     cover, at the screen's size, and then only copied.
//   - The widget's cover is copied once per track into a picture with its
//     corners already rounded (RGB565 + alpha), so no corner clipping layer.
//   - Nothing on the page has a shadow, an opacity layer or a transform. The
//     only transform is the jiggle (an image rotation, a few degrees), and only
//     on the icons that are on screen while editing.
//   - The poll that keeps the widget current compares a few strings four times
//     a second and redraws only what changed; it does nothing off this page.
// ---------------------------------------------------------------------------

#define COLS 4
#define ROWS 4
#define MAX_PAGES 6
#define PAGE_CAP (COLS * ROWS)
#define DOCK_CAP 4
#define FOLDER_CAP 12
#define FOLDER_COLS 3
#define FOLDER_MINIS 9
#define ICON_PX 96
#define ICON_RADIUS 26 // the folder's tile, matching the icons' rounded squares
#define MINI_PX 22
#define MINI_GAP 6 // between the folder's little icons; with 22 px ones, 9 px of margin round them
#define FOLDER_OPA 110
#define LABEL_GAP 4
#define LABEL_LINE_SPACE (-1) // the two lines of a long caption a little closer
#define LABEL_PAD 3			  // under the second line, so no descender is ever cut
#define LABEL_FONT font_ui_14
#define EDIT_BTN_H 30 // + and Done, in the status bar's strip while editing:
#define EDIT_BTN_Y 3  // above the badges, which start 34 px down
#define EDIT_ADD_W 52
#define EDIT_BTN_GAP 8
#define BADGE_PX 30			  // the "remove" badge on an icon while editing
#define CELL_OVERFLOW 14	  // how far past its cell an icon's badge or caption may draw
#define SIDE 8 // the cells' margin; the icons sit (cell_w - ICON_PX) / 2 further in
#define FOLDER_CODE 1000
#define WIDGET_CODE 2000 // the now-playing widget, moved like an icon (two rows high)
#define NO_CODE (-1)

#define WIDGET_RADIUS 28
#define COVER_RADIUS 16
#define WALL_SRC 24		 // the cover is blurred from a copy this small
#define POLL_MS 250
#define JIGGLE_MS 40
#define JIGGLE_PERIOD_MS 300
#define JIGGLE_DECI_DEG 20 // two degrees either way
#define MOVE_MS 200
#define SETTLE_MS 120	   // a slot must stay under the finger this long to take the icon
#define EDGE_PX 26
#define EDGE_HOLD_MS 550
#define FOLDER_HOVER_PX 34
#define DRAG_START_PX 10
#define SCROLL_THROW_PCT 7 // main.c's lv_indev_set_scroll_throw() value

// ---------------------------------------------------------------------------
// The apps
// ---------------------------------------------------------------------------

typedef struct {
	const char *id;	 // its name in the config: short, never translated
	const char *tag; // translation tag of its caption
	const lv_image_dsc_t *icon;
	const lv_image_dsc_t *mini;
	lv_obj_t **target; // a screen to open, or
	void (*action)(void);
} sb_app_t;

static void open_all(void) { music_tile_open(MUSIC_TILE_ALL); }
static void open_albums(void) { music_tile_open(MUSIC_TILE_ALBUMS); }
static void open_artists(void) { music_tile_open(MUSIC_TILE_ARTISTS); }
static void open_album_artists(void) { music_tile_open(MUSIC_TILE_ALBUM_ARTISTS); }
static void open_genres(void) { music_tile_open(MUSIC_TILE_GENRES); }
static void open_years(void) { music_tile_open(MUSIC_TILE_YEARS); }
static void open_favourites(void) { music_tile_open(MUSIC_TILE_FAVOURITES); }
static void open_most_played(void) { music_tile_open(MUSIC_TILE_MOST_PLAYED); }
static void open_playlists(void) { music_tile_open(MUSIC_TILE_PLAYLISTS); }
static void open_browse(void) { music_tile_open(MUSIC_TILE_BROWSE); }
static void open_coverflow(void) { music_tile_open(MUSIC_TILE_COVERFLOW); }
static void open_smart(void) { music_tile_open(MUSIC_TILE_SMART); }

// The player, as the widget opens it; with nothing loaded there is none to show.
static void open_now_playing(void) {
	device_state_t state;
	device_state_get(&state);
	if (!state.live && !state.current_file[0]) {
		gui_notify_popup(tr("quickpanel_no_track"));
		return;
	}
	if (!player_sheet_is_open()) {
		player_refresh_now_playing();
		switch_screen(player_screen);
	}
}

static const sb_app_t APPS[] = {
	// The player itself.
	{"np", "springboard_now_playing", &icon_sb_now_playing, &icon_sbm_now_playing, NULL, open_now_playing},
	{"mus", "music", &icon_sb_music, &icon_sbm_music, &music_screen, NULL},
	// The Music page's settings, under the Music tile with Settings' gear on it.
	{"mset", "springboard_music_settings", &icon_sb_music_settings, &icon_sbm_music_settings,
	 &musicsettings_screen, NULL},
	{"all", "music_all_tracks", &icon_sb_all, &icon_sbm_all, NULL, open_all},
	{"alb", "albums", &icon_sb_album, &icon_sbm_album, NULL, open_albums},
	{"art", "artists", &icon_sb_artist, &icon_sbm_artist, NULL, open_artists},
	{"aart", "music_album_artists", &icon_sb_album_artist, &icon_sbm_album_artist, NULL, open_album_artists},
	{"gen", "music_genres", &icon_sb_genre, &icon_sbm_genre, NULL, open_genres},
	{"yr", "music_year", &icon_sb_year, &icon_sbm_year, NULL, open_years},
	{"fav", "favourites", &icon_sb_favourites, &icon_sbm_favourites, NULL, open_favourites},
	{"mp", "music_most_played", &icon_sb_most_played, &icon_sbm_most_played, NULL, open_most_played},
	{"pl", "playlists", &icon_sb_playlist, &icon_sbm_playlist, NULL, open_playlists},
	{"brw", "music_browse", &icon_sb_explorer, &icon_sbm_explorer, NULL, open_browse},
	{"cf", "cover_flow", &icon_sb_coverflow, &icon_sbm_coverflow, NULL, open_coverflow},
	{"sm", "smart_playlists", &icon_sb_smart, &icon_sbm_smart, NULL, open_smart},
	{"tid", "tidal", &icon_sb_tidal, &icon_sbm_tidal, &tidal_screen, NULL},
	{"qob", "qobuz", &icon_sb_qobuz, &icon_sbm_qobuz, &qobuz_screen, NULL},
	{"rad", "radio", &icon_sb_radio, &icon_sbm_radio, &radiopage_screen, NULL},
	{"pod", "podcasts", &icon_sb_podcast, &icon_sbm_podcast, &podcast_screen, NULL},
	{"nav", "navidrome", &icon_sb_navidrome, &icon_sbm_navidrome, &navidrome_screen, NULL},
	{"abk", "audiobooks", &icon_sb_audiobooks, &icon_sbm_audiobooks, &audiobooks_screen, NULL},
	{"bk", "books", &icon_sb_books, &icon_sbm_books, NULL, ebookpage_open},
	{"fil", "file_explorer", &icon_sb_file_explorer, &icon_sbm_file_explorer, NULL, filespage_open},
	{"flp", "flappy_bird", &icon_sb_flappy_bird, &icon_sbm_flappy_bird, NULL, flappybird_open},
	{"met", "metronome", &icon_sb_metronome, &icon_sbm_metronome, &metronomepage_screen, NULL},
#if GB_CORE
	{"gb", "gearboy", &icon_sb_gearboy, &icon_sbm_gearboy, &gearboypage_screen, NULL},
#endif
	{"set", "settings", &icon_sb_settings, &icon_sbm_settings, &settings_screen, NULL},
	{"wifi", "wi_fi", &icon_sb_wifi_settings, &icon_sbm_wifi_settings, &wifisettings_screen, NULL},
	{"bt", "bluetooth", &icon_sb_bluetooth, &icon_sbm_bluetooth, &btsettings_screen, NULL},
	{"ap", "airplay", &icon_sb_airplay, &icon_sbm_airplay, &airplay_screen, NULL},
	{"xfer", "transfer", &icon_sb_wifi_transfer, &icon_sbm_wifi_transfer, &wifitransfer_screen, NULL},
	{"sxl", "sonixlink", &icon_sb_sonixlink, &icon_sbm_sonixlink, &sonixlink_screen, NULL},
	{"dlna", "dlna", &icon_sb_dlna, &icon_sbm_dlna, &dlna_screen, NULL},
	{"dac", "dac", &icon_sb_dac, &icon_sbm_dac, &dacpage_screen, NULL},
};
#define APP_COUNT ((int)(sizeof(APPS) / sizeof(APPS[0])))

#define FOLDER_ID "@c"
#define FOLDER_TAG "springboard_connections"

// Where a first start puts everything: a few icons, as a phone has, and the
// rest of Music's parts kept off the pages (Music opens them all). Each can be
// put on the home with the + of editing, and any icon taken off with its badge.
// Apps a later build adds, which no saved arrangement mentions, join the end of
// the last page.
static const char *const DEFAULT_PAGES[] = {
	"cf,pod,tid,qob,wifi,bt,ap,xfer",
	"nav,rad,abk,fil,met,flp,gb,mset," FOLDER_ID,
};
static const char *const DEFAULT_DOCK = "mus,np,bk,set";
static const char *const DEFAULT_FOLDER = "sxl,dlna,dac";
static const char *const DEFAULT_HIDDEN = "all,alb,art,aart,gen,yr,fav,mp,pl,brw,sm";
// A saved arrangement from before this layout is set aside once for the new
// defaults ([ui] sb_ver).
#define LAYOUT_VERSION 2

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

static gui_config_t *cfg;
static lv_obj_t *menu_screen;
static bool active;

// The arrangement. An entry is an index into APPS, or FOLDER_CODE.
static int16_t pages[MAX_PAGES][PAGE_CAP];
static int page_n[MAX_PAGES];
static int n_pages;
static int16_t dock[DOCK_CAP];
static int dock_n;
static int16_t folder[FOLDER_CAP];
static int folder_n;
static int16_t hidden[sizeof(APPS) / sizeof(APPS[0])]; // on no page: put back with the + of editing
static int hidden_n;

// Geometry, worked out once from the screen.
static int W, H;
static int grid_y, grid_h, cell_w, cell_h, icon_y;
static int label_h; // two lines of the caption font: a long name wraps, never cut
static int dock_x, dock_y, dock_w, dock_h;
static int dots_y;

// The home's own ink: white over the wallpaper, and black on the paper of the
// e-ink look (theme_eink_mode()), where there is no wallpaper. Everything the
// home drew white -- captions, the widget, the dock, the dots -- is drawn
// with this, and swapped by sb_ink_refresh() when the look changes.
static lv_color_t sb_ink(void) { return theme_eink_mode() ? lv_color_black() : lv_color_white(); }
static lv_color_t sb_ink_was; // the ink the home was last drawn in
static void sb_ink_refresh(void);

// The home's frosted panels -- the widget, the dock, the folder, the edit
// buttons -- are white at a low opacity over the wallpaper. On the e-ink
// paper they are solid cards in the theme's card colour instead.
// Each is listed with its own opacity, to have it back when the look is off.
#define SB_PANELS 12
static struct {
	lv_obj_t *obj;
	lv_opa_t opa;
} sb_panels[SB_PANELS];

static void sb_panel_paint(lv_obj_t *obj, lv_opa_t opa) {
	if (theme_eink_mode()) {
		// A solid card in the theme's own card colour, as the Music tiles and
		// the list rows are on the paper: no border (the user, 2026-12-09, after
		// first an ink outline and then a grey one).
		lv_obj_set_style_bg_color(obj, theme()->surface, 0);
		lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	} else {
		lv_obj_set_style_bg_color(obj, lv_color_white(), 0);
		lv_obj_set_style_bg_opa(obj, opa, 0);
	}
	lv_obj_set_style_border_width(obj, 0, 0);
}

static void sb_panel_deleted_cb(lv_event_t *e) {
	lv_obj_t *obj = lv_event_get_target(e);
	for (int i = 0; i < SB_PANELS; i++) {
		if (sb_panels[i].obj == obj) {
			sb_panels[i].obj = NULL;
		}
	}
}

static void sb_panel(lv_obj_t *obj, lv_opa_t opa) {
	for (int i = 0; i < SB_PANELS; i++) {
		if (!sb_panels[i].obj) {
			sb_panels[i].obj = obj;
			sb_panels[i].opa = opa;
			lv_obj_add_event_cb(obj, sb_panel_deleted_cb, LV_EVENT_DELETE, NULL);
			break;
		}
	}
	sb_panel_paint(obj, opa);
}

static lv_obj_t *root;	   // the whole home, over the classic tiles
static lv_obj_t *wall_img; // the blurred cover, behind everything
static lv_obj_t *scroller; // the pages, side by side
static lv_obj_t *page_obj[MAX_PAGES];
static lv_obj_t *dots_box;
static lv_obj_t *dot[MAX_PAGES];
static lv_obj_t *dock_bg;
static lv_obj_t *holder; // hidden: where the folder's icons wait while it is shut
static lv_obj_t *done_btn;
static lv_obj_t *add_btn; // the + beside Done: icons that are on no page

static lv_obj_t *app_cell[sizeof(APPS) / sizeof(APPS[0])];
static lv_obj_t *folder_cell;
static lv_obj_t *folder_box;
static lv_obj_t *folder_mini[FOLDER_MINIS];
static lv_obj_t *w_box; // the widget
static int widget_x(void);

// Where the widget is: a page, and the first of the two rows it takes there
// ([ui] sb_widget = "page,row").
static int widget_page, widget_row;

static bool editing;
static lv_timer_t *jiggle_timer;
static uint32_t jiggle_t;
static int shown_page;

// ---------------------------------------------------------------------------
// The model
// ---------------------------------------------------------------------------

static int page_cap(int p) { return p == widget_page ? PAGE_CAP - 2 * COLS : PAGE_CAP; }

static bool widget_on_row(int p, int r) { return p == widget_page && (r == widget_row || r == widget_row + 1); }

// The `k`-th row of page `p` that icons can use, counting round the widget.
static int free_row(int p, int k) {
	for (int r = 0; r < ROWS; r++) {
		if (widget_on_row(p, r)) {
			continue;
		}
		if (k-- == 0) {
			return r;
		}
	}
	return ROWS - 1;
}

// The other way: which of the usable rows row `r` is.
static int free_row_index(int p, int r) {
	int k = 0;
	for (int q = 0; q < r; q++) {
		if (!widget_on_row(p, q)) {
			k++;
		}
	}
	return k;
}

// The three kinds of thing that move, numbered for the loops that visit them all.
static int16_t code_at(int c) {
	return c < APP_COUNT ? (int16_t)c : c == APP_COUNT ? FOLDER_CODE : WIDGET_CODE;
}
#define ALL_CODES (APP_COUNT + 2)

static lv_obj_t *cell_of(int16_t code) {
	if (code == FOLDER_CODE) {
		return folder_cell;
	}
	if (code == WIDGET_CODE) {
		return w_box;
	}
	return code >= 0 && code < APP_COUNT ? app_cell[code] : NULL;
}

static int16_t code_by_id(const char *id, size_t len) {
	if (len == strlen(FOLDER_ID) && strncmp(id, FOLDER_ID, len) == 0) {
		return FOLDER_CODE;
	}
	for (int i = 0; i < APP_COUNT; i++) {
		if (strlen(APPS[i].id) == len && strncmp(APPS[i].id, id, len) == 0) {
			return (int16_t)i;
		}
	}
	return NO_CODE;
}

static const char *id_of(int16_t code) { return code == FOLDER_CODE ? FOLDER_ID : APPS[code].id; }

typedef enum { LOC_NONE, LOC_PAGE, LOC_DOCK, LOC_FOLDER, LOC_HIDDEN } loc_t;

static loc_t model_find(int16_t code, int *page, int *idx) {
	for (int p = 0; p < n_pages; p++) {
		for (int i = 0; i < page_n[p]; i++) {
			if (pages[p][i] == code) {
				*page = p;
				*idx = i;
				return LOC_PAGE;
			}
		}
	}
	for (int i = 0; i < dock_n; i++) {
		if (dock[i] == code) {
			*page = -1;
			*idx = i;
			return LOC_DOCK;
		}
	}
	for (int i = 0; i < folder_n; i++) {
		if (folder[i] == code) {
			*page = -1;
			*idx = i;
			return LOC_FOLDER;
		}
	}
	for (int i = 0; i < hidden_n; i++) {
		if (hidden[i] == code) {
			*page = -1;
			*idx = i;
			return LOC_HIDDEN;
		}
	}
	return LOC_NONE;
}

static void arr_remove(int16_t *arr, int *n, int idx) {
	memmove(&arr[idx], &arr[idx + 1], (size_t)(*n - idx - 1) * sizeof(arr[0]));
	(*n)--;
}

static void arr_insert(int16_t *arr, int *n, int idx, int16_t code) {
	if (idx > *n) {
		idx = *n;
	}
	memmove(&arr[idx + 1], &arr[idx], (size_t)(*n - idx) * sizeof(arr[0]));
	arr[idx] = code;
	(*n)++;
}

static void model_remove(int16_t code) {
	int p, i;
	switch (model_find(code, &p, &i)) {
	case LOC_PAGE:
		arr_remove(pages[p], &page_n[p], i);
		break;
	case LOC_DOCK:
		arr_remove(dock, &dock_n, i);
		break;
	case LOC_FOLDER:
		arr_remove(folder, &folder_n, i);
		break;
	case LOC_HIDDEN:
		arr_remove(hidden, &hidden_n, i);
		break;
	default:
		break;
	}
}

static void pages_changed(void);

// Into page `p` at `idx`. A full page hands its last icon on to the start of
// the next one, and so on, as a phone does.
static bool page_insert(int p, int idx, int16_t code) {
	if (p >= MAX_PAGES) {
		return false;
	}
	if (p >= n_pages) {
		for (int q = n_pages; q <= p; q++) {
			page_n[q] = 0;
		}
		n_pages = p + 1;
		pages_changed();
	}
	int cap = page_cap(p);
	if (idx > page_n[p]) {
		idx = page_n[p];
	}
	if (page_n[p] < cap) {
		arr_insert(pages[p], &page_n[p], idx, code);
		return true;
	}
	if (idx >= cap) {
		return page_insert(p + 1, 0, code);
	}
	if (!page_insert(p + 1, 0, pages[p][cap - 1])) {
		return false;
	}
	page_n[p]--;
	arr_insert(pages[p], &page_n[p], idx, code);
	return true;
}

static void parse_list(const char *s, int16_t *out, int *n, int cap, bool *placed) {
	*n = 0;
	while (s && *s && *n < cap) {
		const char *end = strchr(s, ',');
		size_t len = end ? (size_t)(end - s) : strlen(s);
		int16_t code = code_by_id(s, len);
		if (code != NO_CODE) {
			int slot = code == FOLDER_CODE ? APP_COUNT : code;
			if (!placed[slot]) {
				placed[slot] = true;
				out[(*n)++] = code;
			}
		}
		s = end ? end + 1 : NULL;
	}
}

static void model_load(bool defaults) {
	bool placed[sizeof(APPS) / sizeof(APPS[0]) + 1] = {false};
	char key[16];

	// The widget first: it decides how many icons its page holds.
	widget_page = 0;
	widget_row = 0;
	if (!defaults) {
		int wp, wr;
		if (sscanf(config_get("ui", "sb_widget", ""), "%d,%d", &wp, &wr) == 2 && wp >= 0 && wp < MAX_PAGES && wr >= 0 &&
			wr <= ROWS - 2) {
			widget_page = wp;
			widget_row = wr;
		}
	}

	if (config_get_int("ui", "sb_ver", 0) != LAYOUT_VERSION) {
		defaults = true; // an arrangement from an earlier layout: the new one instead
		widget_page = 0;
		widget_row = 0;
	}
	int saved_pages = defaults ? 0 : (int)config_get_int("ui", "sb_pages", 0);
	if (saved_pages <= 0 || saved_pages > MAX_PAGES) {
		saved_pages = 0;
	}
	if (saved_pages) {
		n_pages = saved_pages;
		for (int p = 0; p < n_pages; p++) {
			lv_snprintf(key, sizeof(key), "sb_p%d", p);
			parse_list(config_get("ui", key, ""), pages[p], &page_n[p], page_cap(p), placed);
		}
		parse_list(config_get("ui", "sb_dock", ""), dock, &dock_n, DOCK_CAP, placed);
		parse_list(config_get("ui", "sb_folder", ""), folder, &folder_n, FOLDER_CAP, placed);
		parse_list(config_get("ui", "sb_hidden", ""), hidden, &hidden_n, APP_COUNT, placed);
	} else {
		n_pages = (int)(sizeof(DEFAULT_PAGES) / sizeof(DEFAULT_PAGES[0]));
		for (int p = 0; p < n_pages; p++) {
			parse_list(DEFAULT_PAGES[p], pages[p], &page_n[p], page_cap(p), placed);
		}
		parse_list(DEFAULT_DOCK, dock, &dock_n, DOCK_CAP, placed);
		parse_list(DEFAULT_FOLDER, folder, &folder_n, FOLDER_CAP, placed);
		parse_list(DEFAULT_HIDDEN, hidden, &hidden_n, APP_COUNT, placed);
	}
	if (widget_page >= n_pages) {
		widget_page = n_pages - 1;
	}
	// Whatever is not anywhere yet: a new build's app, or the folder.
	for (int i = 0; i <= APP_COUNT; i++) {
		if (!placed[i]) {
			page_insert(n_pages - 1, PAGE_CAP, i == APP_COUNT ? FOLDER_CODE : (int16_t)i);
		}
	}
}

static void write_list(const char *key, const int16_t *arr, int n) {
	char buf[128];
	size_t len = 0;
	buf[0] = '\0';
	for (int i = 0; i < n; i++) {
		const char *id = id_of(arr[i]);
		size_t need = strlen(id) + (i ? 1 : 0);
		if (len + need + 1 > sizeof(buf)) {
			break;
		}
		if (i) {
			buf[len++] = ',';
		}
		memcpy(buf + len, id, strlen(id));
		len += strlen(id);
		buf[len] = '\0';
	}
	config_set("ui", key, buf);
}

static void model_save(void) {
	char key[16];
	config_set_int("ui", "sb_pages", n_pages);
	for (int p = 0; p < MAX_PAGES; p++) {
		lv_snprintf(key, sizeof(key), "sb_p%d", p);
		write_list(key, pages[p], p < n_pages ? page_n[p] : 0);
	}
	write_list("sb_dock", dock, dock_n);
	write_list("sb_folder", folder, folder_n);
	write_list("sb_hidden", hidden, hidden_n);
	config_set_int("ui", "sb_ver", LAYOUT_VERSION);
	char w[16];
	lv_snprintf(w, sizeof(w), "%d,%d", widget_page, widget_row);
	config_set("ui", "sb_widget", w);
	config_save();
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

static void slot_pos(int p, int i, int *x, int *y) {
	int row = free_row(p, i / COLS);
	int col = i % COLS;
	*x = SIDE + col * cell_w;
	*y = row * cell_h;
}

static int dock_slot_w(void) { return dock_w / DOCK_CAP; }

static void dock_pos(int i, int n, int *x, int *y) {
	int sw = dock_slot_w();
	int start = dock_x + (dock_w - n * sw) / 2;
	*x = start + i * sw + (sw - cell_w) / 2;
	*y = dock_y + (dock_h - ICON_PX) / 2 - icon_y;
}

static int fo_panel_w(void) { return FOLDER_COLS * cell_w + 2 * 18; }

static void folder_pos(int i, int *x, int *y) {
	*x = 18 + (i % FOLDER_COLS) * cell_w;
	*y = 18 + (i / FOLDER_COLS) * cell_h;
}

static int current_page(void) {
	int x = scroller ? (int)lv_obj_get_scroll_x(scroller) : 0;
	int p = (x + W / 2) / W;
	if (p < 0) {
		p = 0;
	}
	if (p >= n_pages) {
		p = n_pages - 1;
	}
	return p;
}

// ---------------------------------------------------------------------------
// Moving icons about
// ---------------------------------------------------------------------------

static void anim_x_cb(void *o, int32_t v) { lv_obj_set_x(o, v); }
static void anim_y_cb(void *o, int32_t v) { lv_obj_set_y(o, v); }

static void move_to(lv_obj_t *o, int x, int y, bool animate) {
	lv_anim_delete(o, anim_x_cb);
	lv_anim_delete(o, anim_y_cb);
	int cx = (int)lv_obj_get_x(o);
	int cy = (int)lv_obj_get_y(o);
	if (!animate || (cx == x && cy == y)) {
		lv_obj_set_pos(o, x, y);
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, o);
	lv_anim_set_duration(&a, MOVE_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_exec_cb(&a, anim_x_cb);
	lv_anim_set_values(&a, cx, x);
	lv_anim_start(&a);
	lv_anim_set_exec_cb(&a, anim_y_cb);
	lv_anim_set_values(&a, cy, y);
	lv_anim_start(&a);
}

// Gives `o` to `parent`, keeping it where it is on the screen.
static void reparent_in_place(lv_obj_t *o, lv_obj_t *parent) {
	if (lv_obj_get_parent(o) == parent) {
		return;
	}
	lv_area_t a, pa;
	lv_obj_get_coords(o, &a);
	lv_obj_get_coords(parent, &pa);
	lv_anim_delete(o, anim_x_cb);
	lv_anim_delete(o, anim_y_cb);
	lv_obj_set_parent(o, parent);
	lv_obj_set_pos(o, a.x1 - pa.x1 + lv_obj_get_scroll_x(parent), a.y1 - pa.y1 + lv_obj_get_scroll_y(parent));
}

static void set_label_shown(int16_t code, bool shown) {
	lv_obj_t *cell = cell_of(code);
	if (cell && code != WIDGET_CODE) {
		lv_obj_set_hidden(lv_obj_get_child(cell, 1), !shown);
	}
}

static int16_t drag_code = NO_CODE; // the icon under the finger, left out of the layout
static lv_obj_t *fo_overlay, *fo_panel;

static void folder_preview_refresh(void);

// Into the hidden holder. Its place on screen is marked for redrawing first:
// LVGL invalidates an object only where it lands, and in a hidden parent that
// is nowhere, so the icon would stay painted where it was.
static void park(lv_obj_t *cell) {
	lv_obj_invalidate(cell);
	lv_obj_set_parent(cell, holder);
}

static void layout_all(bool animate) {
	lv_obj_update_layout(root);
	for (int p = 0; p < n_pages; p++) {
		for (int i = 0; i < page_n[p]; i++) {
			int16_t code = pages[p][i];
			if (code == drag_code) {
				continue;
			}
			lv_obj_t *cell = cell_of(code);
			bool moved = lv_obj_get_parent(cell) != page_obj[p];
			if (moved) {
				reparent_in_place(cell, page_obj[p]);
			}
			int x, y;
			slot_pos(p, i, &x, &y);
			move_to(cell, x, y, animate);
			set_label_shown(code, true);
		}
	}
	for (int i = 0; i < dock_n; i++) {
		if (dock[i] == drag_code) {
			continue;
		}
		lv_obj_t *cell = cell_of(dock[i]);
		reparent_in_place(cell, root);
		int x, y;
		dock_pos(i, dock_n, &x, &y);
		move_to(cell, x, y, animate);
		set_label_shown(dock[i], false);
	}
	for (int i = 0; i < folder_n; i++) {
		if (folder[i] == drag_code) {
			continue;
		}
		lv_obj_t *cell = cell_of(folder[i]);
		if (fo_panel) {
			reparent_in_place(cell, fo_panel);
			int x, y;
			folder_pos(i, &x, &y);
			move_to(cell, x, y, animate);
		} else {
			lv_anim_delete(cell, anim_x_cb);
			lv_anim_delete(cell, anim_y_cb);
			park(cell);
		}
		set_label_shown(folder[i], true);
	}
	for (int i = 0; i < hidden_n; i++) {
		lv_obj_t *cell = cell_of(hidden[i]);
		lv_anim_delete(cell, anim_x_cb);
		lv_anim_delete(cell, anim_y_cb);
		park(cell);
	}
	if (drag_code != WIDGET_CODE && w_box) {
		reparent_in_place(w_box, page_obj[widget_page]);
		move_to(w_box, widget_x(), widget_row * cell_h + 4, animate);
	}
	// The dragged icon and the dock stay above the pages.
	if (drag_code != NO_CODE) {
		lv_obj_move_foreground(cell_of(drag_code));
	}
	folder_preview_refresh();
}

static void dots_refresh(void) {
	int cur = current_page();
	for (int p = 0; p < MAX_PAGES; p++) {
		lv_obj_set_hidden(dot[p], p >= n_pages);
		lv_obj_set_style_bg_opa(dot[p], p == cur ? LV_OPA_COVER : LV_OPA_40, 0);
	}
}

static void pages_changed(void) {
	if (!root) {
		return;
	}
	for (int p = 0; p < MAX_PAGES; p++) {
		lv_obj_set_hidden(page_obj[p], p >= n_pages);
	}
	dots_refresh();
}

// ---------------------------------------------------------------------------
// The folder's icon: the first nine of what is in it, small
// ---------------------------------------------------------------------------

static void folder_preview_refresh(void) {
	if (!folder_box) {
		return;
	}
	for (int i = 0; i < FOLDER_MINIS; i++) {
		if (i < folder_n) {
			lv_image_set_src(folder_mini[i], APPS[folder[i]].mini);
			lv_obj_set_hidden(folder_mini[i], false);
		} else {
			lv_obj_set_hidden(folder_mini[i], true);
		}
	}
}

// ---------------------------------------------------------------------------
// Jiggle
// ---------------------------------------------------------------------------

static bool cell_on_screen(lv_obj_t *cell) {
	lv_obj_t *parent = lv_obj_get_parent(cell);
	if (parent == root || (fo_panel && parent == fo_panel)) {
		return true;
	}
	int x = (int)lv_obj_get_scroll_x(scroller);
	for (int p = 0; p < n_pages; p++) {
		if (parent == page_obj[p]) {
			int left = p * W - x;
			return left > -W && left < W;
		}
	}
	return false;
}

static void set_tilt(lv_obj_t *cell, int16_t code, int32_t deci) {
	if (code == WIDGET_CODE) {
		// A panel, not a picture: it wobbles sideways, which costs no layer.
		lv_obj_set_style_translate_x(cell, deci / 10, 0);
		return;
	}
	lv_obj_t *visual = lv_obj_get_child(cell, 0);
	if (code == FOLDER_CODE) {
		lv_obj_set_style_translate_x(visual, deci / 10, 0);
	} else {
		lv_image_set_rotation(visual, deci);
	}
}

static void jiggle_cb(lv_timer_t *t) {
	(void)t;
	jiggle_t += JIGGLE_MS;
	for (int c = 0; c < ALL_CODES; c++) {
		int16_t code = code_at(c);
		lv_obj_t *cell = cell_of(code);
		if (!cell || code == drag_code || lv_obj_get_parent(cell) == holder || !cell_on_screen(cell)) {
			continue;
		}
		// Each icon on its own phase, so they wobble apart rather than as one.
		float phase = (float)(jiggle_t % JIGGLE_PERIOD_MS) / JIGGLE_PERIOD_MS * 6.2831853f + (float)c * 1.7f;
		int32_t deci = (int32_t)(sinf(phase) * JIGGLE_DECI_DEG);
		set_tilt(cell, code, code >= FOLDER_CODE ? deci / 2 : deci);
	}
}

static void stop_tilts(void) {
	for (int c = 0; c < ALL_CODES; c++) {
		int16_t code = code_at(c);
		lv_obj_t *cell = cell_of(code);
		if (cell) {
			set_tilt(cell, code, 0);
		}
	}
}

static void compact_pages(void);
static void add_close(void);

// The "remove" badge of every app's icon (the cell's third child), shown only
// while editing.
static void badges_shown(bool shown) {
	for (int i = 0; i < APP_COUNT; i++) {
		if (app_cell[i]) {
			lv_obj_set_hidden(lv_obj_get_child(app_cell[i], 2), !shown);
		}
	}
}

static bool bar_was_hidden; // the status bar's state before editing hid it

bool springboard_editing(void) { return editing; }

static void edit_begin(void) {
	if (editing) {
		return;
	}
	editing = true;
	bar_was_hidden = topbar_is_hidden();
	topbar_set_hidden(true);
	lv_obj_set_hidden(dots_box, true);
	lv_obj_set_hidden(done_btn, false);
	lv_obj_set_hidden(add_btn, false);
	badges_shown(true);
	jiggle_t = 0;
	if (!jiggle_timer) {
		jiggle_timer = lv_timer_create(jiggle_cb, JIGGLE_MS, NULL);
	} else {
		lv_timer_resume(jiggle_timer);
	}
}

static void folder_close(void);

static void edit_end(void) {
	if (!editing) {
		return;
	}
	editing = false;
	add_close();
	if (jiggle_timer) {
		lv_timer_pause(jiggle_timer);
	}
	stop_tilts();
	lv_obj_set_hidden(done_btn, true);
	lv_obj_set_hidden(add_btn, true);
	badges_shown(false);
	lv_obj_set_hidden(dots_box, false);
	if (!bar_was_hidden) {
		topbar_set_hidden(false);
	}
	compact_pages();
	model_save();
}

// Empty pages go when editing ends (not the widget's, nor the last one left).
static void compact_pages(void) {
	int out = 0;
	int new_widget_page = 0;
	for (int p = 0; p < n_pages; p++) {
		if (page_n[p] == 0 && p != widget_page) {
			continue;
		}
		if (out != p) {
			memcpy(pages[out], pages[p], sizeof(pages[p]));
			page_n[out] = page_n[p];
		}
		if (p == widget_page) {
			new_widget_page = out;
		}
		out++;
	}
	if (out == 0) {
		page_n[0] = 0;
		out = 1;
	}
	widget_page = new_widget_page;
	n_pages = out;
	pages_changed();
	layout_all(false);
	if (current_page() >= n_pages) {
		lv_obj_scroll_to_x(scroller, (n_pages - 1) * W, LV_ANIM_OFF);
	}
	dots_refresh();
}

// ---------------------------------------------------------------------------
// Opening things
// ---------------------------------------------------------------------------

static void folder_open(void);

static void launch(int16_t code) {
	if (code == FOLDER_CODE) {
		folder_open();
		return;
	}
	if (code < 0 || code >= APP_COUNT) {
		return;
	}
	if (fo_overlay) {
		folder_close();
	}
	const sb_app_t *app = &APPS[code];
	if (app->target && *app->target) {
		switch_screen(*app->target);
	} else if (app->action) {
		app->action();
	}
}

// ---------------------------------------------------------------------------
// The open folder
// ---------------------------------------------------------------------------

static void fo_overlay_cb(lv_event_t *e) {
	if (lv_event_get_target(e) != fo_overlay) {
		return; // a tap on the panel, not around it
	}
	folder_close();
}

static void fade_cb(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }

// While a folder is open the home behind it is put away and only the wallpaper
// shows: a phone blurs it instead, which this panel cannot afford to do at
// every frame of the jiggle.
static void home_hidden(bool hidden) {
	lv_obj_set_hidden(scroller, hidden);
	lv_obj_set_hidden(dock_bg, hidden);
	lv_obj_set_hidden(dots_box, hidden || editing);
	for (int i = 0; i < dock_n; i++) {
		if (dock[i] != drag_code) {
			lv_obj_set_hidden(cell_of(dock[i]), hidden);
		}
	}
}

static void folder_open(void) {
	if (fo_overlay) {
		return;
	}
	fo_overlay = lv_obj_create(root);
	lv_obj_remove_style_all(fo_overlay);
	lv_obj_set_size(fo_overlay, W, H);
	lv_obj_set_style_bg_color(fo_overlay, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(fo_overlay, LV_OPA_30, 0);
	lv_obj_set_scrollable(fo_overlay, false);
	lv_obj_set_clickable(fo_overlay, true);
	lv_obj_add_event_cb(fo_overlay, fo_overlay_cb, LV_EVENT_SHORT_CLICKED, NULL);

	int rows = (folder_n + FOLDER_COLS - 1) / FOLDER_COLS;
	if (rows < 1) {
		rows = 1;
	}
	int pw = fo_panel_w();
	int ph = rows * cell_h + 2 * 18;
	int px = (W - pw) / 2;
	int py = (H - ph) / 2 + 10;

	lv_obj_t *title = lv_label_create(fo_overlay);
	lv_label_set_text(title, tr(FOLDER_TAG));
	lv_obj_set_style_text_font(title, &font_ui_28, 0);
	lv_obj_set_style_text_color(title, sb_ink(), 0);
	lv_obj_set_width(title, pw);
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(title, px, py - 52);

	fo_panel = lv_obj_create(fo_overlay);
	lv_obj_remove_style_all(fo_panel);
	lv_obj_set_pos(fo_panel, px, py);
	lv_obj_set_size(fo_panel, pw, ph);
	lv_obj_set_style_radius(fo_panel, 36, 0);
	lv_obj_set_style_bg_color(fo_panel, sb_ink(), 0);
	sb_panel(fo_panel, 64);
	lv_obj_set_scrollable(fo_panel, false);
	lv_obj_set_clickable(fo_panel, true);

	home_hidden(true);
	layout_all(false);
	if (editing) {
		lv_obj_move_foreground(add_btn);
		lv_obj_move_foreground(done_btn);
	}

	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, fo_overlay);
	lv_anim_set_exec_cb(&a, fade_cb);
	lv_anim_set_values(&a, 0, LV_OPA_COVER);
	lv_anim_set_duration(&a, 140);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
}

static void folder_close(void) {
	if (!fo_overlay) {
		return;
	}
	for (int i = 0; i < folder_n; i++) {
		lv_obj_t *cell = cell_of(folder[i]);
		if (folder[i] != drag_code) {
			lv_anim_delete(cell, anim_x_cb);
			lv_anim_delete(cell, anim_y_cb);
			park(cell);
		}
	}
	lv_anim_delete(fo_overlay, fade_cb);
	lv_obj_delete(fo_overlay);
	fo_overlay = NULL;
	fo_panel = NULL;
	home_hidden(false);
	folder_preview_refresh();
}

// ---------------------------------------------------------------------------
// Press, hold, drag
// ---------------------------------------------------------------------------

typedef struct {
	loc_t kind;
	int page;
	int idx;
} target_t;

static struct {
	int16_t pressed;   // the icon pressed, NO_CODE when none
	bool dragging;
	lv_point_t press_at;
	lv_point_t grab;   // finger position inside the icon
	target_t pending;
	uint32_t pending_since;
	uint32_t edge_since;
	bool over_folder;
	uint32_t folder_since;
} drag = {.pressed = NO_CODE};

static void folder_highlight(bool on) {
	if (on) {
		lv_obj_set_style_bg_opa(folder_box, 150, 0);
	} else {
		sb_panel_paint(folder_box, FOLDER_OPA);
	}
}

static void drag_start(lv_obj_t *cell, int16_t code, lv_point_t at) {
	edit_begin();
	lv_obj_update_layout(root);
	lv_area_t a;
	lv_obj_get_coords(cell, &a);
	drag.dragging = true;
	drag.grab.x = at.x - a.x1;
	drag.grab.y = at.y - a.y1;
	drag.pending.kind = LOC_NONE;
	drag.edge_since = 0;
	drag.over_folder = false;
	drag_code = code;
	reparent_in_place(cell, root);
	lv_obj_move_foreground(cell);
	set_tilt(cell, code, 0);
	if (code < APP_COUNT) {
		lv_image_set_scale(lv_obj_get_child(cell, 0), 256 * 115 / 100);
	}
	set_label_shown(code, false);
}

static bool same_target(target_t a, target_t b) { return a.kind == b.kind && a.page == b.page && a.idx == b.idx; }

// Where the finger asks for the icon to go, from the model as it is now (the
// icon is still in it at its last place).
static target_t target_at(lv_point_t p, int16_t code, int16_t *under) {
	target_t t = {LOC_NONE, -1, -1};
	*under = NO_CODE;
	int fp, fi;
	loc_t from = model_find(code, &fp, &fi);

	if (fo_panel) {
		lv_area_t pa;
		lv_obj_get_coords(fo_panel, &pa);
		if (p.x >= pa.x1 - 20 && p.x <= pa.x2 + 20 && p.y >= pa.y1 - 20 && p.y <= pa.y2 + 20) {
			int col = (p.x - pa.x1 - 18) / cell_w;
			int row = (p.y - pa.y1 - 18) / cell_h;
			col = LV_CLAMP(0, col, FOLDER_COLS - 1);
			row = LV_MAX(row, 0);
			int idx = row * FOLDER_COLS + col;
			int max = from == LOC_FOLDER ? folder_n - 1 : folder_n;
			t.kind = LOC_FOLDER;
			t.idx = LV_CLAMP(0, idx, LV_MAX(max, 0));
		}
		return t; // outside the panel: drag_move takes it out of the folder
	}

	if (p.y >= dock_y - 8) {
		int n = from == LOC_DOCK ? dock_n : dock_n + 1;
		if (from != LOC_DOCK && dock_n >= DOCK_CAP) {
			return t; // a full dock takes nothing more
		}
		int sw = dock_slot_w();
		int start = dock_x + (dock_w - n * sw) / 2;
		int idx = (p.x - start) / sw;
		t.kind = LOC_DOCK;
		t.idx = LV_CLAMP(0, idx, n - 1);
		return t;
	}
	if (p.y < grid_y || p.y >= grid_y + grid_h) {
		return t;
	}
	int page = current_page();
	int row = LV_CLAMP(0, (p.y - grid_y) / cell_h, ROWS - 1);
	int col = LV_CLAMP(0, (p.x - SIDE) / cell_w, COLS - 1);
	if (widget_on_row(page, row)) {
		return t; // over the widget
	}
	int idx = free_row_index(page, row) * COLS + col;
	if (idx >= 0 && idx < page_n[page]) {
		*under = pages[page][idx];
	}
	int max = (from == LOC_PAGE && fp == page) ? page_n[page] - 1 : page_n[page];
	t.kind = LOC_PAGE;
	t.page = page;
	t.idx = LV_CLAMP(0, idx, LV_MAX(max, 0));
	return t;
}

static bool target_is_current(target_t t, int16_t code) {
	int p, i;
	loc_t where = model_find(code, &p, &i);
	if (where != t.kind || i != t.idx) {
		return false;
	}
	return where != LOC_PAGE || p == t.page;
}

static void apply_target(target_t t, int16_t code) {
	int p, i;
	loc_t from = model_find(code, &p, &i);
	if (t.kind == LOC_DOCK && from != LOC_DOCK && dock_n >= DOCK_CAP) {
		return;
	}
	if (t.kind == LOC_FOLDER && (code == FOLDER_CODE || (from != LOC_FOLDER && folder_n >= FOLDER_CAP))) {
		return;
	}
	model_remove(code);
	switch (t.kind) {
	case LOC_PAGE:
		if (!page_insert(t.page, t.idx, code)) {
			page_insert(from == LOC_PAGE ? p : 0, 0, code);
		}
		break;
	case LOC_DOCK:
		arr_insert(dock, &dock_n, t.idx, code);
		break;
	case LOC_FOLDER:
		arr_insert(folder, &folder_n, t.idx, code);
		break;
	default:
		break;
	}
	layout_all(true);
}

static void edge_flip(lv_point_t p) {
	uint32_t now = lv_tick_get();
	bool left = p.x < EDGE_PX;
	bool right = p.x > W - EDGE_PX;
	if ((!left && !right) || p.y < grid_y || p.y >= grid_y + grid_h || fo_panel) {
		drag.edge_since = 0;
		return;
	}
	if (!drag.edge_since) {
		drag.edge_since = now;
		return;
	}
	if (lv_tick_diff(now, drag.edge_since) < EDGE_HOLD_MS) {
		return;
	}
	drag.edge_since = now; // held on: another page after the same wait
	int cur = current_page();
	int to = cur + (right ? 1 : -1);
	if (to < 0) {
		return;
	}
	if (to >= n_pages) {
		// A new page, as long as this one holds something besides the icon.
		int fp, fi;
		bool only = drag_code == WIDGET_CODE ? (widget_page == cur && page_n[cur] == 0)
											: (model_find(drag_code, &fp, &fi) == LOC_PAGE && fp == cur && page_n[cur] == 1);
		if (n_pages >= MAX_PAGES || only) {
			return;
		}
		page_n[n_pages] = 0;
		n_pages++;
		pages_changed();
		lv_obj_update_layout(scroller);
	}
	lv_obj_scroll_to_x(scroller, to * W, LV_ANIM_ON);
}

// The widget to `row` of `page`. A page it arrives on holds eight icons fewer:
// the ones that no longer fit go on to the next page, as a phone does.
static void widget_move(int page, int row) {
	int old_page = widget_page, old_row = widget_row;
	widget_page = page;
	widget_row = row;
	while (page != old_page && page_n[page] > page_cap(page)) {
		int16_t last = pages[page][page_n[page] - 1];
		page_n[page]--;
		if (!page_insert(page + 1, 0, last)) {
			pages[page][page_n[page]++] = last; // no room anywhere: it stays where it was
			widget_page = old_page;
			widget_row = old_row;
			break;
		}
	}
	layout_all(true);
}

static void widget_drag_move(lv_point_t p) {
	int page = current_page();
	int top = p.y - drag.grab.y;
	int row = LV_CLAMP(0, (top - grid_y + cell_h / 2) / cell_h, ROWS - 2);
	if (p.y >= dock_y - 8 || (page == widget_page && row == widget_row)) {
		drag.pending.kind = LOC_NONE;
		return;
	}
	target_t t = {LOC_PAGE, page, row};
	uint32_t now = lv_tick_get();
	if (!same_target(t, drag.pending)) {
		drag.pending = t;
		drag.pending_since = now;
		return;
	}
	if (lv_tick_diff(now, drag.pending_since) >= SETTLE_MS) {
		widget_move(page, row);
		drag.pending.kind = LOC_NONE;
	}
}

static void drag_move(lv_obj_t *cell, lv_point_t p) {
	lv_obj_set_pos(cell, p.x - drag.grab.x, p.y - drag.grab.y);

	if (drag_code == WIDGET_CODE) {
		edge_flip(p);
		widget_drag_move(p);
		return;
	}

	int fp, fi;
	// Out of the open folder: it shuts, and the icon goes on with the home.
	if (fo_panel && model_find(drag_code, &fp, &fi) == LOC_FOLDER) {
		lv_area_t pa;
		lv_obj_get_coords(fo_panel, &pa);
		if (p.x < pa.x1 - 30 || p.x > pa.x2 + 30 || p.y < pa.y1 - 30 || p.y > pa.y2 + 30) {
			model_remove(drag_code);
			folder_close();
			int page = current_page();
			page_insert(page, page_cap(page), drag_code);
			layout_all(true);
			return;
		}
	}

	edge_flip(p);

	int16_t under = NO_CODE;
	target_t t = target_at(p, drag_code, &under);

	// Held over the folder's icon: into the folder, nothing reflows.
	bool near_folder = false;
	if (under == FOLDER_CODE && drag_code != FOLDER_CODE && !fo_panel) {
		lv_area_t fa;
		lv_obj_get_coords(folder_box, &fa);
		int cx = (fa.x1 + fa.x2) / 2, cy = (fa.y1 + fa.y2) / 2;
		near_folder = LV_ABS(p.x - cx) < FOLDER_HOVER_PX && LV_ABS(p.y - cy) < FOLDER_HOVER_PX;
	}
	if (near_folder != drag.over_folder) {
		drag.over_folder = near_folder;
		folder_highlight(near_folder);
	}
	if (near_folder) {
		drag.pending.kind = LOC_NONE;
		return;
	}

	if (t.kind == LOC_NONE || target_is_current(t, drag_code)) {
		drag.pending.kind = LOC_NONE;
		return;
	}
	uint32_t now = lv_tick_get();
	if (!same_target(t, drag.pending)) {
		drag.pending = t;
		drag.pending_since = now;
		return;
	}
	if (lv_tick_diff(now, drag.pending_since) >= SETTLE_MS) {
		apply_target(t, drag_code);
		drag.pending.kind = LOC_NONE;
	}
}

static void drag_drop(lv_obj_t *cell) {
	int16_t code = drag_code;
	if (drag.over_folder && folder_n < FOLDER_CAP) {
		model_remove(code);
		arr_insert(folder, &folder_n, folder_n, code);
		folder_highlight(false);
		drag_code = NO_CODE;
		lv_image_set_scale(lv_obj_get_child(cell, 0), 256);
		park(cell);
		layout_all(true);
		model_save();
		return;
	}
	folder_highlight(false);
	drag_code = NO_CODE;
	if (code < APP_COUNT) {
		lv_image_set_scale(lv_obj_get_child(cell, 0), 256);
	}
	layout_all(true);
	model_save();
}

static void cell_dim(lv_obj_t *cell, bool dim) {
	lv_obj_set_style_opa(lv_obj_get_child(cell, 0), dim ? 170 : LV_OPA_COVER, 0);
}

static void cell_cb(lv_event_t *e) {
	lv_event_code_t ev = lv_event_get_code(e);
	lv_obj_t *cell = lv_event_get_current_target(e);
	int16_t code = (int16_t)(intptr_t)lv_obj_get_user_data(cell);
	lv_indev_t *indev = lv_indev_active();
	lv_point_t p = {0, 0};
	if (indev) {
		lv_indev_get_point(indev, &p);
	}

	switch (ev) {
	case LV_EVENT_PRESSED:
		drag.pressed = code;
		drag.press_at = p;
		drag.dragging = false;
		if (editing) {
			// While editing, a drag that starts on an icon moves the icon;
			// the pages are swiped from between the icons.
			lv_obj_set_scrollable(scroller, false);
		} else {
			cell_dim(cell, true);
		}
		break;
	case LV_EVENT_LONG_PRESSED:
		if (!drag.dragging && drag.pressed == code) {
			cell_dim(cell, false);
			lv_obj_set_scrollable(scroller, false);
			drag_start(cell, code, p);
		}
		break;
	case LV_EVENT_PRESSING:
		if (drag.pressed != code) {
			break;
		}
		if (!drag.dragging && editing &&
			(LV_ABS(p.x - drag.press_at.x) > DRAG_START_PX || LV_ABS(p.y - drag.press_at.y) > DRAG_START_PX)) {
			drag_start(cell, code, p);
		}
		if (drag.dragging) {
			drag_move(cell, p);
		}
		break;
	case LV_EVENT_RELEASED:
	case LV_EVENT_PRESS_LOST:
		cell_dim(cell, false);
		if (drag.dragging && drag.pressed == code) {
			drag.dragging = false;
			drag_drop(cell);
		}
		lv_obj_set_scrollable(scroller, true);
		break;
	case LV_EVENT_SHORT_CLICKED:
		if (drag.dragging) {
			break;
		}
		if (!editing || code == FOLDER_CODE) {
			launch(code);
		}
		break;
	default:
		break;
	}
	if (ev == LV_EVENT_RELEASED || ev == LV_EVENT_PRESS_LOST) {
		drag.pressed = NO_CODE;
	}
}

// A tap between the icons ends editing, as does Done.
static void background_tap_cb(lv_event_t *e) {
	(void)e;
	if (editing) {
		edit_end();
	}
}

// ---------------------------------------------------------------------------
// Taking icons off the home and putting them back
// ---------------------------------------------------------------------------

// Off every page, the dock and the folder; the + of editing lists it again.
static void hide_app(int16_t code) {
	if (!editing || drag.dragging || code < 0 || code >= APP_COUNT) {
		return;
	}
	model_remove(code);
	arr_insert(hidden, &hidden_n, hidden_n, code);
	layout_all(true);
	model_save();
}

static lv_obj_t *add_overlay;

static void add_close(void) {
	if (add_overlay) {
		lv_obj_delete(add_overlay);
		add_overlay = NULL;
	}
}

static void add_pick_cb(lv_event_t *e) {
	int16_t code = (int16_t)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e));
	int p, i;
	if (model_find(code, &p, &i) != LOC_HIDDEN) {
		return;
	}
	model_remove(code);
	// At the end of the page on screen; a full page hands it on.
	int page = current_page();
	if (!page_insert(page, PAGE_CAP, code)) {
		arr_insert(hidden, &hidden_n, hidden_n, code); // nowhere left: it stays off
	}
	add_close();
	layout_all(true);
	model_save();
}

static void add_overlay_cb(lv_event_t *e) {
	if (lv_event_get_target(e) == add_overlay) {
		add_close(); // a tap round the panel
	}
}

// The icons that are on no page, to tap one back onto the home.
static void add_open(void) {
	if (add_overlay) {
		return;
	}
	if (hidden_n == 0) {
		gui_notify_popup(tr("springboard_all_shown"));
		return;
	}
	if (fo_overlay) {
		folder_close();
	}
	add_overlay = lv_obj_create(root);
	lv_obj_remove_style_all(add_overlay);
	lv_obj_set_size(add_overlay, W, H);
	lv_obj_set_style_bg_color(add_overlay, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(add_overlay, 170, 0);
	lv_obj_set_scrollable(add_overlay, false);
	lv_obj_set_clickable(add_overlay, true);
	lv_obj_add_event_cb(add_overlay, add_overlay_cb, LV_EVENT_SHORT_CLICKED, NULL);

	int rows = (hidden_n + COLS - 1) / COLS;
	int top = grid_y + 56;
	int max_h = H - top - 24;
	int ph = LV_MIN(rows * cell_h + 24, max_h);

	lv_obj_t *title = lv_label_create(add_overlay);
	lv_label_set_text(title, tr("springboard_add"));
	lv_obj_set_style_text_font(title, &font_ui_28, 0);
	lv_obj_set_style_text_color(title, sb_ink(), 0);
	lv_obj_set_width(title, W);
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(title, 0, grid_y + 8);

	lv_obj_t *panel = lv_obj_create(add_overlay);
	lv_obj_remove_style_all(panel);
	lv_obj_set_pos(panel, 0, top);
	lv_obj_set_size(panel, W, ph);
	lv_obj_set_scroll_dir(panel, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
	lv_obj_set_clickable(panel, true);
	for (int i = 0; i < hidden_n; i++) {
		int16_t code = hidden[i];
		lv_obj_t *item = lv_obj_create(panel);
		lv_obj_remove_style_all(item);
		lv_obj_set_size(item, cell_w, cell_h);
		lv_obj_set_pos(item, SIDE + (i % COLS) * cell_w, 12 + (i / COLS) * cell_h);
		lv_obj_set_scrollable(item, false);
		lv_obj_set_clickable(item, true);
		lv_obj_set_style_opa(item, 160, LV_STATE_PRESSED);
		lv_obj_set_user_data(item, (void *)(intptr_t)code);
		lv_obj_add_event_cb(item, add_pick_cb, LV_EVENT_SHORT_CLICKED, NULL);
		lv_obj_t *img = lv_image_create(item);
		lv_image_set_src(img, APPS[code].icon);
		lv_obj_set_pos(img, (cell_w - ICON_PX) / 2, icon_y);
		lv_obj_set_clickable(img, false);
		lv_obj_t *label = lv_label_create(item);
		lv_label_set_text(label, tr(APPS[code].tag));
		lv_obj_set_style_text_font(label, &LABEL_FONT, 0);
		lv_obj_set_style_text_color(label, sb_ink(), 0);
		lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
		lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
		lv_obj_set_style_text_line_space(label, LABEL_LINE_SPACE, 0);
		lv_obj_set_size(label, cell_w - 4, label_h);
		lv_obj_set_pos(label, 2, icon_y + ICON_PX + LABEL_GAP);
		lv_obj_set_clickable(label, false);
	}
}

static void add_cb(lv_event_t *e) {
	(void)e;
	add_open();
}

static void done_cb(lv_event_t *e) {
	(void)e;
	add_close();
	if (fo_overlay) {
		folder_close();
	}
	edit_end();
}

// The page settling after a swipe, which is where a home screen feels smooth
// or not. LVGL's own slide takes 400 ms for nearly any distance and starts
// from rest; a list in Sonix instead glides on at the finger's speed and slows
// down. The page does the same here:
//   - where it goes: a flick of any real speed turns one page that way (as a
//     phone does: no need to drag past the middle); a slow release goes to the
//     nearer page. Never more than one page from where the swipe began --
//     LVGL's "one snap point at a time" does not hold for a sideways scroll
//     (it measures from the current page's own edge, finds it at distance 0
//     and lifts the limit), which is how a flick used to land two pages on.
//   - how long: the ease-out curve starts at 1.72 x its average speed, so the
//     time is chosen for that start to match the finger's speed at release,
//     between SNAP_MS_MIN and SNAP_MS_MAX. Without a finger (a reset, the edge
//     of a drag) it is timed by distance.
// The animation counts in minus the scroll position (lv_obj_scroll_by).
#define SNAP_MS_MIN 170
#define SNAP_MS_MAX 380
#define FLICK_PX_PER_FRAME 3 // finger speed at release that counts as a flick (about 0.2 px/ms)
static int rest_page; // the page the swipe began on

static void snap_speed_cb(lv_event_t *e) {
	lv_anim_t *a = lv_event_get_param(e);
	if (!a) {
		// A finger starting to drag the pages (or a jump without an animation):
		// the swipe is measured from the page nearest to here.
		rest_page = current_page();
		return;
	}
	int32_t from = -a->start_value; // scroll position now
	int32_t ms;
	lv_indev_t *indev = lv_indev_active();
	if (indev && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER && !drag.dragging) {
		// The finger's speed at release, in px per input frame, from LVGL's
		// prediction of the glide (a geometric series of its throw decay).
		int32_t v = lv_indev_scroll_throw_predict(indev, LV_DIR_HOR) * (int32_t)SCROLL_THROW_PCT / 100;
		int target;
		if (v <= -FLICK_PX_PER_FRAME) {
			target = rest_page + 1; // finger moving left: the next page
		} else if (v >= FLICK_PX_PER_FRAME) {
			target = rest_page - 1;
		} else {
			target = (from + W / 2) / W;
		}
		target = LV_CLAMP(rest_page - 1, target, rest_page + 1);
		target = LV_CLAMP(0, target, n_pages - 1);
		a->end_value = -(target * W);
		int32_t dist = LV_ABS(target * W - from);
		int32_t speed = LV_ABS(v); // px per frame
		bool with_finger = (target * W - from) * (-v) > 0;
		if (with_finger && speed > 0) {
			ms = 172 * dist * LV_DEF_REFR_PERIOD / (100 * speed);
		} else {
			ms = SNAP_MS_MIN + (SNAP_MS_MAX - SNAP_MS_MIN) * dist / (W > 0 ? W : 1);
		}
	} else {
		int32_t dist = LV_ABS(a->end_value - a->start_value);
		ms = SNAP_MS_MIN + (SNAP_MS_MAX - SNAP_MS_MIN) * dist / (W > 0 ? W : 1);
	}
	lv_anim_set_duration(a, (uint32_t)LV_CLAMP(SNAP_MS_MIN, ms, SNAP_MS_MAX));
	lv_anim_set_path_cb(a, lv_anim_path_ease_out);
}

static void scroll_cb(lv_event_t *e) {
	(void)e;
	int cur = current_page();
	if (cur != shown_page) {
		shown_page = cur;
		dots_refresh();
	}
}

// ---------------------------------------------------------------------------
// Building the icons
// ---------------------------------------------------------------------------

static void hide_app(int16_t code);

static void badge_cb(lv_event_t *e) {
	lv_obj_t *cell = lv_obj_get_parent(lv_event_get_current_target(e));
	hide_app((int16_t)(intptr_t)lv_obj_get_user_data(cell));
}

// Where the picture, the caption and the badge sit in a cell, from the
// caption font as it is now (Settings -> Appearance -> Text size can change it).
static void cell_geometry(lv_obj_t *cell) {
	lv_obj_set_size(cell, cell_w, cell_h);
	lv_obj_t *visual = lv_obj_get_child(cell, 0);
	lv_obj_set_pos(visual, (cell_w - ICON_PX) / 2, icon_y);
	lv_obj_t *label = lv_obj_get_child(cell, 1);
	lv_obj_set_size(label, cell_w - 4, label_h);
	lv_obj_set_pos(label, 2, icon_y + ICON_PX + LABEL_GAP);
	lv_obj_t *badge = lv_obj_get_child(cell, 2);
	if (badge) {
		lv_obj_set_pos(badge, (cell_w - ICON_PX) / 2 - BADGE_PX / 3, icon_y - BADGE_PX / 3);
	}
}

// LVGL draws an overflowing child only as far as its parent's extra draw size.
static void cell_ext_cb(lv_event_t *e) { lv_event_set_ext_draw_size(e, CELL_OVERFLOW); }

static lv_obj_t *make_cell(int16_t code) {
	lv_obj_t *cell = lv_obj_create(holder);
	lv_obj_remove_style_all(cell);
	lv_obj_set_scrollable(cell, false);
	lv_obj_set_clickable(cell, true);
	lv_obj_set_press_lock(cell, true);
	// The badge reaches past the icon's corner, and a caption is never clipped
	// by its cell.
	lv_obj_set_overflow_visible(cell, true);
	lv_obj_add_event_cb(cell, cell_ext_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
	lv_obj_set_user_data(cell, (void *)(intptr_t)code);

	if (code == FOLDER_CODE) {
		folder_box = lv_obj_create(cell);
		lv_obj_remove_style_all(folder_box);
		lv_obj_set_size(folder_box, ICON_PX, ICON_PX);
		lv_obj_set_style_radius(folder_box, ICON_RADIUS, 0);
		lv_obj_set_style_bg_color(folder_box, sb_ink(), 0);
		sb_panel(folder_box, FOLDER_OPA);
		lv_obj_set_scrollable(folder_box, false);
		lv_obj_set_clickable(folder_box, false);
		int gap = MINI_GAP;
		int off = (ICON_PX - (3 * MINI_PX + 2 * gap)) / 2;
		for (int i = 0; i < FOLDER_MINIS; i++) {
			folder_mini[i] = lv_image_create(folder_box);
			lv_obj_set_pos(folder_mini[i], off + (i % 3) * (MINI_PX + gap), off + (i / 3) * (MINI_PX + gap));
			lv_obj_set_clickable(folder_mini[i], false);
		}
	} else {
		lv_obj_t *img = lv_image_create(cell);
		lv_image_set_src(img, APPS[code].icon);
		lv_obj_set_clickable(img, false);
	}

	lv_obj_t *label = lv_label_create(cell);
	lv_label_set_text(label, tr(code == FOLDER_CODE ? FOLDER_TAG : APPS[code].tag));
	lv_obj_set_style_text_font(label, &LABEL_FONT, 0);
	lv_obj_set_style_text_color(label, sb_ink(), 0);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	// Two lines at most, then an ellipsis; centred, top-aligned under the icon.
	lv_obj_set_style_text_line_space(label, LABEL_LINE_SPACE, 0);
	lv_obj_set_clickable(label, false);

	if (code != FOLDER_CODE) {
		// Editing's "remove from the home" badge: a grey disc with a minus.
		lv_obj_t *badge = lv_obj_create(cell);
		lv_obj_remove_style_all(badge);
		lv_obj_set_size(badge, BADGE_PX, BADGE_PX);
		lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(badge, lv_color_hex(0x5A5A62), 0);
		lv_obj_set_style_bg_color(badge, lv_color_hex(0x3A3A40), LV_STATE_PRESSED);
		lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
		lv_obj_set_scrollable(badge, false);
		lv_obj_set_clickable(badge, true);
		lv_obj_set_ext_click_area(badge, 10);
		lv_obj_add_event_cb(badge, badge_cb, LV_EVENT_SHORT_CLICKED, NULL);
		lv_obj_t *bar = lv_obj_create(badge);
		lv_obj_remove_style_all(bar);
		lv_obj_set_size(bar, 14, 3);
		lv_obj_set_style_radius(bar, 2, 0);
		lv_obj_set_style_bg_color(bar, sb_ink(), 0);
		lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
		lv_obj_set_clickable(bar, false);
		lv_obj_center(bar);
		lv_obj_set_hidden(badge, true);
	}
	cell_geometry(cell);

	static const lv_event_code_t events[] = {LV_EVENT_PRESSED,  LV_EVENT_PRESSING,	  LV_EVENT_RELEASED,
											 LV_EVENT_PRESS_LOST, LV_EVENT_LONG_PRESSED, LV_EVENT_SHORT_CLICKED};
	for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
		lv_obj_add_event_cb(cell, cell_cb, events[i], NULL);
	}
	return cell;
}

// ---------------------------------------------------------------------------
// The now-playing widget
// ---------------------------------------------------------------------------

static lv_obj_t *w_cover, *w_title, *w_artist, *w_prev, *w_play, *w_next, *w_play_icon;
static int w_cover_px;
static uint8_t *w_cover_buf;
static lv_image_dsc_t w_cover_dsc;
static const void *w_cover_from; // the player's picture the copy was made from
static bool w_cover_shown;
static char w_last_title[256], w_last_artist[256];
static char w_last_file[512]; // a new track takes a new copy even if the buffer address repeats
static int w_last_flags = -1;

static void widget_play_cb(lv_event_t *e) {
	(void)e;
	player_key_play_pause();
}
static void widget_prev_cb(lv_event_t *e) {
	(void)e;
	player_screen_prev();
}
static void widget_next_cb(lv_event_t *e) {
	(void)e;
	player_screen_next();
}

static void widget_open_cb(lv_event_t *e) {
	if (lv_event_get_target(e) != w_box || editing) {
		return;
	}
	device_state_t state;
	device_state_get(&state);
	if (!state.live && !state.current_file[0]) {
		return; // nothing loaded, no player to show
	}
	if (!player_sheet_is_open()) {
		player_refresh_now_playing();
		switch_screen(player_screen);
	}
}

static void widget_placeholder(void);

static lv_obj_t *widget_button(lv_obj_t *parent, const lv_image_dsc_t *glyph, lv_event_cb_t cb, lv_obj_t **icon_out) {
	lv_obj_t *b = lv_obj_create(parent);
	lv_obj_remove_style_all(b);
	lv_obj_set_size(b, 64, 64);
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b, sb_ink(), 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
	lv_obj_set_style_bg_opa(b, 60, LV_STATE_PRESSED);
	lv_obj_set_scrollable(b, false);
	lv_obj_set_clickable(b, true);
	lv_obj_add_event_cb(b, cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_t *icon = lv_image_create(b);
	lv_image_set_src(icon, glyph);
	lv_obj_set_style_image_recolor(icon, sb_ink(), 0);
	lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
	lv_obj_set_style_image_recolor(icon, sb_ink(), LV_STATE_DISABLED);
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (icon_out) {
		*icon_out = icon;
	}
	return b;
}

// The widget's left edge: in line with the first column's icons, not the cells.
static int widget_x(void) { return SIDE + (cell_w - ICON_PX) / 2; }

static void widget_build(lv_obj_t *page) {
	int ww = W - 2 * widget_x();
	int wh = 2 * cell_h - 16;
	w_box = lv_obj_create(page);
	lv_obj_remove_style_all(w_box);
	lv_obj_set_pos(w_box, widget_x(), 4);
	lv_obj_set_size(w_box, ww, wh);
	lv_obj_set_style_radius(w_box, WIDGET_RADIUS, 0);
	lv_obj_set_style_bg_color(w_box, sb_ink(), 0);
	sb_panel(w_box, 56);
	lv_obj_set_scrollable(w_box, false);
	lv_obj_set_clickable(w_box, true);
	lv_obj_add_event_cb(w_box, widget_open_cb, LV_EVENT_SHORT_CLICKED, NULL);
	// Pressed and held, it moves like an icon (cell_cb).
	lv_obj_set_press_lock(w_box, true);
	lv_obj_set_user_data(w_box, (void *)(intptr_t)WIDGET_CODE);
	static const lv_event_code_t events[] = {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED,
											 LV_EVENT_PRESS_LOST, LV_EVENT_LONG_PRESSED};
	for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
		lv_obj_add_event_cb(w_box, cell_cb, events[i], NULL);
	}

	w_cover_px = wh - 36;
	if (w_cover_px > 190) {
		w_cover_px = 190;
	}
	w_cover = lv_image_create(w_box);
	lv_obj_set_size(w_cover, w_cover_px, w_cover_px);
	lv_obj_set_pos(w_cover, 18, (wh - w_cover_px) / 2);
	lv_image_set_inner_align(w_cover, LV_IMAGE_ALIGN_CENTER);
	lv_obj_set_clickable(w_cover, false);

	int tx = 18 + w_cover_px + 18;
	int tw = ww - tx - 16;
	w_title = lv_label_create(w_box);
	lv_obj_set_style_text_font(w_title, &font_ui_24_bold, 0);
	lv_obj_set_style_text_color(w_title, sb_ink(), 0);
	lv_label_set_long_mode(w_title, LV_LABEL_LONG_DOT);
	lv_obj_set_style_text_align(w_title, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_size(w_title, tw, 70); // two lines of the bold 24
	lv_obj_set_pos(w_title, tx, 22);
	lv_obj_set_clickable(w_title, false);

	w_artist = lv_label_create(w_box);
	lv_obj_set_style_text_font(w_artist, &font_ui_20, 0);
	lv_obj_set_style_text_color(w_artist, sb_ink(), 0);
	lv_obj_set_style_text_opa(w_artist, 200, 0);
	lv_obj_set_style_text_align(w_artist, LV_TEXT_ALIGN_LEFT, 0);
	// One line that scrolls when the name is longer than the box, after a
	// pause to read its start, like the player's title (scrolltext.h). It used
	// to wrap, and a long artist name ran on down over the buttons; the user
	// asked for it to scroll (2026-12-09).
	lv_obj_set_size(w_artist, tw, lv_font_get_line_height(&font_ui_20));
	lv_obj_set_pos(w_artist, tx, 22 + 72);
	lv_obj_set_clickable(w_artist, false);
	scrolltext_apply(w_artist);

	lv_obj_t *row = lv_obj_create(w_box);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, tw, 64);
	lv_obj_set_pos(row, tx - 8, wh - 18 - 64);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	w_prev = widget_button(row, &icon_skip_back_large, widget_prev_cb, NULL);
	w_play = widget_button(row, &icon_play_large, widget_play_cb, &w_play_icon);
	w_next = widget_button(row, &icon_skip_forward_large, widget_next_cb, NULL);
	widget_placeholder();
}

// The player's cover with its corners already round: RGB565 and an alpha
// plane, so the page never needs a clipping layer for it.
static bool widget_take_cover(void) {
	cover_image_t img;
	uint64_t id = 0;
	if (!player_cover_copy(w_cover_px, &img, &id)) {
		return false;
	}
	int s = w_cover_px;
	if ((int)img.dsc.header.w != s || (int)img.dsc.header.h != s) {
		cover_free(&img);
		return false;
	}
	if (!w_cover_buf) {
		w_cover_buf = malloc((size_t)s * s * 3);
		if (!w_cover_buf) {
			cover_free(&img);
			return false;
		}
	}
	int stride = img.dsc.header.stride ? (int)img.dsc.header.stride : s * 2;
	for (int y = 0; y < s; y++) {
		memcpy(w_cover_buf + (size_t)y * s * 2, img.pixels + (size_t)y * stride, (size_t)s * 2);
	}
	cover_free(&img);
	uint8_t *alpha = w_cover_buf + (size_t)s * s * 2;
	memset(alpha, 0xFF, (size_t)s * s);
	const float r = COVER_RADIUS;
	for (int y = 0; y < COVER_RADIUS; y++) {
		for (int x = 0; x < COVER_RADIUS; x++) {
			float dx = r - (float)x - 0.5f, dy = r - (float)y - 0.5f;
			float d = sqrtf(dx * dx + dy * dy);
			float cov = r - d + 0.5f;
			uint8_t a = cov <= 0 ? 0 : cov >= 1 ? 255 : (uint8_t)(cov * 255);
			alpha[y * s + x] = a;
			alpha[y * s + (s - 1 - x)] = a;
			alpha[(s - 1 - y) * s + x] = a;
			alpha[(s - 1 - y) * s + (s - 1 - x)] = a;
		}
	}
	memset(&w_cover_dsc, 0, sizeof(w_cover_dsc));
	w_cover_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	w_cover_dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
	w_cover_dsc.header.w = (uint32_t)s;
	w_cover_dsc.header.h = (uint32_t)s;
	w_cover_dsc.header.stride = (uint32_t)s * 2;
	w_cover_dsc.data = w_cover_buf;
	w_cover_dsc.data_size = (uint32_t)s * s * 3;
	lv_image_cache_drop(&w_cover_dsc);
	lv_image_set_src(w_cover, &w_cover_dsc);
	lv_obj_invalidate(w_cover);
	w_cover_shown = true;
	return true;
}

static void widget_placeholder(void) {
	lv_image_set_src(w_cover, &icon_sbw_music); // the Music icon at the cover's size
	w_cover_shown = false;
}

static void wallpaper_cover_dirty(void);

static void widget_refresh(bool force) {
	device_state_t state;
	device_state_get(&state);

	const char *title, *artist;
	if (state.live) {
		title = state.metadata.title;
		artist = state.metadata.artist;
	} else if (state.current_file[0]) {
		const char *slash = strrchr(state.current_file, '/');
		title = state.metadata.title[0] ? state.metadata.title : (slash ? slash + 1 : state.current_file);
		artist = metadata_shown_artist(&state.metadata);
	} else {
		title = tr("quickpanel_no_track");
		artist = "";
	}
	if (!artist) {
		artist = "";
	}
	bool playing = state.status == AUDIO_STATUS_PLAYING;
	bool connecting = state.live && radio_is_connecting();
	bool steps = !state.live || radio_can_step();
	bool loaded = state.live || state.current_file[0];
	int flags = (playing ? 1 : 0) | (state.live ? 2 : 0) | (connecting ? 4 : 0) | (steps ? 8 : 0) | (loaded ? 16 : 0);

	if (force || strcmp(title, w_last_title) != 0) {
		lv_snprintf(w_last_title, sizeof(w_last_title), "%s", title);
		lv_label_set_text(w_title, title);
	}
	if (force || strcmp(artist, w_last_artist) != 0) {
		lv_snprintf(w_last_artist, sizeof(w_last_artist), "%s", artist);
		scrolltext_set(w_artist, artist);
	}
	if (force || flags != w_last_flags) {
		w_last_flags = flags;
		const lv_image_dsc_t *glyph = playing ? &icon_pause_large : &icon_play_large;
		if (state.live && playing) {
			glyph = &icon_stop;
		}
		lv_image_set_src(w_play_icon, glyph);
		lv_obj_t *const all[] = {w_prev, w_play, w_next};
		for (size_t i = 0; i < 3; i++) {
			bool off = connecting || !loaded || ((all[i] != w_play) && !steps);
			lv_obj_set_disabled(all[i], off);
			lv_obj_set_style_opa(all[i], off ? LV_OPA_40 : LV_OPA_COVER, 0);
		}
	}

	// The cover: copied once each time the player's picture changes.
	const void *from = loaded ? player_cover_token() : NULL;
	const char *file = state.live ? state.metadata.title : state.current_file;
	bool new_track = strcmp(file, w_last_file) != 0;
	if (new_track) {
		lv_snprintf(w_last_file, sizeof(w_last_file), "%s", file);
	}
	// Coming back to the page (force) takes no new copy unless one is due:
	// the wallpaper is made from it and stays as it is.
	if (new_track || from != w_cover_from) {
		w_cover_from = (const void *)&w_cover_from; // matches nothing until a copy lands
		if (!from) {
			widget_placeholder();
			w_cover_from = NULL;
			wallpaper_cover_dirty();
		} else if (widget_take_cover()) {
			w_cover_from = from;
			wallpaper_cover_dirty();
		}
	}
}

// ---------------------------------------------------------------------------
// The wallpaper
// ---------------------------------------------------------------------------

static const uint32_t GRADIENTS[SB_WALL_COUNT][3] = {
	[SB_WALL_DUSK] = {0x4A2C8F, 0xC13A9E, 0xF2923C},
	[SB_WALL_OCEAN] = {0x0D2350, 0x1B6AA5, 0x3FC3C8},
	[SB_WALL_FOREST] = {0x0C3328, 0x1E7048, 0x9CBF62},
	[SB_WALL_GRAPHITE] = {0x17171C, 0x2B2C35, 0x4A4B58},
	[SB_WALL_COVER] = {0x4A2C8F, 0xC13A9E, 0xF2923C}, // until a cover is up
};

static sb_wallpaper_t wall = SB_WALL_DUSK;
// LVGL is built for two stops a gradient, so the three colours are two
// gradients: the page's own over the top, a panel's over the bottom.
#define WALL_SPLIT 140 // where the middle colour is, of 255
static lv_grad_dsc_t wall_grad, wall_grad_low;
static lv_obj_t *wall_low;
static uint16_t *wall_buf;
static lv_image_dsc_t wall_dsc;
static bool wall_cover_dirty = true;

static void wallpaper_gradient(sb_wallpaper_t w) {
	lv_color_t top[2] = {lv_color_hex(GRADIENTS[w][0]), lv_color_hex(GRADIENTS[w][1])};
	lv_color_t low[2] = {lv_color_hex(GRADIENTS[w][1]), lv_color_hex(GRADIENTS[w][2])};
	lv_opa_t opas[2] = {LV_OPA_COVER, LV_OPA_COVER};
	uint8_t fracs[2] = {0, 255};
	uint8_t top_fracs[2] = {0, WALL_SPLIT}; // the middle colour where the lower panel starts
	lv_grad_init_stops(&wall_grad, top, opas, top_fracs, 2);
	lv_grad_vertical_init(&wall_grad);
	lv_grad_init_stops(&wall_grad_low, low, opas, fracs, 2);
	lv_grad_vertical_init(&wall_grad_low);
	lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad(root, &wall_grad, 0);
	lv_obj_set_style_bg_opa(wall_low, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad(wall_low, &wall_grad_low, 0);
	lv_obj_invalidate(root);
}

// Thresholds 0..7 (a red or blue step is 8 levels; green's is 4, so half).
static const uint8_t BAYER[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};

static inline void rgb565_split(uint16_t c, int *r, int *g, int *b) {
	*r = (c >> 11) & 0x1F;
	*g = (c >> 5) & 0x3F;
	*b = c & 0x1F;
}

// The cover, tiny, blurred and toned down, stretched over the screen. Done
// once per cover; drawing it after that is a plain copy.
static bool wallpaper_make_cover(void) {
	cover_image_t img;
	uint64_t id = 0;
	if (!player_cover_copy(WALL_SRC, &img, &id)) {
		return false;
	}
	if ((int)img.dsc.header.w != WALL_SRC || (int)img.dsc.header.h != WALL_SRC) {
		cover_free(&img);
		return false;
	}
	// Into 8-bit channels at 0..255, then two box blurs.
	static int src[WALL_SRC][WALL_SRC][3], tmp[WALL_SRC][WALL_SRC][3];
	int stride = img.dsc.header.stride ? (int)img.dsc.header.stride / 2 : WALL_SRC;
	const uint16_t *px = (const uint16_t *)img.pixels;
	for (int y = 0; y < WALL_SRC; y++) {
		for (int x = 0; x < WALL_SRC; x++) {
			int r, g, b;
			rgb565_split(px[y * stride + x], &r, &g, &b);
			src[y][x][0] = r * 255 / 31;
			src[y][x][1] = g * 255 / 63;
			src[y][x][2] = b * 255 / 31;
		}
	}
	cover_free(&img);
	for (int pass = 0; pass < 3; pass++) {
		for (int y = 0; y < WALL_SRC; y++) {
			for (int x = 0; x < WALL_SRC; x++) {
				for (int c = 0; c < 3; c++) {
					int sum = 0, n = 0;
					for (int dy = -1; dy <= 1; dy++) {
						for (int dx = -1; dx <= 1; dx++) {
							int yy = y + dy, xx = x + dx;
							if (yy >= 0 && yy < WALL_SRC && xx >= 0 && xx < WALL_SRC) {
								sum += src[yy][xx][c];
								n++;
							}
						}
					}
					tmp[y][x][c] = sum / n;
				}
			}
		}
		memcpy(src, tmp, sizeof(src));
	}

	if (!wall_buf) {
		wall_buf = malloc((size_t)W * H * 2);
		if (!wall_buf) {
			return false;
		}
	}
	// The middle of the square, cut to the screen's shape, sampled
	// bilinearly in 16.16 fixed point.
	int span_x = WALL_SRC * W / H; // the width of the square that is shown
	if (span_x > WALL_SRC) {
		span_x = WALL_SRC;
	}
	int32_t x0 = (int32_t)((WALL_SRC - span_x) << 16) / 2;
	int32_t step_x = (int32_t)(((int64_t)span_x << 16) / W);
	int32_t step_y = (int32_t)(((int64_t)WALL_SRC << 16) / H);
	for (int y = 0; y < H; y++) {
		int32_t fy = y * step_y + step_y / 2 - 32768;
		if (fy < 0) {
			fy = 0;
		}
		int y1 = fy >> 16, y2 = y1 + 1 < WALL_SRC ? y1 + 1 : y1;
		int wy = (fy >> 8) & 0xFF;
		// Darker at the top, under the status bar, and a little at the dock.
		int shade = 150 - (y < 120 ? (120 - y) / 3 : 0);
		uint16_t *row = wall_buf + (size_t)y * W;
		for (int x = 0; x < W; x++) {
			int32_t fx = x0 + x * step_x + step_x / 2 - 32768;
			if (fx < 0) {
				fx = 0;
			}
			int x1 = fx >> 16, x2 = x1 + 1 < WALL_SRC ? x1 + 1 : x1;
			int wx = (fx >> 8) & 0xFF;
			int ch[3];
			// A 4 x 4 ordered dither under the 5/6-bit cut, so the smooth
			// blur does not come out as rings of flat colour.
			int d = BAYER[y & 3][x & 3];
			for (int c = 0; c < 3; c++) {
				int top = src[y1][x1][c] * (256 - wx) + src[y1][x2][c] * wx;
				int bot = src[y2][x1][c] * (256 - wx) + src[y2][x2][c] * wx;
				int v = (top * (256 - wy) + bot * wy) >> 16;
				v = v * shade / 256 + (c == 1 ? d / 2 : d);
				ch[c] = v > 255 ? 255 : v;
			}
			row[x] = (uint16_t)(((ch[0] >> 3) << 11) | ((ch[1] >> 2) << 5) | (ch[2] >> 3));
		}
	}
	memset(&wall_dsc, 0, sizeof(wall_dsc));
	wall_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	wall_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
	wall_dsc.header.w = (uint32_t)W;
	wall_dsc.header.h = (uint32_t)H;
	wall_dsc.header.stride = (uint32_t)W * 2;
	wall_dsc.data = (const uint8_t *)wall_buf;
	wall_dsc.data_size = (uint32_t)W * H * 2;
	lv_image_cache_drop(&wall_dsc);
	lv_image_set_src(wall_img, &wall_dsc);
	lv_obj_set_hidden(wall_img, false);
	lv_obj_invalidate(wall_img);
	return true;
}

static void wallpaper_cover_dirty(void) { wall_cover_dirty = true; }

static bool on_screen(void) { return active && root && lv_screen_active() == menu_screen; }

static void wallpaper_update_cover(void) {
	if (wall != SB_WALL_COVER || !wall_cover_dirty || !on_screen()) {
		return;
	}
	if (!w_cover_shown) {
		lv_obj_set_hidden(wall_img, true); // nothing playing: the gradient
		wall_cover_dirty = false;
		return;
	}
	if (wallpaper_make_cover()) {
		wall_cover_dirty = false;
	}
}

static void wallpaper_apply(void) {
	if (theme_eink_mode()) {
		// Paper: no gradient, no cover, nothing for the dots to work on.
		lv_obj_set_style_bg_grad(root, NULL, 0);
		lv_obj_set_style_bg_color(root, theme()->screen_bg, 0);
		lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_opa(wall_low, LV_OPA_TRANSP, 0);
		lv_obj_set_style_bg_grad(wall_low, NULL, 0);
		lv_obj_set_hidden(wall_img, true);
		lv_image_set_src(wall_img, NULL);
		free(wall_buf);
		wall_buf = NULL;
		lv_obj_invalidate(root);
		return;
	}
	wallpaper_gradient(wall);
	if (wall == SB_WALL_COVER) {
		wall_cover_dirty = true;
		wallpaper_update_cover();
	} else {
		lv_obj_set_hidden(wall_img, true);
		lv_image_set_src(wall_img, NULL);
		free(wall_buf);
		wall_buf = NULL;
	}
}

sb_wallpaper_t springboard_wallpaper(void) {
	// From the config: the settings page asks before the home is built.
	long saved = config_get_int("ui", "sb_wallpaper", SB_WALL_DUSK);
	return saved >= 0 && saved < SB_WALL_COUNT ? (sb_wallpaper_t)saved : SB_WALL_DUSK;
}

void springboard_set_wallpaper(sb_wallpaper_t w) {
	if (w < 0 || w >= SB_WALL_COUNT) {
		return;
	}
	wall = w;
	config_set_int("ui", "sb_wallpaper", w);
	config_save();
	if (root) {
		wallpaper_apply();
	}
}

// ---------------------------------------------------------------------------
// Coming and going
// ---------------------------------------------------------------------------

static lv_timer_t *poll_timer;

static void poll_cb(lv_timer_t *t) {
	(void)t;
	if (!on_screen()) {
		return;
	}
	widget_refresh(false);
	wallpaper_update_cover();
}

static void screen_cb(lv_event_t *e) {
	if (!active) {
		return;
	}
	if (lv_event_get_code(e) == LV_EVENT_SCREEN_LOADED) {
		widget_refresh(true);
		wallpaper_update_cover();
		lv_timer_resume(poll_timer);
	} else {
		// Leaving: whatever was being arranged is put down where it is.
		if (fo_overlay) {
			folder_close();
		}
		edit_end();
		lv_timer_pause(poll_timer);
	}
}

static lv_obj_t *plain(lv_obj_t *parent) {
	lv_obj_t *o = lv_obj_create(parent);
	lv_obj_remove_style_all(o);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	return o;
}

// The caption's two lines, and the icon placed so that icon and caption sit
// in the middle of the cell together.
static void caption_geometry(void) {
	label_h = 2 * (int)lv_font_get_line_height(&LABEL_FONT) + LABEL_LINE_SPACE + LABEL_PAD;
	icon_y = (cell_h - (ICON_PX + LABEL_GAP + label_h)) / 2;
	if (icon_y < 0) {
		icon_y = 0; // large text: the caption may reach a little under the cell
	}
}

// Settings -> Appearance -> Text size changed the caption font.
static void fonts_changed(void) {
	if (!root) {
		return;
	}
	caption_geometry();
	for (int c = 0; c <= APP_COUNT; c++) {
		lv_obj_t *cell = cell_of(code_at(c));
		if (cell) {
			cell_geometry(cell);
		}
	}
	layout_all(false);
}

void springboard_init(gui_config_t *config, lv_obj_t *screen) {
	cfg = config;
	menu_screen = screen;
	W = (int)cfg->screen_width;
	H = (int)cfg->screen_height;

	// Every row is the same height and every icon at the same place in its
	// row, with room under it for a caption of two lines; a one-line caption
	// leaves the second empty. The spare height goes above and below evenly.
	dock_h = 112;
	dock_x = 12;
	dock_w = W - 24;
	dock_y = H - 8 - dock_h;
	dots_y = dock_y - 16;
	grid_y = cfg->top_bar_height;
	grid_h = dots_y - 4 - grid_y;
	cell_w = (W - 2 * SIDE) / COLS;
	cell_h = grid_h / ROWS;
	caption_geometry();

	long saved = config_get_int("ui", "sb_wallpaper", SB_WALL_DUSK);
	wall = saved >= 0 && saved < SB_WALL_COUNT ? (sb_wallpaper_t)saved : SB_WALL_DUSK;

	root = plain(screen);
	lv_obj_set_size(root, W, H);
	lv_obj_set_hidden(root, true);

	// The root's gradient runs over the top part only; the rest is this one's.
	wall_low = plain(root);
	lv_obj_set_pos(wall_low, 0, H * WALL_SPLIT / 255);
	lv_obj_set_size(wall_low, W, H - H * WALL_SPLIT / 255);

	wall_img = lv_image_create(root);
	lv_obj_set_pos(wall_img, 0, 0);
	lv_obj_set_hidden(wall_img, true);
	lv_obj_set_clickable(wall_img, false);

	holder = plain(root);
	lv_obj_set_hidden(holder, true);

	scroller = lv_obj_create(root);
	lv_obj_remove_style_all(scroller);
	lv_obj_set_pos(scroller, 0, grid_y);
	lv_obj_set_size(scroller, W, grid_h);
	lv_obj_set_scroll_dir(scroller, LV_DIR_HOR);
	lv_obj_set_scroll_snap_x(scroller, LV_SCROLL_SNAP_START);
	lv_obj_set_scroll_one(scroller, true);
	lv_obj_set_scrollbar_mode(scroller, LV_SCROLLBAR_MODE_OFF);
	lv_obj_set_clickable(scroller, true);
	lv_obj_add_event_cb(scroller, scroll_cb, LV_EVENT_SCROLL, NULL);
	lv_obj_add_event_cb(scroller, scroll_cb, LV_EVENT_SCROLL_END, NULL);
	lv_obj_add_event_cb(scroller, snap_speed_cb, LV_EVENT_SCROLL_BEGIN, NULL);
	lv_obj_add_event_cb(scroller, background_tap_cb, LV_EVENT_SHORT_CLICKED, NULL);
	for (int p = 0; p < MAX_PAGES; p++) {
		page_obj[p] = plain(scroller);
		lv_obj_set_pos(page_obj[p], p * W, 0);
		lv_obj_set_size(page_obj[p], W, grid_h);
		lv_obj_set_snappable(page_obj[p], true);
	}
	widget_build(page_obj[0]);

	dots_box = plain(root);
	lv_obj_set_size(dots_box, W, 12);
	lv_obj_set_pos(dots_box, 0, dots_y);
	lv_obj_set_flex_flow(dots_box, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(dots_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(dots_box, 12, 0);
	for (int p = 0; p < MAX_PAGES; p++) {
		dot[p] = plain(dots_box);
		lv_obj_set_size(dot[p], 9, 9);
		lv_obj_set_style_radius(dot[p], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(dot[p], sb_ink(), 0);
	}

	// While editing: + (icons that are on no page) and Done, side by side at the
	// top left, where the status bar is (it steps aside while editing, as on a
	// phone). Short enough to stay above the first row's badges, which reach up
	// into that strip, so they cover nothing: not a badge, not an icon, not the
	// dock.
	int btn_h = EDIT_BTN_H, btn_y = EDIT_BTN_Y;
	add_btn = lv_obj_create(root);
	lv_obj_remove_style_all(add_btn);
	lv_obj_set_size(add_btn, EDIT_ADD_W, btn_h);
	lv_obj_set_pos(add_btn, SIDE, btn_y);
	lv_obj_set_style_radius(add_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(add_btn, sb_ink(), 0);
	sb_panel(add_btn, 90);
	lv_obj_set_style_bg_opa(add_btn, 150, LV_STATE_PRESSED);
	lv_obj_set_scrollable(add_btn, false);
	lv_obj_add_event_cb(add_btn, add_cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_t *plus = lv_image_create(add_btn);
	lv_image_set_src(plus, &icon_plus);
	lv_obj_set_style_image_recolor(plus, sb_ink(), 0);
	lv_obj_set_style_image_recolor_opa(plus, LV_OPA_COVER, 0);
	lv_obj_center(plus);
	lv_obj_set_hidden(add_btn, true);

	done_btn = lv_obj_create(root);
	lv_obj_remove_style_all(done_btn);
	lv_obj_set_style_radius(done_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(done_btn, sb_ink(), 0);
	sb_panel(done_btn, 90);
	lv_obj_set_style_bg_opa(done_btn, 150, LV_STATE_PRESSED);
	lv_obj_set_scrollable(done_btn, false);
	lv_obj_add_event_cb(done_btn, done_cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_t *done_label = lv_label_create(done_btn);
	lv_label_set_text(done_label, tr("done"));
	lv_obj_set_style_text_font(done_label, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(done_label, sb_ink(), 0);
	lv_obj_center(done_label);
	// As wide as its word (translations run longer).
	lv_point_t done_size;
	lv_text_get_size(&done_size, tr("done"), &font_ui_20_bold, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_obj_set_size(done_btn, done_size.x + 32, btn_h);
	lv_obj_set_pos(done_btn, SIDE + EDIT_ADD_W + EDIT_BTN_GAP, btn_y);
	lv_obj_set_hidden(done_btn, true);

	dock_bg = plain(root);
	lv_obj_set_pos(dock_bg, dock_x, dock_y);
	lv_obj_set_size(dock_bg, dock_w, dock_h);
	lv_obj_set_style_radius(dock_bg, 32, 0);
	lv_obj_set_style_bg_color(dock_bg, sb_ink(), 0);
	sb_panel(dock_bg, 56);

	for (int i = 0; i < APP_COUNT; i++) {
		app_cell[i] = make_cell((int16_t)i);
	}
	folder_cell = make_cell(FOLDER_CODE);

	model_load(false);
	pages_changed();
	layout_all(false);

	fonts_register_change(fonts_changed);

	poll_timer = lv_timer_create(poll_cb, POLL_MS, NULL);
	lv_timer_pause(poll_timer);
	lv_obj_add_event_cb(screen, screen_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(screen, screen_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);
	sb_ink_was = sb_ink();
	theme_register_refresh(sb_ink_refresh);
}

// Every colour the home set to the old ink, set to the new one.

static void sb_ink_swap(lv_obj_t *obj, lv_color_t from, lv_color_t to) {
	static const lv_style_prop_t PROPS[] = {LV_STYLE_TEXT_COLOR, LV_STYLE_BG_COLOR, LV_STYLE_IMAGE_RECOLOR};
	static const lv_style_selector_t SELS[] = {0, LV_STATE_PRESSED, LV_STATE_DISABLED};
	for (size_t i = 0; i < sizeof(PROPS) / sizeof(PROPS[0]); i++) {
		for (size_t k = 0; k < sizeof(SELS) / sizeof(SELS[0]); k++) {
			lv_style_value_t v;
			if (lv_obj_get_local_style_prop(obj, PROPS[i], &v, SELS[k]) == LV_STYLE_RES_FOUND &&
				lv_color_eq(v.color, from)) {
				v.color = to;
				lv_obj_set_local_style_prop(obj, PROPS[i], v, SELS[k]);
			}
		}
	}
	uint32_t n = lv_obj_get_child_count(obj);
	for (uint32_t c = 0; c < n; c++) {
		sb_ink_swap(lv_obj_get_child(obj, (int32_t)c), from, to);
	}
}

static void sb_ink_refresh(void) {
	if (!root) {
		return;
	}
	lv_color_t now = sb_ink();
	for (int i = 0; i < SB_PANELS; i++) {
		if (sb_panels[i].obj) {
			sb_panel_paint(sb_panels[i].obj, sb_panels[i].opa);
		}
	}
	if (!lv_color_eq(now, sb_ink_was)) {
		sb_ink_swap(menu_screen, sb_ink_was, now);
		sb_ink_was = now;
	}
	if (active) {
		topbar_tint_clear_on_screen(menu_screen, true, now);
		wallpaper_apply();
	}
}

void springboard_set_active(bool on) {
	if (!root) {
		return;
	}
	active = on;
	lv_obj_set_hidden(root, !on);
	topbar_tint_clear_on_screen(menu_screen, on, sb_ink());
	if (on) {
		wallpaper_apply();
		widget_refresh(true);
		if (lv_screen_active() == menu_screen) {
			topbar_page_shown(menu_screen);
			lv_timer_resume(poll_timer);
		}
	} else {
		if (fo_overlay) {
			folder_close();
		}
		edit_end();
		lv_timer_pause(poll_timer);
		lv_obj_set_hidden(wall_img, true);
		lv_image_set_src(wall_img, NULL);
		free(wall_buf);
		wall_buf = NULL;
	}
}

bool springboard_active(void) { return active; }

void springboard_home_swipe(void) {
	if (!root || !active) {
		return;
	}
	if (fo_overlay) {
		folder_close();
	} else if (editing) {
		edit_end();
	} else {
		lv_obj_scroll_to_x(scroller, 0, LV_ANIM_ON);
	}
}

void springboard_reset_layout(void) {
	if (!root) {
		return;
	}
	if (fo_overlay) {
		folder_close();
	}
	edit_end();
	model_load(true);
	pages_changed();
	layout_all(false);
	lv_obj_scroll_to_x(scroller, 0, LV_ANIM_OFF);
	model_save();
}
