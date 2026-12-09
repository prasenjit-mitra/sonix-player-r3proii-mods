#ifndef HOMEGESTURE_H
#define HOMEGESTURE_H

#include <stdbool.h>

// Swipe up from the bottom edge, from any page, goes to the home screen, as
// Android's gesture navigation does. Taps, scrolls and every other gesture,
// the bottom strip included, reach the pages exactly as before: see
// homegesture.c for how the two are told apart.
//
// Call once every pointer input device exists (after hostinput_init() in the
// simulator). Wraps each one's read callback.
void homegesture_attach_all(void);

// True while a home swipe owns the finger or its slide is still running.
bool homegesture_active(void);

#endif
