// Simulator only: finds text the page cuts short or crowds. With
// SONIX_TEXT_AUDIT set, every second the screen on show (and the top layer)
// is walked and each finding not reported before is written to stderr:
//
//   textaudit: CUT    <text> by <n>px (top|bottom) in <parent text or type>
//   textaudit: CLAMP  <text>: needs <h>px, has <h>px
//   textaudit: TOUCH  <text> | <text>
//
// CUT is a label partly outside an ancestor that clips it and does not
// scroll (a list's rows going out of sight are not findings). CLAMP is a
// label given a height its lines do not fit in. TOUCH is two labels whose
// boxes overlap. None of it is in the firmware.
#ifdef HOST_BUILD

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/lvgl.h"

#define AUDIT_MAX_LABELS 400
#define AUDIT_SEEN 2048

static unsigned long seen[AUDIT_SEEN];
static int seen_count;

static unsigned long hash_str(const char *s) {
	unsigned long h = 5381;
	while (*s) {
		h = h * 33 + (unsigned char)*s++;
	}
	return h;
}

static void report(const char *line) {
	unsigned long h = hash_str(line);
	for (int i = 0; i < seen_count; i++) {
		if (seen[i] == h) {
			return;
		}
	}
	if (seen_count < AUDIT_SEEN) {
		seen[seen_count++] = h;
	}
	fprintf(stderr, "textaudit: %s\n", line);
}

static const char *short_text(lv_obj_t *label, char *buf, size_t size) {
	const char *t = lv_label_get_text(label);
	snprintf(buf, size, "\"%.40s\"", t ? t : "");
	for (char *p = buf; *p; p++) {
		if (*p == '\n') {
			*p = ' ';
		}
	}
	return buf;
}

static bool visible_area(lv_obj_t *obj, lv_area_t *out) {
	lv_obj_get_coords(obj, out);
	// Inside every ancestor that scrolls: out of sight there is not cut.
	for (lv_obj_t *p = lv_obj_get_parent(obj); p; p = lv_obj_get_parent(p)) {
		if (lv_obj_is_hidden(p)) {
			return false;
		}
		lv_area_t pa;
		lv_obj_get_coords(p, &pa);
		if (lv_obj_is_scrollable(p) && (lv_obj_get_scroll_dir(p) != LV_DIR_NONE) &&
			(lv_obj_get_scroll_top(p) > 0 || lv_obj_get_scroll_bottom(p) > 0 || lv_obj_get_scroll_left(p) > 0 ||
			 lv_obj_get_scroll_right(p) > 0)) {
			// A list: whatever is wholly or partly scrolled away is its business.
			if (out->y1 < pa.y1 || out->y2 > pa.y2 || out->x1 < pa.x1 || out->x2 > pa.x2) {
				return false;
			}
		}
	}
	lv_display_t *d = lv_display_get_default();
	return out->x2 >= 0 && out->y2 >= 0 && out->x1 < lv_display_get_horizontal_resolution(d) &&
		   out->y1 < lv_display_get_vertical_resolution(d);
}

static lv_obj_t *labels[AUDIT_MAX_LABELS];
static lv_area_t areas[AUDIT_MAX_LABELS];
static int label_count;

static void check_label(lv_obj_t *label) {
	char a[64], b[96], line[256];
	lv_area_t area;
	if (!visible_area(label, &area)) {
		return;
	}
	const char *text = lv_label_get_text(label);
	if (!text || !text[0]) {
		return;
	}
	// Cut by an ancestor that clips and does not scroll.
	for (lv_obj_t *p = lv_obj_get_parent(label); p && lv_obj_get_parent(p); p = lv_obj_get_parent(p)) {
		if (lv_obj_is_overflow_visible(p)) {
			continue;
		}
		lv_area_t pa;
		lv_obj_get_coords(p, &pa);
		int32_t top = pa.y1 - area.y1, bottom = area.y2 - pa.y2;
		int32_t h = lv_area_get_height(&area);
		if ((top > 0 && top < h) || (bottom > 0 && bottom < h)) {
			const char *where = lv_obj_check_type(p, &lv_label_class) ? short_text(p, b, sizeof(b)) : "a container";
			snprintf(line, sizeof(line), "CUT    %s by %dpx %s in %s (y %d-%d, parent %d-%d)", short_text(label, a, sizeof(a)),
					 (int)(top > 0 ? top : bottom), top > 0 ? "top" : "bottom", where, (int)area.y1, (int)area.y2,
					 (int)pa.y1, (int)pa.y2);
			report(line);
			break;
		}
	}
	// Given a height its lines do not fit in.
	lv_label_long_mode_t mode = lv_label_get_long_mode(label);
	if (mode == LV_LABEL_LONG_WRAP || mode == LV_LABEL_LONG_DOT) {
		const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
		int32_t w = lv_obj_get_content_width(label);
		lv_point_t size;
		lv_text_get_size(&size, text, font, lv_obj_get_style_text_letter_space(label, LV_PART_MAIN),
						 lv_obj_get_style_text_line_space(label, LV_PART_MAIN), w > 0 ? w : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		int32_t have = lv_obj_get_content_height(label);
		if (mode == LV_LABEL_LONG_WRAP && size.y > have + 1) {
			snprintf(line, sizeof(line), "CLAMP  %s: needs %dpx, has %dpx", short_text(label, a, sizeof(a)), (int)size.y, (int)have);
			report(line);
		}
	}
	if (label_count < AUDIT_MAX_LABELS) {
		labels[label_count] = label;
		areas[label_count] = area;
		label_count++;
	}
}

static void walk(lv_obj_t *obj, int depth) {
	if (!obj || depth > 20 || lv_obj_is_hidden(obj)) {
		return;
	}
	if (lv_obj_check_type(obj, &lv_label_class)) {
		check_label(obj);
	}
	uint32_t n = lv_obj_get_child_count(obj);
	for (uint32_t i = 0; i < n; i++) {
		walk(lv_obj_get_child(obj, (int32_t)i), depth + 1);
	}
}

static void audit_cb(lv_timer_t *t) {
	(void)t;
	label_count = 0;
	walk(lv_screen_active(), 0);
	walk(lv_layer_top(), 0);
	// Two labels whose boxes overlap: text running into text.
	char a[64], b[64], line[256];
	for (int i = 0; i < label_count; i++) {
		for (int j = i + 1; j < label_count; j++) {
			lv_area_t *p = &areas[i], *q = &areas[j];
			int32_t ox = LV_MIN(p->x2, q->x2) - LV_MAX(p->x1, q->x1);
			int32_t oy = LV_MIN(p->y2, q->y2) - LV_MAX(p->y1, q->y1);
			if (ox > 1 && oy > 1) {
				// One inside the other's parent chain (a pill's label) is not two.
				if (lv_obj_get_parent(labels[i]) == labels[j] || lv_obj_get_parent(labels[j]) == labels[i]) {
					continue;
				}
				snprintf(line, sizeof(line), "TOUCH  %s | %s (overlap %dx%d)", short_text(labels[i], a, sizeof(a)),
						 short_text(labels[j], b, sizeof(b)), (int)ox, (int)oy);
				report(line);
			}
		}
	}
}

void textaudit_init(void) {
	if (getenv("SONIX_TEXT_AUDIT")) {
		lv_timer_create(audit_cb, 1000, NULL);
		fprintf(stderr, "textaudit: on\n");
	}
}

#else

void textaudit_init(void) {}

#endif
