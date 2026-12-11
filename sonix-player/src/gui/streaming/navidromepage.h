#ifndef NAVIDROMEPAGE_H
#define NAVIDROMEPAGE_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The Navidrome (Subsonic) pages: the main one, sign-in, search, settings and
// the results list. The Qobuz pages' twin (qobuzpage.c), on subsonic.h and
// subsoniccache.h.
void navidromepage_init(gui_config_t *cfg);

// Names the tile, the menu entry and the page after the signed-in server, and
// gives the tile Navidrome's icon or a neutral one. Cheap when nothing changed.
void navidromepage_name_refresh(void);

// The main page, for the streaming grid.
extern lv_obj_t *navidrome_screen;

// Opens the track list of a Navidrome album from outside (the player's "show
// album"). False when it cannot be done (not signed in, missing id).
bool navidromepage_open_album(const char *album_id, const char *title);

// Stars or unstars a track on the server, on a thread of its own; `done` is
// called on that thread.
void navidromepage_star_track(const char *sid, bool add, void (*done)(bool ok, const char *error, void *user),
							  void *user);
// Rates a track on the server in whole stars (0 takes it away), on a thread
// of its own; `done` is called on that thread.
void navidromepage_rate_track(const char *sid, int stars, void (*done)(bool ok, const char *error, void *user), void *user);

// The list page, for callers that need to know where back leads.
extern lv_obj_t *navidrome_list_screen;

#endif /* NAVIDROMEPAGE_H */
