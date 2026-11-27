#ifndef MAIN_MENU_H
#define MAIN_MENU_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

extern lv_obj_t *main_menu_screen;

void main_menu_init(gui_config_t *cfg);

// The home page as tiles (the default) or as a list ([ui] home_list).
bool main_menu_is_list(void);
void main_menu_set_list(bool on);

#endif
