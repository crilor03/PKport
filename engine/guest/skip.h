// Skipping scenes, their texts and films: the console's cross is held for a moment, and a ring fills meanwhile.
#pragma once
#include "guest.h"
struct SkipView {
    float progress = 0;                         // how full the ring is
    bool offer = false, skipping = false;       // something can be skipped and the player has touched a button; it is being skipped
};
void skip_vblank();                             // once a field, before the game is told about the controller
bool skip_takes_cross();                        // the button that skipped is not a jump: the game hears nothing until it is let go
SkipView skip_view();                           // any thread
void skip_film(bool playing);
bool skip_film_wanted();
bool skip_film_playing();
