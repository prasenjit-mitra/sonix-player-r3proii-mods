// Swipe up from the bottom edge goes home, done the way Android's gesture
// navigation does it, so it never fights a scroll, a tap or another gesture.
//
// Every pointer device's read callback is wrapped. A finger that comes down in
// the bottom strip (EDGE_PX) is watched, and for the moment it takes to decide
// what it is doing, its movement is held back from LVGL: the page sees the
// press where it landed and nothing else yet.
//   - It moves up CLAIM_PX, more up than sideways: it is the home swipe. LVGL
//     is told to wait for the release (lv_indev_wait_release), and the object
//     under the finger gets PRESS_LOST at once, so no button fires and nothing
//     scrolls -- Android's "pilfer pointers".
//   - It lifts before that: a tap. LVGL sees a press and a release on the same
//     point, which is a click, as it always was.
//   - It moves sideways or down CLAIM_PX, or rests HOLD_MS: not ours. From the
//     next read LVGL gets the real point and carries on as usual (a scroll, a
//     swipe-back, a long press), only CLAIM_PX later than it would have.
// A finger that comes down anywhere else is never touched.
//
// While the swipe is held, the page (and the player sheet, if it is up)
// follows the finger upwards over a snapshot of the home screen, as the
// swipe-back slides a page over the one before it. Released past a quarter of
// the screen, or flicked up, it carries on off the top and home is loaded;
// otherwise it settles back. On the home screen itself the swipe closes an
// open folder, ends editing or goes back to the first page.
//
// It stands aside wherever a page or overlay has the screen to itself: the
// screensaver, the power menu, a modal, a dialog or other full-screen veil on
// the top layer, and a Game Boy game (its pad is touch). Pages that ask before
// they are left (DAC mode, Bluetooth receiver, Wi-Fi Transfer) are asked here
// too, through the switcher's leave guard.

#include "homegesture.h"

#include <stdlib.h>

#include "lvgl/lvgl.h"
#include "lvgl/src/indev/lv_indev_private.h"
#include "src/gui/nowplaying/coverflow.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/powermenu.h"
#include "src/gui/shell/quickpanel.h"
#include "src/gui/shell/springboard.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/gearboy/gbinput.h"

#define EDGE_PX 28			// the bottom strip a home swipe starts in
#define CLAIM_PX 16			// how far up before it is a home swipe
#define HOLD_MS 300			// a finger resting in the strip this long is not one
#define COMMIT_PX 180		// a quarter of the 720-tall screen
#define FLICK_MIN_PX 40		// a flick decides by speed once it has gone this far
#define FLICK_PX_PER_S 600
#define SLIDE_MS 200

typedef enum { HG_IDLE, HG_PENDING, HG_CLAIMED, HG_PASS } hg_state_t;

// What one device's finger is doing. Each device has its own: the simulator
// has the mouse and the scripted touches side by side, and one device's
// "released" read must not end the other's press.
typedef struct {
	hg_state_t state;
	bool was_pressed;
	lv_point_t start;
	uint32_t start_ms;
	int last_up, prev_up;
	uint32_t last_ms, prev_ms;
} finger_t;

#define MAX_WRAPPED 4
static struct {
	lv_indev_t *indev;
	lv_indev_read_cb_t read;
	finger_t finger;
} wrapped[MAX_WRAPPED];

// The finger of the device being read now (copied in and out around it).
static hg_state_t state;
static bool was_pressed;
static lv_point_t start;
static uint32_t start_ms;
static int last_up;
static int prev_up;
static uint32_t last_ms;
static uint32_t prev_ms;

// The slide.
static bool sliding; // a finger is on it or its animation is running
static lv_obj_t *page;	  // the page that moves
static bool with_player;  // the player sheet moves with it
static bool cover_only; // the swipe takes Cover Flow off the home screen: it is what slides
static bool on_home;	  // the swipe began on the home screen
static lv_obj_t *underlay;
static lv_draw_buf_t *snapshot;
static lv_obj_t *veil;

bool homegesture_active(void) {
	for (int i = 0; i < MAX_WRAPPED; i++) {
		if (wrapped[i].indev && wrapped[i].finger.state == HG_CLAIMED) {
			return true;
		}
	}
	return sliding;
}

// ---------------------------------------------------------------------------
// When the gesture may start
// ---------------------------------------------------------------------------

// A visible, clickable, full-screen child of the top layer is something with
// the screen to itself (a dialog's veil, a busy veil, a settings panel). The
// sheets this gesture knows how to put away are left out.
static bool overlay_up(void) {
	lv_obj_t *top = lv_layer_top();
	int w = lv_display_get_horizontal_resolution(NULL);
	int h = lv_display_get_vertical_resolution(NULL);
	uint32_t n = lv_obj_get_child_count(top);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(top, (int32_t)i);
		if (c == player_screen || lv_obj_is_hidden(c) || !lv_obj_is_clickable(c)) {
			continue;
		}
		if (lv_obj_get_width(c) >= w && lv_obj_get_height(c) >= h) {
			return true;
		}
	}
	return false;
}

