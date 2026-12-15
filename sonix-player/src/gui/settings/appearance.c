#include "appearance.h"

#include <stdint.h>

#include "lvgl/lvgl.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/bootlogopage.h"
#include "src/gui/shell/corners.h"
#include "src/gui/shell/eink.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/springboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"

lv_obj_t *appearance_screen;

static lv_obj_t *btn_dark;
static lv_obj_t *btn_light;
static lv_obj_t *btn_clock[4]; // left / centre / right / hidden
static lv_obj_t *btn_accent[THEME_ACCENT_COUNT]; // the coloured circles
static lv_obj_t *tint_toggle;
static lv_obj_t *battery_percent_toggle;
static lv_obj_t *statusbar_always_toggle;
static lv_obj_t *rounded_corners_toggle;
static lv_obj_t *text_size_pill[2]; // normal / large
static lv_obj_t *font_pill[2];		// the player's own / Roboto
static lv_obj_t *eink_pill[EINK_MODE_COUNT]; // off / greyscale / colour (ours)
// What the e-ink look sets aside while it is on, greyed out then since
// changing it would change nothing on screen: the theme and the tint always,
// the accent on the greyscale panel, where it is ink like the rest.
static lv_obj_t *theme_card;
static lv_obj_t *accent_card_obj;
static lv_obj_t *tint_card;
static lv_obj_t *tint_note_obj;
// The status bar draws the battery either way; this setting is only about the
// number beside it, and is on by default.
static void battery_percent_cb(lv_event_t *e) {
	(void)e;
	bool shown = lv_obj_has_state(battery_percent_toggle, LV_STATE_CHECKED);
	topbar_set_battery_percent(shown);
	config_set_int("screen", "battery_percent", shown ? 1 : 0);
	config_save();
}

static void statusbar_always_cb(lv_event_t *e) {
	(void)e;
	bool on = lv_obj_has_state(statusbar_always_toggle, LV_STATE_CHECKED);
	player_set_statusbar_always(on);
	config_set_int("screen", "statusbar_always", on ? 1 : 0);
	config_save();
}

static void rounded_corners_cb(lv_event_t *e) {
	(void)e;
	corners_set_enabled(lv_obj_has_state(rounded_corners_toggle, LV_STATE_CHECKED));
}

// The e-ink look (eink.h): off, a greyscale reader's screen or a colour one.
static void refresh_eink_pills(void) {
	for (int i = 0; i < EINK_MODE_COUNT; i++) {
		if (eink_pill[i]) {
			settingsrow_pill_active(eink_pill[i], theme_eink_mode() == i);
		}
	}
}

// Greyed out and deaf to taps while it has no effect.
static void set_inert(lv_obj_t *obj, bool inert) {
	if (!obj) {
		return;
	}
	lv_obj_set_style_opa(obj, inert ? LV_OPA_40 : LV_OPA_COVER, 0);
	lv_obj_set_state(obj, LV_STATE_DISABLED, inert);
}

static void refresh_eink_dependents(void) {
	int mode = theme_eink_mode();
	set_inert(theme_card, mode != EINK_OFF);
	set_inert(btn_dark, mode != EINK_OFF);
	set_inert(btn_light, mode != EINK_OFF);
	set_inert(tint_card, mode != EINK_OFF);
	set_inert(tint_toggle, mode != EINK_OFF);
	set_inert(tint_note_obj, mode != EINK_OFF);
	set_inert(accent_card_obj, mode == EINK_GREY);
	for (int i = 0; i < THEME_ACCENT_COUNT; i++) {
		set_inert(btn_accent[i], mode == EINK_GREY);
	}
	// The look of the switch and pills inside is theirs again: only the card
	// carries the fading, or the two would multiply.
	lv_obj_set_style_opa(btn_dark, LV_OPA_COVER, 0);
	lv_obj_set_style_opa(btn_light, LV_OPA_COVER, 0);
	if (tint_toggle) {
		lv_obj_set_style_opa(tint_toggle, LV_OPA_COVER, 0);
	}
	for (int i = 0; i < THEME_ACCENT_COUNT; i++) {
		if (btn_accent[i]) {
			lv_obj_set_style_opa(btn_accent[i], LV_OPA_COVER, 0);
		}
	}
}

