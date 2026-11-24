#pragma once
/* Ported from Compas Player (https://github.com/Starnished66/compas-player,
 * src/ui/widgets/cover_flow/, GPL-3.0) for Sonix Player's horizontal cover flow.
 * Unchanged apart from the file names it includes. */
#include <stdint.h>

/* Transparent padding includes the downward shadow around the 46 x 28 cap. */
#define COVER_FLOW_CAP_WIDTH 54
#define COVER_FLOW_CAP_HEIGHT 40
void cover_flow_cap_render(uint8_t * pixels, int width, int height, int stride);
