// The player's own camera, see camera.cpp.
#pragma once
struct PadState;
void camera_enable(bool on);
bool camera_enabled();
void camera_options(float speed, bool invert);  // for the right stick
void camera_turn(float right, float up);        // radians, added to what is not yet carried out
void camera_sticks(PadState& s);                // right stick: looks round, and the game does not see it; left stick: remembered
