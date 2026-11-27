// Music > Smart playlists -- see smartlists.h.
#include "src/gui/library/smartlists.h"

#include "src/gui/library/medialist.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/system/core/lang.h"
#include "src/system/library/library.h"

lv_obj_t *smartlists_screen;

static void open_added(void) {
	medialist_open(tr("smart_recently_added"), LIBRARY_LIST_RECENTLY_ADDED, LIBRARY_FILTER_NONE, NULL);
}

static void open_played(void) {
	medialist_open(tr("smart_recently_played"), LIBRARY_LIST_RECENTLY_PLAYED, LIBRARY_FILTER_NONE, NULL);
}

static void open_rated(void) {
	medialist_open(tr("smart_top_rated"), LIBRARY_LIST_TOP_RATED, LIBRARY_FILTER_NONE, NULL);
}

static void open_never(void) {
	medialist_open(tr("smart_never_played"), LIBRARY_LIST_NEVER_PLAYED, LIBRARY_FILTER_NONE, NULL);
}

void smartlists_open(void) { switch_screen(smartlists_screen); }

void smartlists_init(gui_config_t *cfg) {
	const grid_entry_t entries[] = {
		{"smart_recently_added", &icon_menu_smart_added, NULL, open_added},
		{"smart_recently_played", &icon_menu_smart_played, NULL, open_played},
		{"smart_top_rated", &icon_menu_smart_rated, NULL, open_rated},
		{"smart_never_played", &icon_menu_smart_never, NULL, open_never},
	};
	// Two by three like the other tiled pages, so a tile here is the size of a
	// tile there.
	gridpage_build(smartlists_screen, cfg, entries, (int)(sizeof(entries) / sizeof(entries[0])), 2, 3, true);
	settingsrow_title(smartlists_screen, cfg, "smart_playlists");
}
