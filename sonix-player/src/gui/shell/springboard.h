#ifndef SPRINGBOARD_H
#define SPRINGBOARD_H

#include <stdbool.h>

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"

// The phone-style home (our change; Settings > Appearance > Home screen >
// Springboard): pages of app icons over a wallpaper, a dock, a Connections
// folder, and a now-playing widget on the first page that follows whatever is
// playing -- a track, a stream, a station, a podcast, a book. Press and hold an
// icon and they all jiggle: drag one to another place, page, the dock or the
// folder. The arrangement is kept in the config ([ui] sb_*).
//
// Built once on the main menu's screen, over the classic tiles, and shown or
// hidden by main_menu.c.

void springboard_init(gui_config_t *cfg, lv_obj_t *screen);
void springboard_set_active(bool on);
bool springboard_active(void);

// The wallpaper: one of the gradients, or the playing track's cover blurred
// ([ui] sb_wallpaper).
typedef enum {
	SB_WALL_DUSK,
	SB_WALL_OCEAN,
	SB_WALL_FOREST,
	SB_WALL_GRAPHITE,
	SB_WALL_COVER,
	SB_WALL_COUNT,
} sb_wallpaper_t;

sb_wallpaper_t springboard_wallpaper(void);
void springboard_set_wallpaper(sb_wallpaper_t w);

// Puts every icon back where a first start puts it.
void springboard_reset_layout(void);
// The home swipe made on the home screen: closes an open folder, else ends
// editing, else goes back to the first page.
void springboard_home_swipe(void);

// Whether the home is being edited (its status bar is put away meanwhile).
bool springboard_editing(void);

#endif
