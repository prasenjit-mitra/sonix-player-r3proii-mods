#ifndef COVERFLOW_H
#define COVERFLOW_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"

// The album carousel: a row of covers, the one in the middle flat and facing
// the user with its reflection under it, the ones either side turned away and
// tucked behind it, swiped left and right with a finger or scrubbed with the
// track along the bottom. The look, the size and the track are Compas Player's
// cover flow; the artwork comes through Sonix's own loader, so large embedded
// pictures work.
//
// A tap on the middle cover turns it round, on the same page, to show the
// album's tracks on its back; a tap on a track plays the album from there. A
// tap on a side cover scrolls to it.
//
// Every cover is decoded ONCE, at one size, and kept in the thumbnail
// database; the turned copies are worked out from it per frame of a drag,
// within a fixed budget of pixels.
//
// It is not a page but a sheet, like the control centre: it comes up over the
// Music grid -- from the Cover Flow tile, or by the pull from the bottom edge
// when that is switched on -- and goes back down by the grip at the top or a
// downward drag on the covers.

void coverflow_init(gui_config_t *cfg);

// Brings the sheet up on its own, without a finger on it: what the Cover Flow
// tile on the Music page does. Safe to call when the library is closed: it says
// so rather than opening an empty page.
void coverflow_open(void);

// The setting behind the pull from the bottom edge. Off by default; the tile
// works either way.
bool coverflow_enabled(void);
void coverflow_set_enabled(bool on);

// Puts the pull that opens the carousel on a page's grid -- the object its
// tiles bubble their presses to. Only the Musica page asks for it. The gesture
// starts only in the bottom band of the screen and only after a good upward
// travel, so taps on the tiles are untouched; while the setting is off it
// refuses, so switching it does not need the page rebuilt.
//
// The way back out is the grip at the top of the carousel pulled downwards, or
// a downward drag on the covers: sideways belongs to the row.
void coverflow_attach_edge(lv_obj_t *grid, gui_config_t *cfg);

// True while that pull is being followed, and for one tick afterwards. The
// gesture starts on a tile, and the tile still gets its CLICKED when the finger
// lifts, so every handler on the Musica grid has to ask -- otherwise the sheet
// comes up with Generi or Esplora opened behind it.
bool coverflow_drag_active(void);
// The sheet is up (or on its way); the home swipe puts it away without a slide.
bool coverflow_is_open(void);
void coverflow_close(void);

// The sheet itself, for the home swipe to move with the finger.
lv_obj_t *coverflow_sheet_obj(void);

// A track's rating changed (the rating card): its row on the turned-round
// cover shows the new one.
void coverflow_rating_changed(const char *path);

#endif /* COVERFLOW_H */
