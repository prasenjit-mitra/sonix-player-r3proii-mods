#ifndef HOSTINPUT_H
#define HOSTINPUT_H

// Simulator only: scripted touches read from /tmp/sonix/input (hostinput.c).
#ifdef HOST_BUILD
#include "lvgl/lvgl.h"
void hostinput_init(void);
#endif

#endif /* HOSTINPUT_H */