static void eink_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	theme_set_eink_mode((int)(intptr_t)lv_event_get_user_data(e));
	refresh_eink_pills();
	refresh_eink_dependents();
}

// The accent's hue spread over the backgrounds and cards. theme_set_dynamic_tint
// repaints the interface itself, including this page.
static void dynamic_tint_cb(lv_event_t *e) {
	(void)e;
	if (theme_eink_mode() != EINK_OFF) {
		// Set aside under the e-ink look: the switch goes back to what it says.
		lv_obj_set_state(tint_toggle, LV_STATE_CHECKED, theme_dynamic_tint());
		return;
	}
	theme_set_dynamic_tint(lv_obj_has_state(tint_toggle, LV_STATE_CHECKED));
}

// The home page as tiles or as a list (main_menu.h), applied at once.
static lv_obj_t *home_layout_pill[3]; // grid / list / springboard (ours)

// The Springboard's wallpaper and its reset (our change), shown only with it.
static lv_obj_t *wallpaper_card;
static lv_obj_t *wallpaper_pill[SB_WALL_COUNT];
static lv_obj_t *sb_reset_row;

static void refresh_home_layout_pills(void) {
	bool sb = main_menu_is_springboard();
	bool list = !sb && main_menu_is_list();
	settingsrow_pill_active(home_layout_pill[0], !sb && !list);
	settingsrow_pill_active(home_layout_pill[1], list);
	settingsrow_pill_active(home_layout_pill[2], sb);
	if (wallpaper_card) {
		lv_obj_set_hidden(wallpaper_card, !sb);
		lv_obj_set_hidden(sb_reset_row, !sb);
		for (int i = 0; i < SB_WALL_COUNT; i++) {
			settingsrow_pill_active(wallpaper_pill[i], springboard_wallpaper() == (sb_wallpaper_t)i);
		}
	}
}

static void home_layout_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	int which = (int)(intptr_t)lv_event_get_user_data(e);
	if (which == 2) {
		main_menu_set_springboard(true);
	} else {
		main_menu_set_list(which == 1);
	}
	refresh_home_layout_pills();
}

static void wallpaper_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	springboard_set_wallpaper((sb_wallpaper_t)(intptr_t)lv_event_get_user_data(e));
	refresh_home_layout_pills();
}

static void sb_reset_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	springboard_reset_layout();
	gui_notify_popup(tr("springboard_reset_done"));
}

static void refresh_text_size_pills(void) {
	int active = fonts_large_text() ? FONTS_TEXT_LARGE : FONTS_TEXT_NORMAL;
	for (int i = 0; i < 2; i++) {
		settingsrow_pill_active(text_size_pill[i], i == active);
	}
}

// Applied at once, on every page: see fonts_set_large_text().
static void text_size_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	int size = (int)(intptr_t)lv_event_get_user_data(e);
	if (!fonts_set_large_text(size == FONTS_TEXT_LARGE)) {
		return;
	}
	config_set_int("ui", "text_size", size);
	config_save();
	refresh_text_size_pills();
}

static void refresh_font_pills(void) {
	for (int i = 0; i < 2; i++) {
		settingsrow_pill_active(font_pill[i], (i == 1) == fonts_roboto());
	}
}

// Roboto, the R6 Pro II's font, or the player's own: applied at once, on
// every page, as the text size is.
static void font_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	bool roboto = (int)(intptr_t)lv_event_get_user_data(e) == 1;
	if (!fonts_set_roboto(roboto)) {
		return;
	}
	config_set_int("ui", "roboto_font", roboto ? 1 : 0);
	config_save();
	refresh_font_pills();
}

