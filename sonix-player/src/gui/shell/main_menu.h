#ifndef MAIN_MENU_H
#define MAIN_MENU_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

extern lv_obj_t *main_menu_screen;

void main_menu_init(gui_config_t *cfg);

// The home page as tiles (the default) or as a list ([ui] home_list).
bool main_menu_is_list(void);
void main_menu_set_list(bool on);

// The phone-style home ([ui] home_springboard, our change): pages of icons, a
// dock and a now-playing widget, over the tiles. Choosing Grid or List turns it
// off.
bool main_menu_is_springboard(void);
void main_menu_set_springboard(bool on);
void main_menu_init_springboard(gui_config_t *cfg);

#endif
