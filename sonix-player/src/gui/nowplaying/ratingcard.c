// The stars of one track -- see ratingcard.h.
#include "src/gui/nowplaying/ratingcard.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/library/library.h"

#define CARD_W 400
#define STAR_BTN 64
#define STAR_GAP 6
#define CLOSE_AFTER_MS 350 // long enough to see the stars it was given

// The stars' gold, on either theme.
#define STAR_ON lv_color_make(0xF5, 0xB4, 0x00)

static lv_obj_t *veil;
static lv_obj_t *card;
static lv_obj_t *name_label;
static lv_obj_t *stars[5];
static char card_path[1024];
static int card_stars;
static lv_timer_t *close_timer;

static void paint(void) {
	for (int i = 0; i < 5; i++) {
		lv_obj_t *icon = lv_obj_get_child(stars[i], 0);
		bool on = i < card_stars;
		lv_image_set_src(icon, on ? &icon_star_filled : &icon_star);
		lv_obj_set_style_image_recolor(icon, on ? STAR_ON : theme()->text_secondary, 0);
		lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
	}
}

static void close_card(void) {
	if (close_timer) {
		lv_timer_delete(close_timer);
		close_timer = NULL;
	}
	if (veil) {
		lv_obj_delete(veil); // the card goes with it
		veil = NULL;
		card = NULL;
	}
}

static void close_timer_cb(lv_timer_t *t) {
	(void)t;
	close_timer = NULL; // a repeat count of one deletes it after this call
	close_card();
}

static void star_cb(lv_event_t *e) {
	int n = (int)(intptr_t)lv_event_get_user_data(e);
	// The star it already has takes the rating away.
	int stars_now = n == card_stars ? 0 : n;
	if (!library_set_track_rating(card_path, stars_now)) {
		return;
	}
	card_stars = stars_now;
	paint();
	if (!close_timer) {
		close_timer = lv_timer_create(close_timer_cb, CLOSE_AFTER_MS, NULL);
		lv_timer_set_repeat_count(close_timer, 1);
	}
}

static void veil_cb(lv_event_t *e) {
	if (lv_event_get_target(e) == veil) {
		close_card(); // beside the card, not on it
	}
}

void ratingcard_open(const char *path, const char *title) {
	if (!path || !path[0]) {
		return;
	}
	close_card();
	snprintf(card_path, sizeof(card_path), "%s", path);
	card_stars = library_track_rating(card_path);

	veil = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(veil);
	lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(veil, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(veil, LV_OPA_50, 0);
	lv_obj_set_clickable(veil, true);
	lv_obj_add_event_cb(veil, veil_cb, LV_EVENT_CLICKED, NULL);

	card = lv_obj_create(veil);
	lv_obj_add_style(card, &theme_style_card, 0);
	lv_obj_set_width(card, CARD_W);
	lv_obj_set_height(card, LV_SIZE_CONTENT);
	lv_obj_set_style_radius(card, 18, 0);
	lv_obj_set_style_border_width(card, 0, 0);
	lv_obj_set_style_pad_all(card, 22, 0);
	lv_obj_set_style_pad_row(card, 12, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(card, false);
	lv_obj_center(card);

	lv_obj_t *heading = lv_label_create(card);
	lv_label_set_text(heading, tr("rate_track"));
	lv_obj_add_style(heading, &theme_style_text, 0);
	lv_obj_set_style_text_font(heading, &font_ui_24_bold, 0);

	name_label = lv_label_create(card);
	lv_label_set_text(name_label, title && title[0] ? title : "");
	lv_label_set_long_mode(name_label, LV_LABEL_LONG_DOT);
	lv_obj_set_width(name_label, CARD_W - 44);
	lv_obj_set_height(name_label, lv_font_get_line_height(&font_ui_20));
	lv_obj_set_style_text_align(name_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(name_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(name_label, &font_ui_20, 0);

	lv_obj_t *row = lv_obj_create(card);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(row, STAR_GAP, 0);
	lv_obj_set_scrollable(row, false);
	for (int i = 0; i < 5; i++) {
		stars[i] = lv_obj_create(row);
		lv_obj_remove_style_all(stars[i]);
		lv_obj_set_size(stars[i], STAR_BTN, STAR_BTN);
		lv_obj_set_clickable(stars[i], true);
		lv_obj_set_style_radius(stars[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_add_style(stars[i], &theme_style_card_pressed, LV_STATE_PRESSED);
		lv_obj_add_event_cb(stars[i], star_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i + 1));
		lv_obj_t *icon = lv_image_create(stars[i]);
		lv_obj_center(icon);
		lv_obj_set_clickable(icon, false);
	}

	lv_obj_t *hint = lv_label_create(card);
	lv_label_set_text(hint, tr("rating_hint"));
	lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(hint, CARD_W - 44);
	lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(hint, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(hint, &font_ui_18, 0);

	paint();
}
