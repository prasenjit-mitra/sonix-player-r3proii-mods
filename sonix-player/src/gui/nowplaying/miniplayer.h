#ifndef MINIPLAYER_H
#define MINIPLAYER_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

// The mini player: a bar floating over the foot of every page while a track is
// loaded and the player is put away, as music apps have it -- the cover, the
// title and the artist, play or pause, and next. A tap on it brings the player
// back up from under it.
//
// Not over the main menu (its dock is there), Cover Flow (its slider is),
// while a keyboard is up, or wherever the pages have taken the whole screen
// (a game, a scan); and not while the player itself is up.
//
// The pages' scrolling lists get room at their ends for it while it is up, so
// their last rows can still be scrolled clear of it.
//
// Interface thread only.
void miniplayer_init(gui_config_t *cfg);

// Looks again at whether the bar should be up, at once rather than at the next
// poll: after the player has been put away, say.
void miniplayer_sync(void);

// The bar's top edge on the screen while it is up, or the screen's height when
// it is not: where the player shrinks to and grows from.
int miniplayer_top(void);
// Where the bar's top edge is when it is up, whether it is or not: what the
// player shrinks down to and grows up from.
int miniplayer_dock_top(void);

// Something on a page that runs to the screen's foot without scrolling -- the
// A-Z strip -- made shorter while the bar is up, rather than sat over.
void miniplayer_shorten_with(lv_obj_t *obj);

#endif
