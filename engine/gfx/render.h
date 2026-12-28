// Native renderer interface (Direct3D 11). Knows nothing about the console.
#pragma once
#include "guest.h"
#include <vector>

struct Vertex { float x, y, z; u8 color[4]; float s, t, q, fog; u32 motion; };  // motion: index into Frame::motions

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

enum class Effect : u32 {
    KeepTopBit,         // every channel becomes 128 or 0
    GreenToAlpha,       // alpha takes the value of green, blue that of red
};

// One picture of the game as a list of steps, so that it can be drawn again at any moment between the
// previous picture and this one.
struct Motion { float m[16], cx, cy, pad[2]; };  // row major; takes (x, y, z, 1) * w back to the previous picture; centre of the view
struct Frame {
    struct Step { bool effect = false; Effect which{}; DrawState state; u32 first = 0, count = 0; };
    std::vector<Step> steps;
    std::vector<Vertex> vertices;
    std::vector<Motion> motions{1};         // 0 is unused: flat things and copies do not move
    u32 shown = 0, height = 448;            // which surface goes on screen
    float wide = 1;                         // how much wider than 4:3 the view is
    float margin = 0;                       // extra view around the edges, hidden unless the camera turns
    bool still = true;                      // nothing to interpolate: first picture, camera cut, video
    std::vector<u32> image;                 // a video picture instead of steps
    u32 image_w = 0, image_h = 0;
    double time = 0;                        // seconds; when the console would have shown it
};

enum class TextureFilter { Original, Sharp, Pixel };
struct PictureOptions {
    TextureFilter filter = TextureFilter::Original;
    float scale = 0;                        // internal resolution: 0 matches the window, N is N times 640x448
    float aspect = 0;                       // 0 follows the window, otherwise width / height
    float rate = 60;                        // pictures per second; above 60 enables the pictures in between
    bool vsync = true;
    bool blend_lines = false;               // each line half mixed with the next, as the console does against the flicker of televisions
};
bool render_open(void* window, u32 width, u32 height, const PictureOptions& options);
void render_set_rate(float rate);           // the window moved to another screen
bool render_ready();
TextureFilter render_filter();
void render_resize(u32 width, u32 height);
float render_widening();                    // the wider view the window has room for, 1 to 1.6
float render_margin();                      // extra view needed for pictures in between
bool render_has_image(u64 key);
void render_add_image(u64 key, u32 w, u32 h, const u32* rgba);
void render_submit(Frame&& f);
void render_replay(float t);                // tests: draws the last picture again, 0 = as the one before, 1 = as itself
u64 render_shown();                         // pictures given to the screen, those in between included
void render_window(u32& width, u32& height);
void render_overlay(u32 w, u32 h, const u32* rgba, float seconds);  // slides in over the picture; premultiplied colours
bool render_overlay_busy();
void render_corner(u32 w, u32 h, const u32* rgba, float height, float alpha);     // a sign in the upper right corner, `height` of the window's; stays until alpha is 0
void render_dim(float light);              // 1: the picture as it is, 0: black
void render_photograph(const char* png);    // tests: the next picture exactly as the window gets it
bool render_write_png(const char* png, u32 w, u32 h, const u32* rgba);
bool render_save(u32 target, u32 height, const char* png);
bool render_pixels(u32 target, u32 height, u32& w, u32& h, std::vector<u32>& rgba);     // tests: what is on that surface