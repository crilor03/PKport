// Turns drawing packets into textures, state and triangles for the renderer.
#pragma once
#include "guest.h"

void scene_packet(const u8* data, u32 bytes);
void scene_packet_ring(const u8* memory, u32 size, u32 start); // packet that may wrap around its buffer
void scene_display_write(u32 addr, u64 value);                 // which picture the screen shows
void scene_vblank();
void scene_hold(bool on);                                      // while a video is on screen
bool scene_save(const char* png);
void scene_trace(const char* path);                            // starts a draw list, or ends it with null
u64 scene_shown();                                             // pictures presented so far
void scene_report();
