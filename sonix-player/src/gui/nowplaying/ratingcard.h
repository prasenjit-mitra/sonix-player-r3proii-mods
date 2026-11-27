#ifndef RATINGCARD_H
#define RATINGCARD_H

#include "lvgl/lvgl.h"

// The stars of one track: a card over a dimmed page with the track's name and
// five stars. A tap on a star gives the track that many and closes the card; a
// tap on the star it already has takes the rating away; a tap beside the card
// closes it with nothing changed. Kept in the index by path
// (library_set_track_rating) and read by the Top rated list.
//
// Interface thread only.
void ratingcard_open(const char *path, const char *title);

#endif /* RATINGCARD_H */
