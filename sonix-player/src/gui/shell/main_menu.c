#include "main_menu.h"

#include <stdint.h>

#include "src/gui/library/audiobooks.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/morepage.h"
#include "src/gui/library/music.h"
#include "src/gui/settings/settings.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/wireless/wireless.h"
#include "src/gui/shell/switcher.h"
#include "src/system/core/config.h"

#include "lvgl/lvgl.h"

lv_obj_t *main_menu_screen;

// Music and Audiobooks both open with the card out or at a computer, and say
// so on their own page.
static const grid_entry_t ENTRIES[] = {
	{"music", &icon_menu_music, &music_screen, NULL},
	{"streaming", &icon_menu_streaming, &streaming_screen, NULL},
	{"wireless", &icon_menu_wireless, &wireless_screen, NULL},
	{"audiobooks", &icon_menu_audiobooks, &audiobooks_screen, NULL},
	// The door to the More page, which holds the DAC and anything else that
	// does not fit. The main menu has exactly six tiles, and one of them has to
	// be able to keep growing.
	{"more", &icon_menu_more, &morepage_screen, NULL},
	{"settings", &icon_menu_settings, &settings_screen, NULL},
};
#define ENTRY_COUNT ((int)(sizeof(ENTRIES) / sizeof(ENTRIES[0])))

static lv_obj_t *menu_grid;
static gui_config_t *menu_cfg;

bool main_menu_is_list(void) { return config_get_bool("ui", "home_list", false); }

void main_menu_set_list(bool on) {
	config_set_bool("ui", "home_list", on);
	config_save();
	if (menu_grid) {
		gridpage_set_list_mode(menu_grid, on);
		gridpage_set_entries(menu_grid, menu_cfg, ENTRIES, ENTRY_COUNT, 2, 3, false);
	}
}

void main_menu_init(gui_config_t *cfg) {
	menu_cfg = cfg;
	menu_grid = gridpage_build(main_menu_screen, cfg, ENTRIES, ENTRY_COUNT, 2, 3, false);
	if (main_menu_is_list()) {
		gridpage_set_list_mode(menu_grid, true);
		gridpage_set_entries(menu_grid, cfg, ENTRIES, ENTRY_COUNT, 2, 3, false);
	}
}
