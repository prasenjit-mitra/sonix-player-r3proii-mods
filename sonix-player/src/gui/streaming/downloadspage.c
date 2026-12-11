// The Subsonic downloads, for listening offline -- see downloadspage.h.
#include "downloadspage.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/popover.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/core/lang.h"
#include "src/system/device/system.h"
#include "src/system/playback/device_state.h"
#include "src/system/streaming/subsonicdl.h"

#define SETS_MAX 200
#define TRACKS_MAX 2000

lv_obj_t *downloads_screen;

static gui_config_t *config;
static lv_obj_t *main_container;
static lv_obj_t *tracks_screen;
static lv_obj_t *tracks_container;
static lv_obj_t *tracks_title;
static char tracks_set[SUBSONICDL_KEY_MAX]; // the set the track page shows, "" every track

// What the pages show, read again at every rebuild.
static subsonicdl_set_t albums[SETS_MAX], playlists[SETS_MAX];
static int album_count, playlist_count;
static subsonicdl_track_t *tracks; // TRACKS_MAX of them, allocated at init
static int track_count;

// Select mode: the rows tick instead of opening, and a bar at the bottom
// deletes what is ticked. One page selects at a time.
static bool selecting;
static lv_obj_t *selecting_screen;
static char (*picked)[SUBSONICDL_KEY_MAX]; // TRACKS_MAX keys
static int picked_count;
static lv_obj_t *main_bar, *tracks_bar;

static char menu_key[SUBSONICDL_KEY_MAX];
static bool menu_is_set;

static void rebuild_main(void);
static void rebuild_tracks(void);

// ---------------------------------------------------------------------------
// picking
// ---------------------------------------------------------------------------

static bool is_picked(const char *key) {
	for (int i = 0; i < picked_count; i++) {
		if (strcmp(picked[i], key) == 0) {
			return true;
		}
	}
	return false;
}

static void toggle_pick(const char *key) {
	for (int i = 0; i < picked_count; i++) {
		if (strcmp(picked[i], key) == 0) {
			memmove(picked[i], picked[i + 1], (size_t)(picked_count - i - 1) * SUBSONICDL_KEY_MAX);
			picked_count--;
			return;
		}
	}
	if (picked_count < TRACKS_MAX) {
		snprintf(picked[picked_count++], SUBSONICDL_KEY_MAX, "%s", key);
	}
}

static void bar_refresh(lv_obj_t *bar) {
	if (!bar) {
		return;
	}
	bool show = selecting && selecting_screen == lv_obj_get_screen(bar);
	lv_obj_set_hidden(bar, !show);
	if (show) {
		char text[64];
		snprintf(text, sizeof(text), tr("navidrome_dl_delete_n"), picked_count);
		lv_label_set_text(lv_obj_get_child(bar, 0), text);
		lv_obj_set_style_bg_opa(bar, picked_count > 0 ? LV_OPA_COVER : LV_OPA_50, 0);
	}
}

static void select_set(lv_obj_t *screen, bool on) {
	selecting = on;
	selecting_screen = on ? screen : NULL;
	picked_count = 0;
	if (screen == downloads_screen) {
		rebuild_main();
	} else {
		rebuild_tracks();
	}
}

static void select_cb(lv_event_t *e) {
	lv_obj_t *screen = lv_obj_get_screen(lv_event_get_current_target(e));
	select_set(screen, !(selecting && selecting_screen == screen));
}

static void do_delete_picked(void *user) {
	bool sets = (bool)(intptr_t)user;
	for (int i = 0; i < picked_count; i++) {
		if (sets) {
			subsonicdl_remove_set(picked[i]);
		} else {
			subsonicdl_remove_track(picked[i]);
		}
	}
	toast_success("navidrome_dl_deleted");
	select_set(selecting_screen, false);
}

static void delete_picked_cb(lv_event_t *e) {
	(void)e;
	if (picked_count == 0) {
		return;
	}
	bool sets = selecting_screen == downloads_screen;
	char message[128];
	snprintf(message, sizeof(message), tr("navidrome_dl_delete_n_note"), picked_count);
	confirm_show("delete", message, "delete", do_delete_picked, (void *)(intptr_t)sets);
}

// The red "Delete (n)" across the bottom while selecting.
static lv_obj_t *make_bar(lv_obj_t *screen) {
	lv_obj_t *bar = lv_btn_create(screen);
	lv_obj_set_size(bar, config->screen_width - 2 * config->padding, 60);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -config->padding);
	lv_obj_set_style_radius(bar, 30, 0);
	lv_obj_set_style_bg_color(bar, lv_color_hex(0xE53935), 0);
	lv_obj_set_style_shadow_width(bar, 0, 0);
	lv_obj_add_event_cb(bar, delete_picked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *label = lv_label_create(bar);
	lv_obj_set_style_text_font(label, &font_ui_22_bold, 0);
	lv_obj_set_style_text_color(label, lv_color_white(), 0);
	lv_obj_center(label);
	lv_obj_set_hidden(bar, true);
	return bar;
}

