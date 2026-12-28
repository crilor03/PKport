// The player's own camera, see camera.cpp.
#pragma once
#include "guest.h"
struct PadState;
void camera_enable(bool on);
bool camera_enabled();
bool camera_scene();                         // a scene is running: the player has no control
bool camera_film();                             // one made of the engine's own figures plays
void camera_picture();                          // the engine has drawn the world
void camera_options(float speed, bool invert);  // for the right stick
void camera_turn(float right, float up);        // radians, added to what is not yet carried out
void camera_sticks(PadState& s);                // right stick: looks round, and the game does not see it; left stick: remembered
void camera_ages(u64& moved, u64& heard, u64& drawn);       // tests: how long ago a camera was at work, anybody asked for the stick, and the world was drawn
