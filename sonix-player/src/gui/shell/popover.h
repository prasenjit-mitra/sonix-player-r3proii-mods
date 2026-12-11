#ifndef POPOVER_H
#define POPOVER_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

// A small modal menu that opens next to the control that asked for it --
// iOS-style: the page stays visible, a dim veil catches taps, and a compact
// card with a few actions appears by the anchor. One popover exists at a
// time; showing a new one replaces the old.

typedef struct {
	const char *label;
	void (*action)(void *user); // called after the popover has closed
	void *user;
	// A tick at the right of the row, for when the menu is not a list of
	// actions but a choice between alternatives (Qobuz audio quality): there
	// the current entry has to be visible.
	bool checked;
} popover_item_t;

// Builds the (hidden) veil and card once. Call from gui_init.
void popover_init(void);

// Opens the menu near `anchor` with `count` items (at most 7 are shown).
void popover_show(lv_obj_t *anchor, const popover_item_t *items, int count);

// The same menu in two steps, for a caller that moves things to make room
// under the anchor first: popover_prepare() builds it and puts up the veil, and
// returns the room the card needs under the anchor (its height and the gap);
// popover_reveal_below() then shows the card right under the anchor, wherever
// that is by then. A close in between (a tap on the veil) makes the reveal do
// nothing.
int32_t popover_prepare(const popover_item_t *items, int count);
void popover_reveal_below(lv_obj_t *anchor);

// Closes it (the veil tap and every item do this on their own).
void popover_close(void);

// `cb` runs once, when the popover showing now (or being prepared) closes, by
// a tap on the veil or on an item (before the item's action). Opening another
// popover closes this one, and runs it too.
void popover_on_close(void (*cb)(void));

#endif /* POPOVER_H */