static bool allowed(void) {
	if (sliding || screensaver_is_visible() || powermenu_is_open() || gui_modal_visible() ||
		toast_busy_showing() || gbinput_active()) {
		return false;
	}
	if (player_sheet_drag_active() || coverflow_drag_active() || switcher_back_drag_active()) {
		return false;
	}
	// The control centre and Cover Flow are put away by the swipe; anything
	// else covering the screen is not this gesture's to close.
	if (quickpanel_is_open() || coverflow_is_open()) {
		return true;
	}
	return !overlay_up();
}

// ---------------------------------------------------------------------------
// The slide
// ---------------------------------------------------------------------------

static void underlay_destroy(void) {
	if (underlay) {
		lv_obj_delete(underlay);
		underlay = NULL;
		veil = NULL;
	}
	if (snapshot) {
		lv_draw_buf_destroy(snapshot);
		snapshot = NULL;
	}
}

// The home screen, drawn once into a picture on the bottom layer, under the
// page about to slide away; dimmed at first and brightening as it is revealed.
static void underlay_build(void) {
	underlay_destroy();
	underlay = lv_obj_create(lv_layer_bottom());
	lv_obj_remove_style_all(underlay);
	lv_obj_set_size(underlay, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(underlay, theme()->screen_bg, 0);
	lv_obj_set_style_bg_opa(underlay, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(underlay, false);
	lv_obj_set_clickable(underlay, false);

	snapshot = lv_snapshot_take(main_menu_screen, LV_COLOR_FORMAT_RGB565);
	if (snapshot) {
		lv_obj_t *img = lv_image_create(underlay);
		lv_image_set_src(img, snapshot);
		lv_obj_set_pos(img, 0, 0);
	}
	veil = lv_obj_create(underlay);
	lv_obj_remove_style_all(veil);
	lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(veil, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(veil, LV_OPA_50, 0);
	lv_obj_set_clickable(veil, false);
}

static void place(int up) {
	if (up < 0) {
		up = 0;
	}
	lv_obj_set_y(page, -up);
	if (with_player) {
		lv_obj_set_style_translate_y(player_screen, -up, 0);
	}
	if (veil) {
		int h = lv_display_get_vertical_resolution(NULL);
		int opa = LV_OPA_50 - (LV_OPA_50 * (up > h ? h : up)) / h;
		lv_obj_set_style_bg_opa(veil, (lv_opa_t)opa, 0);
	}
}

static void slide_exec_cb(void *var, int32_t v) {
	(void)var;
	place(v);
}

static void finish(void) {
	lv_obj_set_y(page, 0);
	if (with_player) {
		lv_obj_set_style_translate_y(player_screen, 0, 0);
	}
	underlay_destroy();
	back_btn_force_hidden(false);
	back_btn_sync_visibility();
	sliding = false;
}

static void go_home_done_cb(lv_anim_t *a) {
	(void)a;
	if (cover_only) {
		finish();
		coverflow_close();
		cover_only = false;
		return;
	}
	if (with_player) {
		player_sheet_close(false);
	}
	if (quickpanel_is_open()) {
		quickpanel_close();
	}
	switch_screen(main_menu_screen);
	finish();
}

static void settle_done_cb(lv_anim_t *a) {
	(void)a;
	finish();
	cover_only = false;
}

static void slide_to(int from, int to, lv_anim_completed_cb_t done) {
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, &sliding);
	lv_anim_set_exec_cb(&a, slide_exec_cb);
	lv_anim_set_values(&a, from, to);
	lv_anim_set_duration(&a, SLIDE_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, done);
	lv_anim_start(&a);
}

// The finger has been recognised as a home swipe.
static void claim(lv_indev_t *indev) {
	// Android's pilfer: the page loses the press now, so a button under the
	// finger lets go without firing and nothing it started carries on.
	lv_obj_t *obj = indev->pointer.act_obj;
	indev->pointer.act_obj = NULL;
	lv_indev_wait_release(indev);
	if (obj) {
		lv_obj_remove_state(obj, LV_STATE_PRESSED);
		lv_obj_send_event(obj, LV_EVENT_PRESS_LOST, indev);
	}

	on_home = lv_screen_active() == main_menu_screen && !player_sheet_is_open();
	// Cover Flow opened from the home screen: the home screen is right under
	// it, so the sheet itself follows the finger up and away.
	cover_only = on_home && coverflow_is_open();
	if (cover_only) {
		on_home = false;
		sliding = true;
		page = coverflow_sheet_obj();
		with_player = false;
		return;
	}
	if (on_home) {
		return; // nothing slides: the release does the home screen's own step
	}
	// A page that asks before it is left asks now; the swipe ends there.
	if (switcher_leave_guard_holds()) {
		state = HG_PASS; // the rest of this touch is ignored (wait_release)
		return;
	}
	if (coverflow_is_open()) {
		coverflow_close();
	}
	sliding = true;
	page = lv_screen_active();
	with_player = player_sheet_is_open();
	back_btn_force_hidden(true);
	underlay_build();
}

static void drag(int up) {
	if (sliding && !on_home) {
		place(up);
	}
}

// Run after the input read, not inside it: inside, LVGL still counts the
// finger as the active pointer, and the home screen's page snap would read
// its (zero) speed and keep the page it is on.
static void home_swipe_async_cb(void *unused) {
	(void)unused;
	springboard_home_swipe();
}

static void release(int up, uint32_t now) {
	if (on_home) {
		if (up >= FLICK_MIN_PX) {
			lv_async_call(home_swipe_async_cb, NULL);
		}
		return;
	}
	if (!sliding) {
		return;
	}
	uint32_t dt = last_ms - prev_ms;
	int speed = dt ? (last_up - prev_up) * 1000 / (int)dt : 0; // px/s, up is positive
	(void)now;
	bool go = up >= COMMIT_PX || (up >= FLICK_MIN_PX && speed >= FLICK_PX_PER_S);
	if (go) {
		slide_to(up, lv_display_get_vertical_resolution(NULL), go_home_done_cb);
	} else {
		slide_to(up, 0, settle_done_cb);
	}
}

// ---------------------------------------------------------------------------
// The input filter
// ---------------------------------------------------------------------------

static void filter(lv_indev_t *indev, lv_indev_data_t *data);

static void filtered_read(lv_indev_t *indev, lv_indev_data_t *data) {
	int slot = -1;
	for (int i = 0; i < MAX_WRAPPED; i++) {
		if (wrapped[i].indev == indev) {
			slot = i;
		}
	}
	if (slot < 0) {
		return;
	}
	wrapped[slot].read(indev, data);

	finger_t *f = &wrapped[slot].finger;
	state = f->state;
	was_pressed = f->was_pressed;
	start = f->start;
	start_ms = f->start_ms;
	last_up = f->last_up;
	prev_up = f->prev_up;
	last_ms = f->last_ms;
	prev_ms = f->prev_ms;
	filter(indev, data);
	f->state = state;
	f->was_pressed = was_pressed;
	f->start = start;
	f->start_ms = start_ms;
	f->last_up = last_up;
	f->prev_up = prev_up;
	f->last_ms = last_ms;
	f->prev_ms = prev_ms;
}

static void filter(lv_indev_t *indev, lv_indev_data_t *data) {

	bool pressed = data->state == LV_INDEV_STATE_PRESSED;
	uint32_t now = lv_tick_get();
	lv_point_t p = data->point;

	if (pressed && !was_pressed) {
		int h = lv_display_get_vertical_resolution(NULL);
		if (p.y >= h - EDGE_PX && allowed()) {
			state = HG_PENDING;
			start = p;
			start_ms = now;
			last_up = prev_up = 0;
			last_ms = prev_ms = now;
		} else {
			state = HG_PASS;
		}
	}
	was_pressed = pressed;

	int up = start.y - p.y;
	int side = abs(p.x - start.x);

	switch (state) {
	case HG_PENDING:
		if (!pressed) {
			data->point = start; // a tap, on the point it landed
			state = HG_IDLE;
		} else if (up >= CLAIM_PX && up > side) {
			state = HG_CLAIMED;
			data->point = start;
			claim(indev);
			prev_up = last_up = up;
			prev_ms = last_ms = now;
			drag(up);
		} else if (side >= CLAIM_PX || -up >= CLAIM_PX || now - start_ms >= HOLD_MS) {
			state = HG_PASS; // not ours: the real point goes through from here
		} else {
			data->point = start; // undecided: hold the movement back
		}
		break;
	case HG_CLAIMED:
		data->point = start;
		if (pressed) {
			prev_up = last_up;
			prev_ms = last_ms;
			last_up = up;
			last_ms = now;
			drag(up);
		} else {
			state = HG_IDLE;
			release(up, now);
		}
		break;
	case HG_PASS:
		if (!pressed) {
			state = HG_IDLE;
		}
		break;
	case HG_IDLE:
		break;
	}
}

void homegesture_attach_all(void) {
	for (lv_indev_t *indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
		if (lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) {
			continue;
		}
		lv_indev_read_cb_t read = indev->read_cb;
		if (read == filtered_read) {
			continue;
		}
		for (int i = 0; i < MAX_WRAPPED; i++) {
			if (!wrapped[i].indev) {
				wrapped[i].indev = indev;
				wrapped[i].read = read;
				lv_indev_set_read_cb(indev, filtered_read);
				break;
			}
		}
	}
}
