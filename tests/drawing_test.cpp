// Draws points, lines and a sharp edge with the console's drawing packets in a window nobody sees, and looks at
// the pixels of the finished picture. Usage: drawing_test <folder for the pictures>
#include "image.h"
#include "render.h"
#include "scene.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

static int g_run, g_fail;
static void check(const char* what, bool ok) { g_run++; if (!ok) { g_fail++; printf("FAIL %s\n", what); } }

struct Packet {
    std::vector<u64> d;
    void set(u32 reg, u64 v) { d.push_back(v); d.push_back(reg); }
    void place(float x, float y, u32 rgb) { set(1, rgb | 0x80000000ull); set(5, (u64)(u32)(x * 16) | (u64)(u32)(y * 16) << 16); }
    void send() {
        std::vector<u64> all{d.size() / 2 | 1ull << 15 | 1ull << 60, 14};
        all.insert(all.end(), d.begin(), d.end());
        scene_packet((const u8*)all.data(), (u32)all.size() * 8);
        d.clear();
    }
};

// A loading screen: the background is painted once on each of the two surfaces, then only a small piece changes.
// The pictures come much faster than the screen shows them, and none may be lost on the way.
static int burst(const std::string& folder) {
    Packet p;
    u32 surface = 0;
    auto picture = [&](bool background, int step) {
        surface ^= 0x8c;
        p.set(0x4c, surface | 10ull << 16);
        p.set(0x4e, 0x118 | 1ull << 32);
        p.set(0x47, 1 << 16 | 1 << 17);
        p.set(0x40, 639ull << 16 | 447ull << 48);
        p.set(0x1a, 1);
        if (background) { p.set(0, 6); p.place(0, 0, 0xc08040); p.place(640, 448, 0xc08040); }
        p.set(0, 6); p.place(300, 200, 0x0000ff); p.place(310.0f + (float)step, 210, 0x0000ff);
        p.send();
        scene_display_write(0x12000070, surface | 10 << 9);
        scene_vblank();
    };
    for (int i = 0; i < 6; i++) picture(false, 0);
    for (int i = 0; i < 4; i++) picture(true, 0);
    for (int i = 0; i < 90; i++) picture(false, i);
    Sleep(400);
    for (int i = 0; i < 2; i++) {
        const std::string file = folder + "/burst" + std::to_string(i) + ".png";
        render_photograph(file.c_str());
        picture(false, 90);
        Sleep(400);
        u32 w = 0, h = 0;
        std::vector<u32> px;
        const bool there = pk::load_image(file, w, h, px) && w == 1280 && h == 960;
        check("the picture arrived", there);
        check("the background is there on this surface", there && (px[200 * 1280 + 200] & 0xffffff) == 0xc08040);
    }
    printf("%d checks, %d failures\n", g_run, g_fail);
    fflush(stdout);
    _Exit(g_fail != 0);
}

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    const bool bursting = argc > 2 && std::string(argv[2]) == "burst";
    WNDCLASSA c{};
    c.lpfnWndProc = DefWindowProcA; c.lpszClassName = "drawing_test";
    RegisterClassA(&c);
    HWND w = CreateWindowA("drawing_test", "", WS_POPUP, 0, 0, 1280, 960, nullptr, nullptr, nullptr, nullptr);
    PictureOptions o;
    o.vsync = false;
    o.blend_lines = argc > 2 && !bursting;
    if (bursting) { o.rate = 120; o.vsync = true; }
    if (!w || !render_open(w, 1280, 960, o)) { puts("no renderer"); return 1; }
    if (bursting) return burst(argv[1]);
    Packet p;
    p.set(0x4c, 10ull << 16);                               // picture 0, 640 wide
    p.set(0x4e, 0x118 | 1ull << 32);
    p.set(0x47, 1 << 16 | 1 << 17);                         // depth: always
    p.set(0x40, 639ull << 16 | 447ull << 48);
    p.set(0x1a, 1);
    p.set(0, 6); p.place(0, 0, 0); p.place(640, 448, 0);                                // black
    p.set(0, 0); p.place(100, 50, 0x0000ff);                                            // a red point
    p.set(0, 1); p.place(200, 100, 0x00ff00); p.place(260, 100, 0x00ff00);              // a green line across
    p.set(0, 1); p.place(300, 100, 0xff0000); p.place(300, 160, 0xff0000);              // a blue one down
    p.set(0, 1); p.place(400, 100, 0x0000ff); p.place(460, 160, 0xffffff);              // slanted; one colour, that of its end
    p.set(0, 2 | 8); p.place(100, 200, 0x0000ff); p.place(200, 200, 0x00ff00); p.place(200, 300, 0x00ff00);     // two joined, colours flow
    p.set(0, 6); p.place(400, 300, 0xffffff); p.place(500, 400, 0xffffff);              // a white block with sharp edges
    p.send();
    const std::string file = std::string(argv[1]) + (o.blend_lines ? "/mixed.png" : "/plain.png");
    render_photograph(file.c_str());
    scene_display_write(0x12000070, 10 << 9);
    scene_display_write(0x12000070, 10 << 9 | 1ull << 60);
    scene_vblank();
    u32 iw = 0, ih = 0;
    std::vector<u32> px;
    if (!pk::load_image(file, iw, ih, px) || iw != 1280 || ih != 960) { puts("no picture"); return 1; }
    // Places are given in console pixels; the window shows 639 x 447 of them, about twice as large.
    auto pixel = [&](float x, float y, int shift) { return (int)(px[(size_t)(y * 960 / 447) * 1280 + (size_t)(x * 1280 / 639)] >> shift & 255); };
    auto bright = [&](int x, int y, int shift) { int m = 0; for (float j = -1; j <= 1.5f; j += 0.5f) for (float i = -1; i <= 1.5f; i += 0.5f) m = std::max(m, pixel((float)x + i, (float)y + j, shift)); return m; };
    auto dark = [&](int x, int y) { return !pixel((float)x, (float)y, 0) && !pixel((float)x, (float)y, 8) && !pixel((float)x, (float)y, 16); };
    if (!o.blend_lines) {
        check("a point is there", bright(100, 50, 0) > 120 && bright(100, 50, 8) == 0);
        check("and nothing round it", dark(97, 50) && dark(104, 50) && dark(100, 47) && dark(100, 54));
        check("line across", bright(201, 100, 8) > 120 && bright(230, 100, 8) > 120 && bright(258, 100, 8) > 120 && dark(230, 97) && dark(230, 104) && dark(265, 100));
        check("line down", bright(300, 101, 16) > 120 && bright(300, 158, 16) > 120 && dark(297, 130) && dark(304, 130));
        check("slanted line in the colour of its end", bright(430, 130, 0) > 120 && bright(430, 130, 8) > 120 && dark(430, 124));
        check("joined lines", bright(102, 200, 0) > 150 && bright(198, 200, 8) > 150 && bright(150, 200, 0) > 60 && bright(150, 200, 8) > 60 && bright(200, 250, 8) > 150);
    }
    // Half of the block's first line shows up in the line above it, and its last line is mixed with the black below.
    const int above = pixel(450, 299.5f, 0), first = pixel(450, 301.5f, 0), last = pixel(450, 399.5f, 0);
    printf("line above the block %d, inside %d, last line %d\n", above, first, last);
    check("line above the block", o.blend_lines ? above > 90 && above < 165 : above < 40);
    check("inside of the block", first == 255);
    check("last line of the block", o.blend_lines ? last > 90 && last < 165 : last > 215);
    printf("%d checks, %d failures\n", g_run, g_fail);
    fflush(stdout);
    _Exit(g_fail != 0);
}
