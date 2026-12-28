// Skipping scenes, their texts and films: the console's cross is held for a moment, and a ring fills meanwhile.
// For the two films when the game starts, one press is enough.
#pragma once
#include "guest.h"
struct SkipView {
    float progress = 0;                         // how full the ring is
    bool offer = false, skipping = false;       // the sign belongs on the screen; a scene is being skipped
    bool quick = false;                         // one press is enough
};
void skip_vblank();                             // once a field, before the game is told about the controller
bool skip_takes_cross();                        // the button that skipped is not a jump: the game hears nothing until it is let go
SkipView skip_view();                           // any thread
void skip_film(bool playing, bool quick = false);
void skip_film_press();                         // a key or a mouse button that ends a quick one, whatever it is in the game
bool skip_scene();                              // a scene is running that does not wait for the player
bool skip_film_wanted();
bool skip_film_playing();