// Paints the pair: the active choice is the filled accent button, the other a
// quiet neutral, like libadwaita's suggested-action beside a regular button.
static void refresh_buttons(void) {
	// The choice, even under the e-ink look, which shows paper whichever it is.
	bool dark = theme_dark_selected();

	lv_obj_t *on = dark ? btn_dark : btn_light;
	lv_obj_t *off = dark ? btn_light : btn_dark;

	lv_obj_set_style_bg_color(on, theme()->accent, 0);
	lv_obj_set_style_text_color(lv_obj_get_child(on, 0), lv_color_white(), 0);

	lv_obj_set_style_bg_color(off, theme()->surface_pressed, 0);
	lv_obj_set_style_text_color(lv_obj_get_child(off, 0), theme()->text_primary, 0);
}

// The active circle wears a ring in the text colour; the rest sit flat.
static void refresh_accent_buttons(void) {
	int active_accent = theme_get_accent();
	for (int i = 0; i < THEME_ACCENT_COUNT; i++) {
		if (!btn_accent[i]) {
			continue;
		}
		lv_obj_set_style_bg_color(btn_accent[i], theme_accent_preset(i), 0);
		if (i == active_accent) {
			lv_obj_set_style_border_width(btn_accent[i], 3, 0);
			lv_obj_set_style_border_color(btn_accent[i], theme()->text_primary, 0);
			lv_obj_set_style_border_opa(btn_accent[i], LV_OPA_COVER, 0);
		} else {
			lv_obj_set_style_border_width(btn_accent[i], 0, 0);
		}
	}
}

static void accent_pick_cb(lv_event_t *e) {
	if (theme_eink_mode() == EINK_GREY) {
		return; // ink on the greyscale panel, whatever is picked
	}
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	theme_set_accent(index);
	refresh_accent_buttons();
}

static lv_obj_t *make_accent_circle(lv_obj_t *parent, int index) {
	lv_obj_t *btn = lv_btn_create(parent);
	// 44, not 48: with red (ours) there are seven, and seven of 48 do not fit.
	lv_obj_set_size(btn, 44, 44);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_bg_color(btn, theme_accent_preset(index), 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_add_event_cb(btn, accent_pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
	return btn;
}

// Paints the clock-position pills the same way: accent on the active one.
static void refresh_clock_buttons(void) {
	int active = (int)config_get_int("screen", "clock_pos", TOPBAR_CLOCK_CENTER);
	for (int i = 0; i < 4; i++) {
		if (!btn_clock[i]) {
			continue;
		}
		if (i == active) {
			lv_obj_set_style_bg_color(btn_clock[i], theme()->accent, 0);
			lv_obj_set_style_text_color(lv_obj_get_child(btn_clock[i], 0), lv_color_white(), 0);
		} else {
			lv_obj_set_style_bg_color(btn_clock[i], theme()->surface_pressed, 0);
			lv_obj_set_style_text_color(lv_obj_get_child(btn_clock[i], 0), theme()->text_primary, 0);
		}
	}
}

static void clock_pos_cb(lv_event_t *e) {
	int pos = (int)(intptr_t)lv_event_get_user_data(e);
	config_set_int("screen", "clock_pos", pos);
	config_save();
	topbar_set_clock_position(pos);
	refresh_clock_buttons();
}

static lv_obj_t *make_clock_choice(lv_obj_t *parent, const char *text, int pos) {
	lv_obj_t *btn = lv_btn_create(parent);
	lv_obj_set_size(btn, LV_SIZE_CONTENT, 64);
	lv_obj_set_style_pad_hor(btn, 14, 0);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0); // Adwaita pill button
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_border_width(btn, 0, 0);
	lv_obj_add_event_cb(btn, clock_pos_cb, LV_EVENT_CLICKED, (void *)(intptr_t)pos);

	lv_obj_t *label = lv_label_create(btn);
	lv_label_set_text(label, tr(text));
	lv_obj_set_style_text_font(label, &font_ui_24, 0);
	lv_obj_center(label);

	return btn;
}

static void pick_cb(lv_event_t *e) {
	if (theme_eink_mode() != EINK_OFF) {
		return; // set aside under the e-ink look
	}
	bool dark = (bool)(uintptr_t)lv_event_get_user_data(e);
	theme_set_dark(dark);
	refresh_buttons();
}

static lv_obj_t *make_choice(lv_obj_t *parent, const char *text, bool dark) {
	lv_obj_t *btn = lv_btn_create(parent);
	lv_obj_set_size(btn, LV_SIZE_CONTENT, 64);
	lv_obj_set_style_pad_hor(btn, 34, 0);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0); // Adwaita pill button
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_border_width(btn, 0, 0);
	lv_obj_add_event_cb(btn, pick_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)dark);

	lv_obj_t *label = lv_label_create(btn);
	lv_label_set_text(label, tr(text));
	lv_obj_set_style_text_font(label, &font_ui_24, 0);
	lv_obj_center(label);

	return btn;
}

