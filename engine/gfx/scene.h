// Turns drawing packets into textures, state and triangles for the renderer.
#pragma once
#include "guest.h"
#include <vector>

void scene_packet(const u8* data, u32 bytes);
struct Placement { float m[16]; u64 look; };                   // matrix of a vertex program's packet, four columns; its looks
void scene_packet_alone(const u8* data, u32 bytes, const Placement& at);           // a complete packet, whatever else is in progress
void scene_display_write(u32 addr, u64 value);                 // which picture the screen shows
void scene_vblank();
void scene_view(float wide, float margin);                     // the view the game is about to draw with
void scene_hold(bool on);                                      // while a video is on screen
bool scene_save(const char* png);
bool scene_pixels(u32& w, u32& h, std::vector<u32>& rgba);     // tests: the same, not saved
void scene_log_motions(bool on);                               // tests: what was not recognised, or might be something else
void scene_trace(const char* path);                            // starts a draw list, or ends it with null
void scene_count(u64 texture);                                // tests: how much of this texture is drawn on the screen
void scene_counted(u32& triangles, float& area);              // since the last question
u64 scene_shown();                                             // pictures presented so far
void scene_report();
bool scene_playing();                                                        // the panel with the hero's health was in the last picture
bool scene_asks();                                                           // a button is on the screen: the game waits for the player
// Other pictures for the buttons in the game's lettering: sets 1 to 3, four times as large as the original (set 0).
struct PromptPlace { u32 x0, y0, x1, y1; };                    // of a button, in the original's 256 x 256
void scene_prompts(u32 set, const std::vector<PromptPlace>& places, std::vector<u32>&& pictures);     // before the game starts
void scene_prompt_set(u32 set);                                // from the next picture on; any thread
