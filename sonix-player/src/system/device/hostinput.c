// Simulator only: scripted touches, for testing the interface without a hand
// on the mouse. Nothing here is compiled into the device build.
//
// Write lines to /tmp/sonix/input and they are played in order, then the file
// is removed:
//
//     tap X Y              press and release at (X, Y)
//     drag X1 Y1 X2 Y2 MS  press, move there over MS milliseconds, release
//     wait MS              do nothing for MS milliseconds
//     move X1 Y1 X2 Y2 MS  like drag, but the finger stays down at the end, so
//                          moves chain into one gesture (a hold is a move that
//                          stays put)
//     up                   lift the finger
//
// The touches come from a pointer device of their own, so they reach LVGL
// exactly as a finger on the panel does.
#ifdef HOST_BUILD

#include "src/system/device/hostinput.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define HOSTINPUT_FILE "/tmp/sonix/input"
#define HOSTINPUT_MAX 64

typedef struct {
	char kind; // 't' tap, 'd' drag, 'm' move (stays down), 'u' up, 'w' wait
	int x1, y1, x2, y2, ms;
} step_t;

static step_t steps[HOSTINPUT_MAX];
static int step_count;
static int step_at;
static uint32_t step_start;
static bool pressed;
static lv_point_t point;

static void load_script(void) {
	FILE *f = fopen(HOSTINPUT_FILE, "r");
	if (!f) {
		return;
	}
	step_count = 0;
	step_at = 0;
	char line[128];
	while (step_count < HOSTINPUT_MAX && fgets(line, sizeof(line), f)) {
		step_t s = {0};
		if (sscanf(line, "tap %d %d", &s.x1, &s.y1) == 2) {
			s.kind = 't';
			s.ms = 120;
		} else if (sscanf(line, "drag %d %d %d %d %d", &s.x1, &s.y1, &s.x2, &s.y2, &s.ms) == 5) {
			s.kind = 'd';
		} else if (sscanf(line, "move %d %d %d %d %d", &s.x1, &s.y1, &s.x2, &s.y2, &s.ms) == 5) {
			s.kind = 'm';
		} else if (strncmp(line, "up", 2) == 0) {
			s.kind = 'u';
			s.ms = 60;
		} else if (sscanf(line, "wait %d", &s.ms) == 1) {
			s.kind = 'w';
		} else {
			continue;
		}
		steps[step_count++] = s;
	}
	fclose(f);
	remove(HOSTINPUT_FILE);
	step_start = lv_tick_get();
	printf("hostinput: %d steps\n", step_count);
}

static void read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
	(void)indev;
	if (step_at >= step_count) {
		step_count = 0;
		if (access(HOSTINPUT_FILE, F_OK) == 0) {
			load_script();
		}
	}
	if (step_at < step_count) {
		step_t *s = &steps[step_at];
		uint32_t t = lv_tick_elaps(step_start);
		// A press lasts the step; between steps there is one released read, so
		// two taps in a row are two taps and not one long press.
		if (s->kind == 't') {
			point.x = s->x1;
			point.y = s->y1;
			pressed = t < (uint32_t)s->ms;
		} else if (s->kind == 'd' || s->kind == 'm') {
			uint32_t ms = s->ms > 0 ? (uint32_t)s->ms : 1;
			uint32_t k = t > ms ? ms : t;
			point.x = s->x1 + (int32_t)((int64_t)(s->x2 - s->x1) * k / ms);
			point.y = s->y1 + (int32_t)((int64_t)(s->y2 - s->y1) * k / ms);
			pressed = s->kind == 'm' || t < ms + 40; // hold at the end briefly, as a finger does
		} else {
			pressed = false;
		}
		uint32_t total = (uint32_t)s->ms + (s->kind == 'd' ? 40 : 0) + (s->kind == 'm' ? 0 : 60);
		if (t >= total) {
			step_at++;
			step_start = lv_tick_get();
		}
	} else {
		pressed = false;
	}
	data->point = point;
	data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	data->continue_reading = false;
}

void hostinput_init(void) {
	lv_indev_t *indev = lv_indev_create();
	lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(indev, read_cb);
}

#endif /* HOST_BUILD */
