#pragma once
// The fork's Homelab page: services up/down, a few server stats and what's
// playing on Jellyfin, over everything else (lv_layer_top, under the update
// screen). Swipe sideways on the meters to open it; a tap, a swipe, any
// button or HOMELAB_UI_SHOW_MS closes it. Data comes from homelab.h.
// With `cy` set, the board also cycles between the meters and the page on
// its own, but never over an alert, the screensaver face, an update or a
// dark panel, and only while the data is fresh.
#include <stdint.h>
#include "homelab.h"

#define HOMELAB_UI_SHOW_MS    90000u    // goes back to the meters on its own
#define HOMELAB_UI_STALE_MS  180000u    // no data this long: marked stale

// New data from the app; redraws the page if it is up.
void homelab_ui_set(const HomelabData* d);
void homelab_ui_show(void);
void homelab_ui_hide(void);
void homelab_ui_toggle(void);
bool homelab_ui_visible(void);
// loop(): the timeout, and staying in front of the screensaver face.
void homelab_ui_tick(void);
// The panel turned: build it again for the new size.
void homelab_ui_relayout(void);
