// Native renderer interface (Direct3D 11). Knows nothing about the console.
#pragma once
#include "guest.h"

struct Vertex { float x, y, z; u8 color[4]; float s, t, q, fog; };

enum class Texturing : u32 { None, Image, Target32, Target24, Target16 };
enum class Factor : u8 { Zero, One, Source, InvSource, Dest, InvDest };
enum class BlendOp : u8 { Add, SubtractFromDest };

struct DrawState {
    u32 target = 0, target_width = 640;     // which surface to draw to
    bool sixteen_bit = false;
    u32 depth = 0;
    bool depth_write = true;
    u8 depth_test = 1;                      // 0 never, 1 always, 2 nearer or equal, 3 nearer
    u8 write_mask = 15;                     // red 1, green 2, blue 4, alpha 8
    Factor src = Factor::One, dst = Factor::Zero;
    BlendOp op = BlendOp::Add;
    s32 scissor[4] = {0, 0, 640, 448};      // left, top, right, bottom
    Texturing texturing = Texturing::None;
    u64 texture = 0;                        // image key or target number
    u32 texture_width = 1, texture_height = 1; // size the coordinates refer to
    bool wrap_s = true, wrap_t = true, linear = true;
    bool decal = false, texture_alpha = false, fog = false;
    float alpha0 = 0, alpha1 = 1;           // alpha of formats without their own
    bool alpha_zero_if_black = false;
    u8 alpha_test = 1;                      // console order: never, always, <, <=, ==, >=, >, !=
    float alpha_ref = 0;
    u8 dest_alpha_test = 0;                 // 0 off, 1 needs clear, 2 needs set
    float fog_color[3] = {0, 0, 0};
    float premultiply = 1;                  // constant factor on the source colour
    bool premultiply_alpha = false;         // multiply the source colour by its alpha
    float constant_factor = -1;             // blend factor to use instead of source alpha
    bool operator==(const DrawState&) const = default;
};

bool render_open(void* window, u32 width, u32 height, u32 scale);
bool render_ready();
void render_resize(u32 width, u32 height);
bool render_has_image(u64 key);
void render_add_image(u64 key, u32 w, u32 h, const u32* rgba);
bool render_has_target(u32 target);
void render_load_target(u32 target, u32 width, u32 w, u32 h, const u32* rgba, u32 x, u32 y);
void render_draw(const DrawState& s, const Vertex* v, u32 count);
enum class Effect : u32 {
    KeepTopBit,         // every channel becomes 128 or 0
    GreenToAlpha,       // alpha takes the value of green, blue that of red
};
void render_effect(u32 target, Effect e);
void render_present(u32 target, u32 height);
void render_present_image(u32 w, u32 h, const u32* rgba); // whole-screen picture, used by videos
bool render_write_png(const char* png, u32 w, u32 h, const u32* rgba);
bool render_save(u32 target, u32 height, const char* png);