// ---------------------------------------------------------------------------
// rows
// ---------------------------------------------------------------------------

typedef void (*open_fn)(int index);

typedef struct {
	char key[SUBSONICDL_KEY_MAX];
	bool set;
	open_fn open;
	int index;
} row_info_t;

static void row_info_free_cb(lv_event_t *e) { free(lv_event_get_user_data(e)); }

static void row_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	row_info_t *info = lv_event_get_user_data(e);
	if (selecting) {
		toggle_pick(info->key);
		if (selecting_screen == downloads_screen) {
			rebuild_main();
		} else {
			rebuild_tracks();
		}
		return;
	}
	if (info->open) {
		info->open(info->index);
	}
}

static void do_delete_one(void *user) {
	(void)user;
	if (menu_is_set) {
		subsonicdl_remove_set(menu_key);
	} else {
		subsonicdl_remove_track(menu_key);
	}
	toast_success("navidrome_dl_deleted");
	rebuild_main();
	rebuild_tracks();
}

static void ask_delete_one(void *user) {
	(void)user;
	confirm_show("delete", tr(menu_is_set ? "navidrome_dl_delete_set_note" : "navidrome_dl_delete_track_note"), "delete", do_delete_one, NULL);
}

static void row_menu_cb(lv_event_t *e) {
	lv_event_stop_bubbling(e);
	if (switcher_back_drag_active() || selecting) {
		return;
	}
	row_info_t *info = lv_event_get_user_data(e);
	snprintf(menu_key, sizeof(menu_key), "%s", info->key);
	menu_is_set = info->set;
	popover_item_t items[] = {{"delete", ask_delete_one, NULL, false}};
	popover_show(lv_event_get_current_target(e), items, 1);
}