void appearance_init(gui_config_t *cfg) {
	lv_obj_t *container = settingsrow_page(appearance_screen, cfg, "appearance");

	// One tall card: the option's name on top, the two choices under it.
	lv_obj_t *card = lv_obj_create(container);
	lv_obj_set_width(card, lv_pct(100));
	lv_obj_set_height(card, LV_SIZE_CONTENT);
	lv_obj_add_style(card, &theme_style_card, 0);
	lv_obj_set_style_radius(card, 12, 0);
	lv_obj_set_style_border_width(card, 0, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);
	lv_obj_set_style_pad_all(card, 20, 0);
	lv_obj_set_style_pad_gap(card, 18, 0);
	lv_obj_set_scrollable(card, false);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	theme_card = card;

	lv_obj_t *name = lv_label_create(card);
	lv_label_set_text(name, tr("appearance_theme"));
	lv_obj_add_style(name, &theme_style_text, 0);
	lv_obj_set_style_text_font(name, &font_ui_24, 0);

	lv_obj_t *row = lv_obj_create(card);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(row, 0, 0);
	lv_obj_set_style_border_width(row, 0, 0);
	lv_obj_set_style_pad_all(row, 0, 0);
	lv_obj_set_style_pad_gap(row, 14, 0);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	btn_dark = make_choice(row, "appearance_dark", true);
	btn_light = make_choice(row, "appearance_light", false);

	// Straight after the theme, being a kind of one: the screen as a Kindle's,
	// or as a colour Kobo's.
	lv_obj_t *eink_pills;
	settingsrow_pills(container, "appearance_eink", &eink_pills);
	eink_pill[EINK_OFF] = settingsrow_pill(eink_pills, "appearance_eink_off", EINK_OFF, eink_cb);
	eink_pill[EINK_GREY] = settingsrow_pill(eink_pills, "appearance_eink_grey", EINK_GREY, eink_cb);
	eink_pill[EINK_COLOUR] = settingsrow_pill(eink_pills, "appearance_eink_colour", EINK_COLOUR, eink_cb);
	refresh_eink_pills();
	lv_obj_t *eink_note = lv_label_create(container);
	lv_label_set_long_mode(eink_note, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(eink_note, lv_pct(100));
	lv_obj_add_style(eink_note, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(eink_note, &font_ui_22, 0);
	lv_label_set_text(eink_note, tr("appearance_eink_note"));

	// A second card: where the clock sits in the status bar.
	lv_obj_t *clock_card = lv_obj_create(container);
	lv_obj_set_width(clock_card, lv_pct(100));
	lv_obj_set_height(clock_card, LV_SIZE_CONTENT);
	lv_obj_add_style(clock_card, &theme_style_card, 0);
	lv_obj_set_style_radius(clock_card, 12, 0);
	lv_obj_set_style_border_width(clock_card, 0, 0);
	lv_obj_set_style_shadow_width(clock_card, 0, 0);
	lv_obj_set_style_pad_all(clock_card, 20, 0);
	lv_obj_set_style_pad_gap(clock_card, 18, 0);
	lv_obj_set_scrollable(clock_card, false);
	lv_obj_set_event_bubble(clock_card, true);
	lv_obj_set_flex_flow(clock_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(clock_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	lv_obj_t *clock_name = lv_label_create(clock_card);
	lv_label_set_text(clock_name, tr("appearance_clock_position"));
	lv_obj_add_style(clock_name, &theme_style_text, 0);
	lv_obj_set_style_text_font(clock_name, &font_ui_24, 0);

	lv_obj_t *clock_row = lv_obj_create(clock_card);
	lv_obj_set_size(clock_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(clock_row, 0, 0);
	lv_obj_set_style_border_width(clock_row, 0, 0);
	lv_obj_set_style_pad_all(clock_row, 0, 0);
	lv_obj_set_style_pad_gap(clock_row, 10, 0);
	lv_obj_set_scrollable(clock_row, false);
	// Wrapped, not a single line: four pills of translated words do not fit
	// across 480 pixels in every language, and one that does not fit is drawn
	// off the card rather than shrunk.
	lv_obj_set_flex_flow(clock_row, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(clock_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

	btn_clock[TOPBAR_CLOCK_LEFT] = make_clock_choice(clock_row, "left", TOPBAR_CLOCK_LEFT);
	btn_clock[TOPBAR_CLOCK_CENTER] = make_clock_choice(clock_row, "centre", TOPBAR_CLOCK_CENTER);
	btn_clock[TOPBAR_CLOCK_RIGHT] = make_clock_choice(clock_row, "right", TOPBAR_CLOCK_RIGHT);
	btn_clock[TOPBAR_CLOCK_HIDDEN] = make_clock_choice(clock_row, "hide", TOPBAR_CLOCK_HIDDEN);

	// A third card: the accent colour, as a row of coloured circles.
	lv_obj_t *accent_card = lv_obj_create(container);
	accent_card_obj = accent_card;
	lv_obj_set_width(accent_card, lv_pct(100));
	lv_obj_set_height(accent_card, LV_SIZE_CONTENT);
	lv_obj_add_style(accent_card, &theme_style_card, 0);
	lv_obj_set_style_radius(accent_card, 12, 0);
	lv_obj_set_style_border_width(accent_card, 0, 0);
	lv_obj_set_style_shadow_width(accent_card, 0, 0);
	lv_obj_set_style_pad_all(accent_card, 20, 0);
	lv_obj_set_style_pad_gap(accent_card, 18, 0);
	lv_obj_set_scrollable(accent_card, false);
	lv_obj_set_event_bubble(accent_card, true);
	lv_obj_set_flex_flow(accent_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(accent_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	lv_obj_t *accent_name = lv_label_create(accent_card);
	lv_label_set_text(accent_name, tr("appearance_accent_colour"));
	lv_obj_add_style(accent_name, &theme_style_text, 0);
	lv_obj_set_style_text_font(accent_name, &font_ui_24, 0);

	lv_obj_t *accent_row = lv_obj_create(accent_card);
	lv_obj_set_size(accent_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(accent_row, 0, 0);
	lv_obj_set_style_border_width(accent_row, 0, 0);
	lv_obj_set_style_pad_all(accent_row, 0, 0);
	lv_obj_set_style_pad_gap(accent_row, 8, 0);
	lv_obj_set_scrollable(accent_row, false);
	lv_obj_set_flex_flow(accent_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(accent_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	for (int i = 0; i < THEME_ACCENT_COUNT; i++) {
		btn_accent[i] = make_accent_circle(accent_row, i);
	}

	// Straight under the accent, because it is what the tint is made from: the
	// same hue carried across the backgrounds, the cards and the status bar.
	tint_card = settingsrow_toggle(container, "appearance_dynamic_tint", &tint_toggle, dynamic_tint_cb);
	if (theme_dynamic_tint()) {
		lv_obj_add_state(tint_toggle, LV_STATE_CHECKED);
	}

	lv_obj_t *tint_note = lv_label_create(container);
	tint_note_obj = tint_note;
	lv_label_set_long_mode(tint_note, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(tint_note, lv_pct(100));
	lv_obj_add_style(tint_note, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(tint_note, &font_ui_22, 0);
	lv_label_set_text(tint_note, tr("appearance_dynamic_tint_note"));

	// The picture shown while the player boots, which follows the theme and
	// the accent unless one of the user's own is chosen.
	settingsrow_add(container, "bootlogo", NULL, switch_screen_cb, bootlogopage_screen);

	// How big the small text on every page is: the secondary lines, notes,
	// clocks and counters. See fonts.c for which sizes grow and by how much.
	lv_obj_t *home_pills;
	settingsrow_pills(container, "appearance_home_layout", &home_pills);
	home_layout_pill[0] = settingsrow_pill(home_pills, "appearance_home_grid", 0, home_layout_cb);
	home_layout_pill[1] = settingsrow_pill(home_pills, "appearance_home_list", 1, home_layout_cb);
	home_layout_pill[2] = settingsrow_pill(home_pills, "appearance_home_springboard", 2, home_layout_cb);

	lv_obj_t *wall_pills;
	wallpaper_card = settingsrow_pills(container, "appearance_wallpaper", &wall_pills);
	static const char *const wall_tags[SB_WALL_COUNT] = {
		[SB_WALL_DUSK] = "appearance_wallpaper_dusk",
		[SB_WALL_OCEAN] = "appearance_wallpaper_ocean",
		[SB_WALL_FOREST] = "appearance_wallpaper_forest",
		[SB_WALL_GRAPHITE] = "appearance_wallpaper_graphite",
		[SB_WALL_COVER] = "appearance_wallpaper_cover",
	};
	for (int i = 0; i < SB_WALL_COUNT; i++) {
		wallpaper_pill[i] = settingsrow_pill(wall_pills, wall_tags[i], i, wallpaper_cb);
	}
	sb_reset_row = settingsrow_action(container, "springboard_reset", sb_reset_cb, NULL);

	lv_obj_t *text_size_pills;
	settingsrow_pills(container, "appearance_text_size", &text_size_pills);
	text_size_pill[FONTS_TEXT_NORMAL] =
		settingsrow_pill(text_size_pills, "appearance_text_normal", FONTS_TEXT_NORMAL, text_size_cb);
	text_size_pill[FONTS_TEXT_LARGE] =
		settingsrow_pill(text_size_pills, "appearance_text_large", FONTS_TEXT_LARGE, text_size_cb);

	// Only on a firmware that carries Roboto.
	if (fonts_roboto_available()) {
		lv_obj_t *font_pills;
		settingsrow_pills(container, "appearance_font", &font_pills);
		font_pill[0] = settingsrow_pill(font_pills, "musicsettings_layout_standard", 0, font_cb);
		font_pill[1] = settingsrow_pill(font_pills, "Roboto", 1, font_cb);
	}

	// A fifth card, and a plain switch: whether the status
	// bar prints the charge as a number as well as drawing it.
	settingsrow_toggle(container, "appearance_battery_percentage", &battery_percent_toggle, battery_percent_cb);
	if (config_get_int("screen", "battery_percent", 1) != 0) {
		lv_obj_add_state(battery_percent_toggle, LV_STATE_CHECKED);
	}

	// The bar up in the player too, where it otherwise steps aside for the
	// artwork.
	settingsrow_toggle(container, "appearance_statusbar_always", &statusbar_always_toggle, statusbar_always_cb);
	if (player_statusbar_always()) {
		lv_obj_add_state(statusbar_always_toggle, LV_STATE_CHECKED);
	}
	lv_obj_t *statusbar_note = lv_label_create(container);
	lv_label_set_long_mode(statusbar_note, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(statusbar_note, lv_pct(100));
	lv_obj_add_style(statusbar_note, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(statusbar_note, &font_ui_22, 0);
	lv_label_set_text(statusbar_note, tr("appearance_statusbar_always_note"));

	// Rounds off the four corners of the screen, over every page and overlay.
	settingsrow_toggle(container, "appearance_rounded_corners", &rounded_corners_toggle, rounded_corners_cb);
	if (corners_enabled()) {
		lv_obj_add_state(rounded_corners_toggle, LV_STATE_CHECKED);
	}

	refresh_buttons();
	refresh_clock_buttons();
	refresh_accent_buttons();
	refresh_text_size_pills();
	refresh_font_pills();
	refresh_home_layout_pills();
	theme_register_refresh(refresh_home_layout_pills);
	theme_register_refresh(refresh_buttons);
	theme_register_refresh(refresh_text_size_pills);
	theme_register_refresh(refresh_font_pills);
	theme_register_refresh(refresh_clock_buttons);
	theme_register_refresh(refresh_accent_buttons);
	refresh_eink_dependents();
}
