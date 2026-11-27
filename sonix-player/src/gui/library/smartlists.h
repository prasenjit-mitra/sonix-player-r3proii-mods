#ifndef SMARTLISTS_H
#define SMARTLISTS_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// Music > Smart playlists: lists the player keeps by itself -- Recently added,
// Recently played, Top rated (four and five stars, see ratingcard.h) and Never
// played -- each opening as an ordinary track list (medialist.c), so playing,
// queueing and selecting work as everywhere else.
extern lv_obj_t *smartlists_screen;

void smartlists_init(gui_config_t *cfg);

// The Music tile's way in.
void smartlists_open(void);

#endif /* SMARTLISTS_H */