// A row: a tick in select mode, the name and a line under it, and a ⋮ that
// offers deleting it. `dim` for a track still to download.
static void add_row(lv_obj_t *parent, const char *key, bool set, const char *name, const char *line, bool dim,
					open_fn open, int index) {
	row_info_t *info = calloc(1, sizeof(*info));
	if (!info) {
		return;
	}
	snprintf(info->key, sizeof(info->key), "%s", key);
	info->set = set;
	info->open = open;
	info->index = index;

	lv_obj_t *row = lv_obj_create(parent);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_add_style(row, &theme_style_card, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_radius(row, 12, 0);
	lv_obj_set_style_border_width(row, 0, 0);
	lv_obj_set_style_shadow_width(row, 0, 0);
	lv_obj_set_style_pad_ver(row, 10, 0);
	lv_obj_set_style_pad_left(row, 16, 0);
	lv_obj_set_style_pad_right(row, 4, 0);
	lv_obj_set_style_pad_column(row, 12, 0);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_clickable(row, true);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_add_event_cb(row, row_cb, LV_EVENT_CLICKED, info);
	lv_obj_add_event_cb(row, row_info_free_cb, LV_EVENT_DELETE, info);

	if (selecting && key[0]) {
		lv_obj_t *tick = lv_image_create(row);
		bool on = is_picked(key);
		lv_image_set_src(tick, on ? &icon_circle_check : &icon_select_mode);
		lv_obj_set_style_image_recolor(tick, on ? theme()->accent : theme()->text_secondary, 0);
		lv_obj_set_style_image_recolor_opa(tick, LV_OPA_COVER, 0);
		lv_obj_set_clickable(tick, false);
	}

	lv_obj_t *col = lv_obj_create(row);
	lv_obj_remove_style_all(col);
	lv_obj_set_flex_grow(col, 1);
	lv_obj_set_height(col, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 2, 0);
	lv_obj_set_clickable(col, false);
	lv_obj_t *title = lv_label_create(col);
	lv_obj_set_width(title, lv_pct(100));
	lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
	lv_label_set_text(title, name);
	lv_obj_add_style(title, dim ? &theme_style_text_dim : &theme_style_text, 0);
	lv_obj_set_style_text_font(title, &font_ui_22, 0);
	if (line && line[0]) {
		lv_obj_t *under = lv_label_create(col);
		lv_obj_set_width(under, lv_pct(100));
		lv_label_set_long_mode(under, LV_LABEL_LONG_DOT);
		lv_label_set_text(under, line);
		lv_obj_add_style(under, &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(under, &font_ui_18, 0);
	}

	if (key[0] && !selecting) {
		lv_obj_t *dots = lv_btn_create(row);
		lv_obj_set_size(dots, 48, 48);
		lv_obj_set_style_bg_opa(dots, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(dots, 0, 0);
		lv_obj_set_style_shadow_width(dots, 0, 0);
		lv_obj_set_event_bubble(dots, false);
		lv_obj_add_event_cb(dots, row_menu_cb, LV_EVENT_CLICKED, info);
		lv_obj_t *glyph = lv_image_create(dots);
		lv_image_set_src(glyph, &icon_ellipsis_vertical);
		lv_obj_add_style(glyph, &theme_style_icon, 0);
		lv_obj_center(glyph);
	}
}

static void note(lv_obj_t *parent, const char *text) {
	lv_obj_t *label = lv_label_create(parent);
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_add_style(label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(label, &font_ui_20, 0);
	lv_obj_set_style_pad_top(label, 8, 0);
	lv_label_set_text(label, text);
}

static void duration_text(int seconds, char *out, size_t size) {
	if (seconds <= 0) {
		out[0] = '\0';
	} else if (seconds >= 3600) {
		snprintf(out, size, "%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
	} else {
		snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);
	}
}

// ---------------------------------------------------------------------------
// the track page: a set's tracks, or every one
// ---------------------------------------------------------------------------

static void play_track(int index) {
	if (index < 0 || index >= track_count || !tracks[index].done) {
		return;
	}
	// The downloaded ones of the list, from the one tapped: played as files.
	static const char *paths[TRACKS_MAX];
	int n = 0, start = 0;
	for (int i = 0; i < track_count; i++) {
		if (!tracks[i].done) {
			continue;
		}
		if (i == index) {
			start = n;
		}
		paths[n++] = tracks[i].path;
	}
	device_state_play_list(paths, n, start);
	player_sheet_open(true);
}

static void rebuild_tracks(void) {
	if (!tracks_container) {
		return;
	}
	lv_obj_clean(tracks_container);
	track_count = subsonicdl_tracks(tracks_set[0] ? tracks_set : NULL, tracks, TRACKS_MAX);
	if (track_count == 0) {
		note(tracks_container, tr("navidrome_dl_empty"));
	}
	char pending_now[SUBSONICDL_TITLE_MAX];
	subsonicdl_pending(pending_now, sizeof(pending_now));
	for (int i = 0; i < track_count; i++) {
		const subsonicdl_track_t *t = &tracks[i];
		char line[320], length[16];
		duration_text(t->duration, length, sizeof(length));
		if (!t->done) {
			snprintf(line, sizeof(line), "%s", tr(strcmp(pending_now, t->title) == 0 ? "navidrome_dl_downloading" : "navidrome_dl_waiting"));
		} else if (tracks_set[0]) {
			snprintf(line, sizeof(line), "%s \xC2\xB7 %s", t->artist, length);
		} else {
			snprintf(line, sizeof(line), "%s \xC2\xB7 %s \xC2\xB7 %s", t->artist, length, t->server);
		}
		add_row(tracks_container, t->key, false, t->title, line, !t->done, play_track, i);
	}
	if (selecting && selecting_screen == tracks_screen) {
		lv_obj_t *space = lv_obj_create(tracks_container); // room above the bar
		lv_obj_remove_style_all(space);
		lv_obj_set_size(space, 10, 80);
	}
	bar_refresh(tracks_bar);
}

static void tracks_open(const char *set_key, const char *title) {
	snprintf(tracks_set, sizeof(tracks_set), "%s", set_key ? set_key : "");
	lv_label_set_text(tracks_title, title);
	selecting = false;
	picked_count = 0;
	rebuild_tracks();
	switch_screen(tracks_screen);
}

// ---------------------------------------------------------------------------
// the main page
// ---------------------------------------------------------------------------

static void open_album(int index) {
	if (index >= 0 && index < album_count) {
		tracks_open(albums[index].key, albums[index].title);
	}
}

static void open_playlist(int index) {
	if (index >= 0 && index < playlist_count) {
		tracks_open(playlists[index].key, playlists[index].title);
	}
}

static void open_all(int index) {
	(void)index;
	tracks_open(NULL, tr("navidrome_dl_all_songs"));
}

static void cancel_cb(lv_event_t *e) {
	(void)e;
	subsonicdl_cancel();
	toast_plain("navidrome_dl_cancelled");
	rebuild_main();
}

static void add_sets(const char *heading, const subsonicdl_set_t *list, int n, open_fn open) {
	if (n == 0) {
		return;
	}
	settingsrow_heading(main_container, heading);
	for (int i = 0; i < n; i++) {
		char line[400];
		if (list[i].done < list[i].count) {
			snprintf(line, sizeof(line), "%s \xC2\xB7 %s \xC2\xB7 %d / %d", list[i].artist, list[i].server, list[i].done, list[i].count);
		} else {
			char count[48];
			snprintf(count, sizeof(count), tr(list[i].count == 1 ? "playlist_track_2" : "playlist_tracks"), list[i].count);
			snprintf(line, sizeof(line), "%s \xC2\xB7 %s \xC2\xB7 %s", list[i].artist, list[i].server, count);
		}
		add_row(main_container, list[i].key, true, list[i].title, line, false, open, i);
	}
}

static void rebuild_main(void) {
	if (!main_container) {
		return;
	}
	lv_obj_clean(main_container);
	album_count = subsonicdl_sets(SUBSONICDL_ALBUM, albums, SETS_MAX);
	playlist_count = subsonicdl_sets(SUBSONICDL_PLAYLIST, playlists, SETS_MAX);
	int total = subsonicdl_track_count();

	char now[SUBSONICDL_TITLE_MAX];
	int pending = subsonicdl_pending(now, sizeof(now));
	if (pending > 0 && !selecting) {
		char text[256];
		snprintf(text, sizeof(text), tr("navidrome_dl_progress"), now[0] ? now : "...", pending);
		note(main_container, text);
		settingsrow_action(main_container, "navidrome_dl_cancel", cancel_cb, NULL);
	}

	if (total == 0 && pending == 0) {
		note(main_container, tr("navidrome_dl_empty"));
	}
	if (total > 0 && !selecting) {
		char text[96];
		snprintf(text, sizeof(text), "%s (%d)", tr("navidrome_dl_all_songs"), total);
		add_row(main_container, "", false, text, NULL, false, open_all, 0);
	}
	add_sets(tr("albums"), albums, album_count, open_album);
	add_sets(tr("playlists"), playlists, playlist_count, open_playlist);
	if (selecting && selecting_screen == downloads_screen) {
		lv_obj_t *space = lv_obj_create(main_container);
		lv_obj_remove_style_all(space);
		lv_obj_set_size(space, 10, 80);
	}
	bar_refresh(main_bar);
}

// The download thread finished something: read again, unless the user is
// ticking rows (the list would move under the finger).
static void changed_async(void *user) {
	(void)user;
	if (selecting) {
		return;
	}
	lv_obj_t *active = lv_screen_active();
	if (active == downloads_screen) {
		rebuild_main();
	} else if (active == tracks_screen) {
		rebuild_tracks();
	}
}

static void changed_cb(void) { gui_post(changed_async, NULL); }

void downloadspage_open(void) {
	subsonicdl_set_root(storage_sd_root());
	selecting = false;
	picked_count = 0;
	rebuild_main();
	switch_screen(downloads_screen);
}

static lv_obj_t *corner(lv_obj_t *screen, const lv_image_dsc_t *glyph, lv_event_cb_t cb) {
	lv_obj_t *button = lv_btn_create(screen);
	lv_obj_set_size(button, 56, 56);
	lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(button, 0, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -config->padding, config->padding + config->top_bar_height);
	lv_obj_t *icon = lv_image_create(button);
	lv_image_set_src(icon, glyph);
	lv_obj_add_style(icon, &theme_style_icon, 0);
	lv_obj_center(icon);
	lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, NULL);
	return button;
}

void downloadspage_init(gui_config_t *cfg) {
	config = cfg;
	tracks = calloc(TRACKS_MAX, sizeof(*tracks));
	picked = calloc(TRACKS_MAX, sizeof(*picked));

	downloads_screen = lv_obj_create(NULL);
	main_container = settingsrow_page(downloads_screen, cfg, "navidrome_downloads");
	corner(downloads_screen, &icon_select_mode, select_cb);
	main_bar = make_bar(downloads_screen);
	switcher_attach_back_gesture(downloads_screen);
	player_sheet_attach_drag(downloads_screen, true);
	player_sheet_attach_drag(main_container, true);

	tracks_screen = lv_obj_create(NULL);
	tracks_container = settingsrow_page(tracks_screen, cfg, "navidrome_downloads");
	tracks_title = settingsrow_page_title(tracks_screen);
	corner(tracks_screen, &icon_select_mode, select_cb);
	tracks_bar = make_bar(tracks_screen);
	switcher_attach_back_gesture(tracks_screen);
	player_sheet_attach_drag(tracks_screen, true);
	player_sheet_attach_drag(tracks_container, true);

	subsonicdl_set_root(storage_sd_root());
	subsonicdl_set_changed_cb(changed_cb);
}
