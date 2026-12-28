#include "scene.h"

#include "frontend.h"
#include "mod_layer.h"
#include "render.h"
#include "sharpen.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
// --- texture memory ----------------------------------------------------------
// Textures arrive in the console's block-interleaved order and are sometimes
// written in one format and read in another, so the exact order matters.
constexpr u32 kMemory = 4 << 20;
u8 g_mem[kMemory];
u32 g_page_version[512], g_version = 1;

enum Format : u32 { C32 = 0, C24 = 1, C16 = 2, C16S = 10, T8 = 19, T4 = 20, T8H = 27, T4HL = 36, T4HH = 44 };
const u8 kBlock32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
const u8 kBlock16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
const u8 kBlock16S[8][4] = {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27}, {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}};
const u8 kCol32[2][8] = {{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}};
const u8 kCol16[2][16] = {{0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27}, {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31}};
const u8 kCol8[4][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54},
                         {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
                         {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23},
                         {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}};
const u8 kCol4[4][8] = {{0, 8, 32, 40, 64, 72, 96, 104}, {16, 24, 48, 56, 80, 88, 112, 120}, {65, 73, 97, 105, 1, 9, 33, 41}, {81, 89, 113, 121, 17, 25, 49, 57}};

struct Layout { u32 pw, ph, bits; std::vector<u32> at; };   // position inside a page, in pixels of that format
Layout build(u32 pw, u32 ph, u32 bits, auto fn) {
    Layout l{pw, ph, bits, std::vector<u32>(pw * ph)};
    for (u32 y = 0; y < ph; y++) for (u32 x = 0; x < pw; x++) l.at[y * pw + x] = fn(x, y);
    return l;
}
const Layout& layout(u32 f) {
    static const Layout l32 = build(64, 32, 32, [](u32 x, u32 y) { return kBlock32[y / 8][x / 8] * 64 + (y / 2 & 3) * 16 + kCol32[y & 1][x & 7]; });
    static const Layout l16 = build(64, 64, 16, [](u32 x, u32 y) { return kBlock16[y / 8][x / 16] * 128 + (y / 2 & 3) * 32 + kCol16[y & 1][x & 15]; });
    static const Layout l16s = build(64, 64, 16, [](u32 x, u32 y) { return kBlock16S[y / 8][x / 16] * 128 + (y / 2 & 3) * 32 + kCol16[y & 1][x & 15]; });
    static const Layout l8 = build(128, 64, 8, [](u32 x, u32 y) {
        u32 col = y / 4 & 3, row = (y & 3) ^ 0, v = kCol8[row][(x & 15) ^ (0)];
        if (col & 1) v = kCol8[row][(x & 15) ^ 4];          // odd columns swap their halves
        return kBlock32[y / 16][x / 16] * 256 + col * 64 + v;
    });
    static const Layout l4 = build(128, 128, 4, [](u32 x, u32 y) {
        u32 col = y / 4 & 3, row = y & 3, i = x & 7;
        if (col & 1) i ^= 4;
        return kBlock16[y / 16][x / 32] * 512 + col * 128 + kCol4[row][i] + (x / 8 & 3) * 2;
    });
    switch (f) {
    case C16: return l16;
    case C16S: return l16s;
    case T8: return l8;
    case T4: return l4;
    default: return l32;
    }
}
struct Cursor {                                             // pixel index of (x, y) for a surface
    const Layout& l; u32 base, width;
    Cursor(u32 f, u32 block, u32 bw) : l(layout(f)), base(block * 256), width(std::max(1u, bw * 64 / l.pw)) {}
    u32 operator()(u32 x, u32 y) const {
        return (base / 1) * 8 / l.bits + ((y / l.ph) * width + x / l.pw) * (65536 / l.bits) + l.at[(y % l.ph) * l.pw + x % l.pw];
    }
};
void touch(u32 byte) { g_page_version[(byte % kMemory) >> 13] = g_version; }

// --- registers ---------------------------------------------------------------
union Reg { u64 v; };
u64 R[128];
u32 g_clut[512];
struct Path { u32 loops = 0, nreg = 0, reg = 0, flg = 0; u64 regs = 0; bool eop = true; } g_path;
struct Upload { u32 x = 0, y = 0, carry = 0; bool active = false; u8 part[4]; } g_up;
std::map<std::string, u64> g_notes;
void note(const std::string& s) { g_notes[s]++; }
std::map<const char*, u64> g_fixed_notes;                   // literals, counted often: no text is built
void note(const char* s) { g_fixed_notes[s]++; }

u32 bits(u64 v, int at, int n) { return (u32)(v >> at & ((1ull << n) - 1)); }

// --- the picture being recorded ------------------------------------------------
// Every packet of the vertex programs comes with the matrix that placed it. Comparing it with the matrix
// the same object had in the previous picture tells how it moved, and so where it is in between.
using Matrix = std::array<double, 16>;                      // row major, rows x y z w in final picture units
struct Placed {
    float raw[16]; bool flat; bool known = false;           // known: `m` has been worked out
    Matrix m; float cx = 320, cy = 224;
    std::vector<u64> looks;                                 // what its packets look like, whatever their position
    u32 vertices = 0, sample[4]{}, samples = 0;
    float at[4][2]{};                                       // where those vertices were in the picture
};
Frame g_frame_now;
std::vector<Placed> g_placed(1), g_placed_before;
std::unordered_map<u64, std::vector<u32>> g_look_before;
std::vector<u8> g_flat;                                     // per triangle: drawn on the screen, not in the world
std::set<u32> g_surfaces;                                   // surfaces drawn to so far
bool g_whole_places = false;
u32 g_place;                                                // entry of g_placed for the packet in progress
bool g_flat_now = true;
float g_z_unit = 1;
void record(const DrawState& s, const Vertex* v, u32 count) {
    g_surfaces.insert(s.target);
    g_frame_now.steps.push_back({false, {}, s, (u32)g_frame_now.vertices.size(), count});
    g_frame_now.vertices.insert(g_frame_now.vertices.end(), v, v + count);
    g_flat.resize(g_frame_now.vertices.size() / 3, 1);
}

// --- uploads -----------------------------------------------------------------
void upload(const u8* p, u32 n) {
    if (!g_up.active) return;
    u64 b = R[0x50], pos = R[0x51], size = R[0x52];
    u32 f = bits(b, 56, 6), w = bits(size, 0, 12), h = bits(size, 32, 12), dx = bits(pos, 32, 11), dy = bits(pos, 48, 11);
    Cursor c(f, bits(b, 32, 14), bits(b, 48, 6));
    if (!w) return;
    auto next = [&] { if (++g_up.x == w) { g_up.x = 0; if (++g_up.y == h) g_up.active = false; } };
    u32 i = 0;
    if (f == C32 || f == T8) {                              // the common formats, a run of pixels at a time
        const u32 size1 = f == C32 ? 4 : 1;
        const Layout& l = c.l;
        while (i + size1 <= n && g_up.active) {
            u32 x = dx + g_up.x, y = dy + g_up.y, px = x % l.pw, run = std::min({l.pw - px, w - g_up.x, (n - i) / size1});
            u32 page = c.base + ((y / l.ph) * c.width + x / l.pw) * 8192;
            const u32* row = &l.at[(y % l.ph) * l.pw + px];
            if (size1 == 4) for (u32 k = 0; k < run; k++, i += 4) memcpy(g_mem + (page + row[k] * 4) % kMemory, p + i, 4);
            else for (u32 k = 0; k < run; k++) g_mem[(page + row[k]) % kMemory] = p[i++];
            for (u32 b = 0; b <= 8191; b += 8191) touch(page + b);
            g_up.x += run - 1;
            next();
        }
        return;
    }
    while (i < n && g_up.active) {
        u32 at = c(dx + g_up.x, dy + g_up.y);
        switch (f) {
        case C32: { u32 o = at * 4 % kMemory; memcpy(g_mem + o, p + i, 4); touch(o); i += 4; next(); break; }
        case C24: {
            g_up.part[g_up.carry++] = p[i++];
            if (g_up.carry == 3) { u32 o = at * 4 % kMemory; memcpy(g_mem + o, g_up.part, 3); touch(o); g_up.carry = 0; next(); }
            break;
        }
        case C16: case C16S: { u32 o = at * 2 % kMemory; memcpy(g_mem + o, p + i, 2); touch(o); i += 2; next(); break; }
        case T8: { u32 o = at % kMemory; g_mem[o] = p[i++]; touch(o); next(); break; }
        case T8H: { u32 o = (at * 4 + 3) % kMemory; g_mem[o] = p[i++]; touch(o); next(); break; }
        case T4:
            for (u32 k = 0; k < 2 && g_up.active; k++) {
                u32 q = c(dx + g_up.x, dy + g_up.y), o = q / 2 % kMemory, v = p[i] >> k * 4 & 15;
                g_mem[o] = (u8)(q & 1 ? (g_mem[o] & 15) | v << 4 : (g_mem[o] & 0xf0) | v);
                touch(o);
                next();
            }
            i++;
            break;
        default: note("upload format not supported: " + std::to_string(f)); g_up.active = false;
        }
    }
}
void upload_done() {
    // A picture written straight into something we draw to must appear there too.
    u64 b = R[0x50], pos = R[0x51], size = R[0x52];
    u32 f = bits(b, 56, 6), block = bits(b, 32, 14), bw = bits(b, 48, 6), w = bits(size, 0, 12), h = bits(size, 32, 12);
    if ((f != C32 && f != C24) || block % 32 || !g_surfaces.count(block / 32) || !w || !h) return;
    u32 dx = bits(pos, 32, 11), dy = bits(pos, 48, 11);
    std::vector<u32> t(w * h);
    Cursor c(f, block, bw);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
        memcpy(&t[y * w + x], g_mem + c(dx + x, dy + y) * 4 % kMemory, 4);
        if (f == C24) t[y * w + x] |= 0x80000000u;
    }
    static u64 serial = 1ull << 63;
    render_add_image(++serial, w, h, t.data());
    DrawState s;
    s.target = block / 32; s.target_width = bw * 64; s.depth = ~0u; s.depth_write = false;
    s.texturing = Texturing::Image; s.texture = serial; s.linear = false; s.decal = s.texture_alpha = true;
    s.wrap_s = s.wrap_t = false;
    s.scissor[2] = (s32)bw * 64; s.scissor[3] = 512;
    Vertex q[6];
    static const u8 cx[6] = {0, 1, 0, 1, 1, 0}, cy[6] = {0, 0, 1, 0, 1, 1};
    for (int i = 0; i < 6; i++) q[i] = {(float)(dx + cx[i] * w), (float)(dy + cy[i] * h), 0, {128, 128, 128, 128}, (float)cx[i], (float)cy[i], 1, 1, 0};
    record(s, q, 6);
    note("picture copied into a drawing surface");
}

// --- textures ----------------------------------------------------------------
u32 expand16(u32 v, u64 texa) {
    u32 c = (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19;
    u32 a = v >> 15 ? bits(texa, 32, 8) : (bits(texa, 15, 1) && !(v & 0x7fff)) ? 0 : bits(texa, 0, 8);
    return c | a << 24;
}
void load_clut(u64 tex0) {
    u32 f = bits(tex0, 20, 6), cbp = bits(tex0, 37, 14), cf = bits(tex0, 51, 4), csa = bits(tex0, 56, 5);
    if (!bits(tex0, 61, 3) || (f != T8 && f != T4 && f != T8H && f != T4HL && f != T4HH)) return;
    bool small = f == T4 || f == T4HL || f == T4HH;
    if (bits(tex0, 55, 1)) note("linear palette layout is not supported");
    Cursor c(cf, cbp, 1);
    for (u32 i = 0; i < (small ? 16u : 256u); i++) {
        u32 x = small ? i & 7 : (i & 7) | (i >> 1 & 8), y = small ? i >> 3 : (i >> 4 & 14) | (i >> 3 & 1);
        u32 v = 0;
        if (cf == C32) memcpy(&v, g_mem + c(x, y) * 4 % kMemory, 4);
        else { u16 h; memcpy(&h, g_mem + c(x, y) * 2 % kMemory, 2); v = expand16(h, R[0x3b]); }
        g_clut[((csa & 15) * 16 + i) & 511] = v;
    }
}
std::vector<u32> g_texels;
struct Cached { u64 content = 0; u32 version = 0; };
std::map<std::pair<u64, u64>, Cached> g_cache;

// --- the buttons in the game's lettering -----------------------------------------
constexpr u64 kLettering = 0x9a6087e3238549d2;              // all letters and buttons are in this one texture
struct Buttons { std::vector<PromptPlace> places; std::vector<u32> pictures, whole; } g_buttons[4];
std::atomic<u32> g_button_set{0};
void make_lettering(u32 w, u32 h);
u64 lettering_key(u32 set) { return kLettering ^ (u64)set << 56; }

// --- signs, letters and panels, sharper --------------------------------------------
// What the game draws on the screen, not in its world, are small pictures. Each is made larger once, beside the game;
// until that is done the small one is shown.
std::atomic<bool> g_sharp{false};
struct Small { u32 w, h; std::vector<u32> px; bool asked = false; };
std::unordered_map<u64, Small> g_small;                     // pictures as they came, by their key
struct Sharper {
    std::mutex lock;
    std::condition_variable signal;
    std::vector<std::pair<u64, Small>> work;
    bool running = false;
    void add(u64 key, Small&& s) {
        std::lock_guard l(lock);
        work.emplace_back(key, std::move(s));
        if (!running) { running = true; std::thread([this] { run(); }).detach(); }
        signal.notify_one();
    }
    void run() {
        for (;;) {
            std::pair<u64, Small> job;
            { std::unique_lock l(lock); signal.wait(l, [&] { return !work.empty(); }); job = std::move(work.front()); work.erase(work.begin()); }
            const Small& s = job.second;
            const u32 times = std::max(s.w, s.h) <= 256 ? 4 : 2;
            const std::vector<u32> px = sharpen(s.px.data(), s.w, s.h, times);
            render_add_image(job.first, s.w * times, s.h * times, px.data());
        }
    }
} g_sharper;
u64 sharp_key(u64 key) { return key ^ 0x5aull << 56; }
void sharpen_flat(Frame& f, const std::vector<u8>& flat) {
    if (!g_sharp) return;
    for (auto& s : f.steps) {
        if (s.effect || !s.count || s.state.texturing != Texturing::Image || !flat[s.first / 3]) continue;
        const u64 key = sharp_key(s.state.texture);
        if (render_has_image(key)) { s.state.texture = key; continue; }
        const auto it = g_small.find(s.state.texture);
        if (it == g_small.end() || it->second.asked) continue;
        it->second.asked = true;
        Small copy = it->second;
        g_sharper.add(key, std::move(copy));
    }
}

u64 mix(u64 h, u64 v) { h ^= v; h *= 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }

u64 texture(u64 tex0) {
    if (!render_ready()) return 1;
    u32 block = bits(tex0, 0, 14), bw = bits(tex0, 14, 6), f = bits(tex0, 20, 6);
    u32 w = 1u << std::min(bits(tex0, 26, 4), 10u), h = 1u << std::min(bits(tex0, 30, 4), 10u);
    u32 csa = bits(tex0, 56, 4) * 16, colours = f == T8 || f == T8H ? 256 : f == T4 || f == T4HL || f == T4HH ? 16 : 0;
    u64 pal = 0;
    for (u32 i = 0; i < colours; i++) pal = mix(pal, g_clut[(csa + i) & 511]);
    const Layout& l = layout(f);
    u32 pages_x = (w + l.pw - 1) / l.pw, pages_y = (h + l.ph - 1) / l.ph, stride = std::max(1u, bw * 64 / l.pw), newest = 0;
    auto page = [&](u32 x, u32 y) { return (block / 32 + y * stride + x) % 512; };
    u32 extra = block % 32 ? 1 : 0;
    for (u32 y = 0; y < pages_y; y++) for (u32 x = 0; x < pages_x + extra; x++) newest = std::max(newest, g_page_version[page(x, y)]);
    std::pair<u64, u64> key{tex0 & 0x3ffffffffull, colours ? pal : R[0x3b]};
    Cached& c = g_cache[key];
    if (c.content && c.version == newest && render_has_image(c.content)) return c.content;
    // Something changed nearby. Compare the raw bytes first: usually it is the same picture again.
    Cursor at(f, block, bw);
    u32 bx = l.pw / (l.bits == 32 ? 8 : l.bits == 8 ? 8 : 4), by = l.ph / (l.bits == 32 ? 4 : l.bits == 8 ? 4 : 8);
    u64 raw = mix(mix((u64)w << 32 | h << 8 | f, bw), key.second); // not the address: textures move around
    for (u32 y = 0; y < h; y += by) for (u32 x = 0; x < w; x += bx) {
        u32 o = at(x, y) * l.bits / 8 % kMemory & ~255u;
        for (u32 i = 0; i < 256; i += 8) { u64 v; memcpy(&v, g_mem + o + i, 8); raw = mix(raw, v); }
    }
    static std::unordered_map<u64, u64> known;
    if (auto it = known.find(raw); it != known.end() && render_has_image(it->second)) { c = {it->second, newest}; return it->second; }
    std::vector<u32>& px = g_texels;
    px.resize(w * h);
    u64 hash = mix(w << 16 | h, f + 1);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
        u32 i = at(x, y), v = 0;
        switch (f) {
        case C32: memcpy(&v, g_mem + i * 4 % kMemory, 4); break;
        case C24: memcpy(&v, g_mem + i * 4 % kMemory, 4); v &= 0xffffff; v |= (bits(R[0x3b], 15, 1) && !v ? 0 : bits(R[0x3b], 0, 8)) << 24; break;
        case C16: case C16S: { u16 s; memcpy(&s, g_mem + i * 2 % kMemory, 2); v = expand16(s, R[0x3b]); break; }
        case T8: v = g_clut[(csa + g_mem[i % kMemory]) & 511]; break;
        case T8H: v = g_clut[(csa + g_mem[(i * 4 + 3) % kMemory]) & 511]; break;
        case T4: v = g_clut[(csa + (g_mem[i / 2 % kMemory] >> (i & 1) * 4 & 15)) & 511]; break;
        case T4HL: v = g_clut[(csa + (g_mem[(i * 4 + 3) % kMemory] & 15)) & 511]; break;
        case T4HH: v = g_clut[(csa + (g_mem[(i * 4 + 3) % kMemory] >> 4)) & 511]; break;
        default: note("texture format not supported: " + std::to_string(f)); return 0;
        }
        px[y * w + x] = v;
    }
    for (size_t i = 0; i + 1 < px.size(); i += 2) hash = mix(hash, (u64)px[i] << 32 | px[i + 1]);
    if (!render_has_image(hash)) {
        const u32 w0 = w, h0 = h;
        mods_texture(hash, w, h, px);
        render_add_image(hash, w, h, px.data());
        if (g_sharp && w == w0 && h == h0 && w <= 512 && h <= 512) {       // a mod's own size is its maker's choice
            if (g_small.size() > 3000) g_small.clear();
            g_small[hash] = {w, h, px};
        }
        if (hash == kLettering) make_lettering(w, h);
    }
    c = {hash, newest};
    if (known.size() > 20000) known.clear();
    known[raw] = hash;
    return hash;
}

// The lettering four times as large, with other buttons. The letters come out as the screen would enlarge them.
void make_lettering(u32 w, u32 h) {
    for (u32 set = 1; set < 4; set++) {
        Buttons& b = g_buttons[set];
        if (b.pictures.empty() || w != 256 || h != 256) { b.whole.clear(); continue; }     // a mod has its own size: left alone
        std::vector<u32> base = g_texels;
        for (auto& p : b.places) for (u32 y = p.y0; y < p.y1; y++) for (u32 x = p.x0; x < p.x1; x++) base[y * 256 + x] = 0;
        b.whole.resize(1024 * 1024);
        const bool plain = render_filter() == TextureFilter::Pixel;
        if (g_sharp && !plain) b.whole = sharpen(base.data(), 256, 256, 4);
        else
        for (u32 y = 0; y < 1024; y++) for (u32 x = 0; x < 1024; x++) {
            u32& out = b.whole[y * 1024 + x];
            if (plain) { out = base[y / 4 * 256 + x / 4]; continue; }
            const int fx = (int)x * 2 - 3, fy = (int)y * 2 - 3;                             // eighths of a small pixel
            const int x0 = fx >> 3, y0 = fy >> 3, kx = fx & 7, ky = fy & 7;
            const auto at = [&](int i, int j) { return base[(size_t)std::clamp(j, 0, 255) * 256 + (size_t)std::clamp(i, 0, 255)]; };
            const u32 p[4] = {at(x0, y0), at(x0 + 1, y0), at(x0, y0 + 1), at(x0 + 1, y0 + 1)};
            const int k[4] = {(8 - kx) * (8 - ky), kx * (8 - ky), (8 - kx) * ky, kx * ky};
            out = 0;
            for (int s = 0; s < 32; s += 8) { int v = 32; for (int i = 0; i < 4; i++) v += (int)(p[i] >> s & 255) * k[i]; out |= (u32)(v / 64) << s; }
        }
        for (auto& p : b.places) for (u32 y = p.y0 * 4; y < p.y1 * 4; y++) for (u32 x = p.x0 * 4; x < p.x1 * 4; x++) b.whole[y * 1024 + x] = b.pictures[y * 1024 + x];
    }
}
void change_buttons(Frame& f) {
    const u32 set = g_button_set;
    if (!set || g_buttons[set].whole.empty()) return;
    const u64 key = lettering_key(set);
    // The lettering has the same stick twice, and only its colour tells which one is meant. The first picture is the stick
    // that chooses in the menus; in cyan (as much green as blue, half as much red) it is the right one. The second, in grey, is always the left one: it drives the
    // small robot, or lies idle beside the right one, where it would only mislead. Our lettering has the left stick in
    // the first place and the right one in the second.
    const auto cell = [&](u32 i) {
        const Vertex* v = &f.vertices[i];
        const float x = (v[0].s / v[0].q + v[1].s / v[1].q + v[2].s / v[2].q) / 3 * 256, y = (v[0].t / v[0].q + v[1].t / v[1].q + v[2].t / v[2].q) / 3 * 256;
        return x > 38 && x < 72 && y > 2 && y < 34 ? v[2].color[0] * 3 < v[2].color[1] * 2 && v[2].color[1] * 10 > v[2].color[2] * 9 ? 3 : 1 : x > 187 && x < 221 && y > 37 && y < 69 ? 2 : 0;
    };
    const auto each = [&](auto use) { for (auto& s : f.steps) if (s.state.texturing == Texturing::Image && s.state.texture == kLettering) for (u32 i = s.first; i + 2 < s.first + s.count; i += 3) if (const int c = cell(i)) use(&f.vertices[i], c); };
    bool right = false;
    each([&](Vertex*, int c) { right |= c == 3; });
    each([&](Vertex* v, int c) {
        const float way = c == 3 ? 1.0f : c == 2 ? -1.0f : 0.0f;
        for (int k = 0; k < 3 && c != 1; k++) {
            v[k].s += way * 149 / 256 * v[k].q; v[k].t += way * 35 / 256 * v[k].q;
            v[k].color[0] = v[k].color[1] = v[k].color[2] = 128;
        }
        if (c == 2 && right) v[1] = v[2] = v[0];
    });
    for (auto& s : f.steps) if (s.state.texturing == Texturing::Image && s.state.texture == kLettering) {
        if (!render_has_image(key)) render_add_image(key, 1024, 1024, g_buttons[set].whole.data());
        s.state.texture = key;
    }
}

// --- drawing -----------------------------------------------------------------
DrawState g_state;
std::vector<Vertex> g_batch;
bool g_dirty = true, g_skip = false;
int g_effect = -1;                                         // whole-screen step that replaces the next drawing
u64 g_draw_calls, g_triangles;
std::atomic<u64> g_frames;
std::map<std::string, u64> g_skips;
struct Raw { float x, y, z; u8 color[4]; float s, t, q, u, v, fog; };
Raw g_queue[3];
u32 g_queued;
float g_s, g_t, g_q = 1, g_u, g_v, g_fog = 1;

// Attributes come from PRIM or, when the library asks for it, from a separate register.
u32 prim() { return (u32)(bits(R[0x1a], 0, 1) ? R[0] : (R[0] & 7) | (R[0x1b] & 0x7f8)); }
u32 context() { return prim() >> 9 & 1; }

u64 g_at_state[128];                                        // registers when the current state was built
FILE* g_trace;                                              // one frame's draw list, for debugging
u32 g_trace_index;
void trace() {
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    u32 c[4]{};
    if (getenv("PK_TRACE_ALL")) for (auto& v : g_batch) fprintf(g_trace, "      %.4f %.4f %.5f q %.5f m%u st %.6f %.6f\n", v.x, v.y, v.z, v.q, v.motion, v.s / v.q, v.t / v.q);
    for (auto& v : g_batch) {
        const float p[3] = {v.x, v.y, v.z};
        for (int i = 0; i < 3; i++) { lo[i] = std::min(lo[i], p[i]); hi[i] = std::max(hi[i], p[i]); }
        for (int i = 0; i < 4; i++) c[i] += v.color[i];
    }
    for (u32& x : c) x /= (u32)g_batch.size();
    const DrawState& s = g_state;
    fprintf(g_trace, "%4u target %x depth %x%s test %u mask %x blend %u,%u,%u fix %.2f pre %.2f/%d tex %u %llx %ux%u alpha %u>%.0f dest %u tris %zu x %.0f..%.0f y %.0f..%.0f z %.4f..%.4f colour %u,%u,%u,%u prim %llx test %llx alpha %llx tex0 %llx frame %llx clamp %llu%s\n",
            g_trace_index++, s.target, s.depth, s.depth_write ? "w" : "-", s.depth_test, s.write_mask, (u32)s.src, (u32)s.dst, (u32)s.op, s.constant_factor,
            s.premultiply, s.premultiply_alpha, (u32)s.texturing, (unsigned long long)s.texture, s.texture_width, s.texture_height, s.alpha_test, s.alpha_ref,
            s.dest_alpha_test, g_batch.size() / 3, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], c[0], c[1], c[2], c[3], (unsigned long long)g_at_state[127],
            (unsigned long long)g_at_state[0x47], (unsigned long long)g_at_state[0x42], (unsigned long long)g_at_state[6], (unsigned long long)g_at_state[0x4c], (unsigned long long)g_at_state[0x46], "");
}

void flush() {
    if (g_trace && !g_batch.empty()) trace();
    if (!g_batch.empty()) { record(g_state, g_batch.data(), (u32)g_batch.size()); g_draw_calls++; g_triangles += g_batch.size() / 3; }
    g_batch.clear();
}


void update_state() {
    g_dirty = false;
    DrawState s;
    u32 c = context();
    u64 frame = R[0x4c + c], zbuf = R[0x4e + c], test = R[0x47 + c], alpha = R[0x42 + c], sc = R[0x40 + c], tex0 = R[0x06 + c], clamp = R[0x08 + c], tex1 = R[0x14 + c];
    u32 prim = ::prim();
    s.target = bits(frame, 0, 9);
    s.target_width = std::max(1u, bits(frame, 16, 6)) * 64;
    u32 ff = bits(frame, 24, 6), mask = (u32)(frame >> 32);
    s.sixteen_bit = ff == C16 || ff == C16S;
    s.write_mask = 0;
    for (u32 i = 0; i < 4; i++) if ((mask >> i * 8 & 255) != 255) s.write_mask |= 1 << i;
    if (ff == C24) s.write_mask &= 7;
    s.depth = bits(zbuf, 0, 9);
    s.depth_write = !bits(zbuf, 32, 1);
    s.depth_test = bits(test, 16, 1) ? (u8)bits(test, 17, 2) : 1;
    g_skip = false;
    g_effect = -1;
    if (ff == C16) {        // the picture addressed as 16-bit pixels and shifted: copies red and green over blue and alpha
        g_skip = true;
        if (bits(tex0, 20, 6) == C16 && bits(tex0, 0, 14) == s.target * 32) g_effect = (int)Effect::GreenToAlpha;
        else note("16-bit drawing over a 32-bit picture skipped");
    } else if (mask == 0x80808080u) {
        g_skip = true;
        g_effect = (int)Effect::KeepTopBit;
    } else if (mask && mask != 0xff000000u && mask != 0x00ffffffu && mask != 0xffffffffu) {
        char t[60]; snprintf(t, sizeof t, "partial colour mask %08x approximated", mask); note(std::string(t));
    }
    if (bits(test, 0, 1)) {
        s.alpha_test = (u8)bits(test, 1, 3);
        s.alpha_ref = (float)bits(test, 4, 8);
        u32 fail = bits(test, 12, 2);
        if (s.alpha_test == 0) {    // "never" with a partial write is how the library turns writes off
            s.alpha_test = 1;
            if (fail == 0) g_skip = true;
            else if (fail == 1) s.depth_write = false;
            else if (fail == 2) s.write_mask = 0;
            else { s.write_mask &= 7; s.depth_write = false; }
        } else if (fail && s.alpha_test != 1) note("alpha test with partial write approximated");
    }
    if (bits(test, 14, 1)) s.dest_alpha_test = bits(test, 15, 1) ? 2 : 1;
    s.scissor[0] = (s32)bits(sc, 0, 11); s.scissor[2] = (s32)bits(sc, 16, 11) + 1;
    s.scissor[1] = (s32)bits(sc, 32, 11); s.scissor[3] = (s32)bits(sc, 48, 11) + 1;
    s.fog = prim >> 5 & 1;
    for (int i = 0; i < 3; i++) s.fog_color[i] = bits(R[0x3d], i * 8, 8) / 255.0f;
    if (prim >> 6 & 1) {
        u32 A = bits(alpha, 0, 2), B = bits(alpha, 2, 2), C = bits(alpha, 4, 2), D = bits(alpha, 6, 2);
        float fix = bits(alpha, 32, 8) / 128.0f;
        bool dest = C == 1;
        Factor full = dest ? Factor::Dest : Factor::Source, inv = dest ? Factor::InvDest : Factor::InvSource;
        if (C == 2) s.constant_factor = std::min(fix, 1.0f);
        // Without clamping the console wraps around, so adding a large value really subtracts.
        if (C == 2 && fix > 1 && !bits(R[0x46], 0, 1) && A == 0 && B == 2 && D == 1) { fix = 2 - fix; A = 2; B = 0; }
        auto scale = [&] { if (C == 0) s.premultiply_alpha = true; else if (C == 2) s.premultiply = fix; };
        if (A == 0 && B == 1 && D == 1) { s.src = full; s.dst = inv; }
        else if (A == 0 && B == 2 && D == 1) { scale(); s.src = dest ? Factor::Dest : Factor::One; s.dst = Factor::One; }
        else if (A == 2 && B == 0 && D == 1) { scale(); s.src = dest ? Factor::Dest : Factor::One; s.dst = Factor::One; s.op = BlendOp::SubtractFromDest; }
        else if (A == 0 && B == 2 && D == 2) { scale(); s.src = dest ? Factor::Dest : Factor::One; s.dst = Factor::Zero; }
        else if (A == 1 && B == 0 && D == 0) { s.src = inv; s.dst = full; }
        else if (A == 1 && B == 2 && D == 2) { s.src = Factor::Zero; s.dst = full; }
        else if (A == B && D == 1) { s.src = Factor::Zero; s.dst = Factor::One; }
        else if (!(A == B && D == 0)) { char t[60]; snprintf(t, sizeof t, "blend %02x not supported", bits(alpha, 0, 8)); note(std::string(t)); }
    }
    if (prim >> 4 & 1 && !g_skip) {
        u32 f = bits(tex0, 20, 6), block = bits(tex0, 0, 14);
        s.texture_width = 1u << bits(tex0, 26, 4); s.texture_height = 1u << bits(tex0, 30, 4);
        s.texture_alpha = bits(tex0, 34, 1);
        u32 tfx = bits(tex0, 35, 2);
        s.decal = tfx == 1;
        if (tfx > 1) note("highlight texture mode approximated");
        s.wrap_s = !(bits(clamp, 0, 2) & 1); s.wrap_t = !(bits(clamp, 2, 2) & 1);
        if (bits(clamp, 0, 2) > 1 || bits(clamp, 2, 2) > 1) note("texture region mode approximated");
        s.linear = bits(tex1, 5, 1);
        s.alpha0 = bits(R[0x3b], 0, 8) / 128.0f; s.alpha1 = bits(R[0x3b], 32, 8) / 128.0f;
        s.alpha_zero_if_black = bits(R[0x3b], 15, 1);
        bool direct = f == C32 || f == C24 || f == C16S || f == C16;
        if (direct && block % 32 == 0 && g_surfaces.count(block / 32)) {
            s.texture = block / 32;
            s.texturing = f == C32 ? Texturing::Target32 : f == C24 ? Texturing::Target24 : Texturing::Target16;
        } else {
            s.texture = texture(tex0);
            s.texturing = s.texture ? Texturing::Image : Texturing::None;
        }
    }
    if (g_trace) flush();
    if (!(s == g_state)) { flush(); g_state = s; }
    if (g_trace) { memcpy(g_at_state, R, sizeof R); g_at_state[127] = prim; }
}

Vertex finish(const Raw& r, const u8* colour) {
    Vertex v{r.x, r.y, r.z, {}, r.s, r.t, r.q, r.fog, g_place};
    memcpy(v.color, colour, 4);
    if (prim() >> 8 & 1) { v.s = r.u / g_state.texture_width; v.t = r.v / g_state.texture_height; v.q = 1; v.motion = 0; }
    else if (v.q == 0) { v.q = 1e-20f; v.motion = 0; }
    if (v.motion) {
        Placed& p = g_placed[g_place];
        if (!p.known) {
            const u64 off = R[0x18 + context()];
            const double ox = bits(off, 0, 16) / 16.0, oy = bits(off, 32, 16) / 16.0;
            for (int i = 0; i < 4; i++) {
                double w = p.raw[i * 4 + 3];
                p.m[i] = p.raw[i * 4] - ox * w; p.m[4 + i] = p.raw[i * 4 + 1] - oy * w;
                p.m[8 + i] = p.raw[i * 4 + 2] * g_z_unit / 65535.0; p.m[12 + i] = w;
            }
            p.cx = (g_state.scissor[0] + g_state.scissor[2]) / 2.0f; p.cy = (g_state.scissor[1] + g_state.scissor[3]) / 2.0f;
            p.known = true;
        }
        if (!(p.vertices & (p.vertices - 1))) p.sample[p.samples++ & 3] = (u32)(g_frame_now.vertices.size() + g_batch.size());
        p.vertices++;
    }
    return v;
}
void triangle(const Raw& a, const Raw& b, const Raw& c) {
    bool smooth = (prim() >> 3 & 1) || (prim() & 7) < 3;
    g_flat.resize((g_frame_now.vertices.size() + g_batch.size()) / 3, 1);
    g_flat.push_back(g_flat_now);
    g_batch.push_back(finish(a, smooth ? a.color : c.color));
    g_batch.push_back(finish(b, smooth ? b.color : c.color));
    g_batch.push_back(finish(c, c.color));
}
void vertex(u32 x, u32 y, u32 z, bool draw) {
    if (g_dirty) update_state();
    u64 off = R[0x18 + context()];
    Raw r{(float)(s32)(x - bits(off, 0, 16)) / 16.0f, (float)(s32)(y - bits(off, 32, 16)) / 16.0f, (float)std::min(z, 65535u) / 65535.0f, {}, g_s, g_t, g_q, g_u, g_v, g_fog};
    u32 rgba = (u32)R[1];
    memcpy(r.color, &rgba, 4);
    u32 type = (u32)R[0] & 7, need = type == 0 ? 1 : type < 3 ? 2 : type == 6 ? 2 : 3;
    g_queue[g_queued++] = r;
    if (g_queued < need) return;
    Raw* q = g_queue;
    if (draw && g_effect >= 0) {
        flush();
        Frame::Step e;
        e.effect = true; e.which = (Effect)g_effect; e.state.target = g_state.target;
        g_frame_now.steps.push_back(e);
        if (g_trace) fprintf(g_trace, "effect %d on %x\n", g_effect, g_state.target);
    }
    if (draw && !g_skip) switch (type) {
        case 3: case 4: case 5: triangle(q[0], q[1], q[2]); break;
        case 6: {
            Raw a = q[0], b = q[1], c = q[1], d = q[1];
            a.z = b.z; a.fog = b.fog;
            float qa = prim() >> 8 & 1 ? 1 : b.q;
            a.q = qa;
            memcpy(a.color, b.color, 4);
            c.x = a.x; c.s = a.s; c.u = a.u;                // bottom left
            d.y = a.y; d.t = a.t; d.v = a.v;                // top right
            triangle(a, d, c); triangle(d, b, c);
            // A piece of the picture copied onto itself: the next one starts from what this one leaves.
            if (g_state.texturing > Texturing::Image && g_state.texture == g_state.target) flush();
            break;
        }
        case 0: case 1: case 2: {                           // as wide as one pixel of the console
            Raw a = q[0], b = q[need - 1];
            const bool across = type && std::fabs(b.x - a.x) >= std::fabs(b.y - a.y);
            if (type && !(prim() >> 3 & 1)) memcpy(a.color, b.color, 4);
            if (!type) b.x += 1;                            // a point is a line one pixel long
            Raw a2 = a, b2 = b;
            if (across || !type) { a2.y += 1; b2.y += 1; } else { a2.x += 1; b2.x += 1; }
            triangle(a, b, a2); triangle(b, b2, a2);
            break;
        }
    }
    if (type == 4) { q[0] = q[1]; q[1] = q[2]; g_queued = 2; }
    else if (type == 5) { q[1] = q[2]; g_queued = 2; }
    else if (type == 2) { q[0] = q[1]; g_queued = 1; }
    else g_queued = 0;
    if (g_batch.size() > 30000) flush();
}

void write(u32 r, u64 v) {
    r &= 127;
    switch (r) {
    case 0x01: R[1] = v; { F32 f; f.u = (u32)(v >> 32); g_q = f.f; } return;
    case 0x02: { F32 a, b; a.u = (u32)v; b.u = (u32)(v >> 32); g_s = a.f; g_t = b.f; return; }
    case 0x03: g_u = bits(v, 0, 14) / 16.0f; g_v = bits(v, 16, 14) / 16.0f; return;
    case 0x04: case 0x0c: g_fog = bits(v, 56, 8) / 255.0f; vertex(bits(v, 0, 16), bits(v, 16, 16), bits(v, 32, 24), r == 4); return;
    case 0x05: case 0x0d: vertex(bits(v, 0, 16), bits(v, 16, 16), (u32)(v >> 32), r == 5); return;
    case 0x0a: g_fog = bits(v, 56, 8) / 255.0f; return;
    case 0x54: { u8 t[8]; memcpy(t, &v, 8); upload(t, 8); return; }
    case 0x53:
        flush();
        R[r] = v;
        g_version++;
        g_up = {};
        g_up.active = bits(v, 0, 2) == 0;
        if (bits(v, 0, 2) == 2) note("copy inside texture memory is not supported");
        g_dirty = true;
        return;
    case 0x3f: g_dirty = true; return;
    case 0x16: case 0x17: {                                 // changes format and palette only
        u64 keep = 0x3f00000ull | 0x1ffffffull << 37 | 0x7ull << 62;
        keep = 0x3full << 20 | ~0ull << 37;
        v = (R[r - 0x10] & ~keep) | (v & keep);
        r -= 0x10;
        [[fallthrough]];
    }
    case 0x06: case 0x07:
        if (bits(v, 61, 3)) { flush(); load_clut(v); g_dirty = true; }
        [[fallthrough]];
    default:
        if (r == 0) g_queued = 0;
        if (R[r] != v) { R[r] = v; g_dirty = true; }
    }
}

u32 consume(const u8* p, u32 n) {
    // The console keeps 16 bits of a position, so a point far beyond the right edge comes back in from the
    // left and drags a huge triangle across the picture. Vertex programs send the whole number: use it.
    auto place = [whole = g_whole_places](u64 v) { return whole ? (u32)v : (u32)v & 0xffff; };
    u32 used = 0;
    Path& t = g_path;
    while (used + 16 <= n) {
        const u8* q = p + used;
        if (t.loops && t.flg >= 2) {                        // picture data
            u32 k = std::min(t.loops, (n - used) / 16);
            upload(q, k * 16);
            t.loops -= k;
            used += k * 16;
            if (!t.loops) { if (!g_up.active) upload_done(); g_dirty = true; if (t.eop) return used; }
            continue;
        }
        u64 lo, hi; memcpy(&lo, q, 8); memcpy(&hi, q + 8, 8);
        used += 16;
        if (!t.loops) {
            t.loops = lo & 0x7fff; t.eop = lo >> 15 & 1; t.flg = lo >> 58 & 3; t.nreg = lo >> 60 ? (u32)(lo >> 60) : 16;
            t.regs = hi; t.reg = 0;
            if (t.loops && (lo >> 46 & 1) && t.flg == 0) write(0, lo >> 47 & 0x7ff);
            if (!t.loops && t.eop) return used;
            continue;
        }
        if (t.flg == 0) {
            u32 r = t.regs >> t.reg * 4 & 15;
            switch (r) {
            case 0: write(0, lo & 0x7ff); break;
            case 1: R[1] = (lo & 255) | (lo >> 32 & 255) << 8 | (hi & 255) << 16 | (hi >> 32 & 255) << 24; break;
            case 2: { F32 a, b, c; a.u = (u32)lo; b.u = (u32)(lo >> 32); c.u = (u32)hi; g_s = a.f; g_t = b.f; g_q = c.f; break; }
            case 3: g_u = (lo & 0x3fff) / 16.0f; g_v = (lo >> 32 & 0x3fff) / 16.0f; break;
            case 4: g_fog = (hi >> 36 & 255) / 255.0f; g_z_unit = 1; vertex(place(lo), place(lo >> 32), hi >> 4 & 0xffffff, !(hi >> 47 & 1)); break;
            case 5: g_z_unit = 16; vertex(place(lo), place(lo >> 32), (u32)hi, !(hi >> 47 & 1)); break;
            case 10: g_fog = (hi >> 36 & 255) / 255.0f; break;
            case 14: write(hi & 0x7f, lo); break;
            case 15: break;
            default: write(r, lo);
            }
            if (++t.reg == t.nreg) { t.reg = 0; t.loops--; }
        } else {
            for (u64 v : {lo, hi}) {
                if (!t.loops) break;
                u32 r = t.regs >> t.reg * 4 & 15;
                if (r < 14) write(r, v);
                if (++t.reg == t.nreg) { t.reg = 0; t.loops--; }
            }
        }
        if (!t.loops && t.eop) return used;
    }
    return used;
}
// --- finishing a picture ---------------------------------------------------------
Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix r{};
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) r[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
    return r;
}
bool invert(const Matrix& in, Matrix& out) {                // Gauss-Jordan with row choice
    double a[4][8];
    for (int i = 0; i < 4; i++) {
        double big = 0;
        for (int j = 0; j < 4; j++) big = std::max(big, std::fabs(in[i * 4 + j]));
        if (!(big > 0)) return false;
        for (int j = 0; j < 4; j++) { a[i][j] = in[i * 4 + j] / big; a[i][4 + j] = i == j ? 1 / big : 0; }
    }
    for (int c = 0; c < 4; c++) {
        int best = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(a[r][c]) > std::fabs(a[best][c])) best = r;
        if (std::fabs(a[best][c]) < 1e-12) return false;
        std::swap_ranges(a[c], a[c] + 8, a[best]);
        double d = 1 / a[c][c];
        for (double& x : a[c]) x *= d;
        for (int r = 0; r < 4; r++) if (r != c && a[r][c] != 0) { double f = a[r][c]; for (int j = 0; j < 8; j++) a[r][j] -= f * a[c][j]; }
    }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) out[i * 4 + j] = a[i][4 + j];
    return true;
}
bool moved(const Matrix& d, const Vertex& v, double& x, double& y) {
    const double w = 1.0 / v.q, in[4] = {v.x * w, v.y * w, v.z * w, w};
    double o[4]{};
    for (int i : {0, 1, 3}) for (int j = 0; j < 4; j++) o[i] += d[i * 4 + j] * in[j];
    if (!(o[3] > 0)) return false;
    x = o[0] / o[3]; y = o[1] / o[3];
    return true;
}
constexpr double kTooFar = 120;                             // pixels in one picture: not the same thing, or a cut
double distance(const Matrix& d, const Placed& p, const Matrix* other = nullptr) {
    double far = 0;
    for (u32 i = 0; i < std::min(p.samples, 4u); i++) {
        const Vertex& v = g_frame_now.vertices[p.sample[i]];
        double x, y, x2 = v.x, y2 = v.y;
        if (!moved(d, v, x, y) || (other && !moved(*other, v, x2, y2))) return 1e9;
        far = std::max({far, std::fabs(x - x2), std::fabs(y - y2)});
    }
    return far;
}
u64 g_pictures_moved, g_pictures_still, g_matched, g_unmatched, g_no_inverse, g_no_look, g_far;
// Sheets of fog hang right before the eye, and the game itself cuts them at the edge of its view, so there is
// nothing beyond that edge to move in. They keep their place in pictures in between; so soft a thing hides it.
void hold_sheets(Frame& f) {
    const u32 still = (u32)f.motions.size() - 1;
    for (auto& s : f.steps) {
        if (s.effect || s.state.depth_write || s.state.dst == Factor::Zero) continue;
        u32 edge = 0;
        for (u32 i = s.first; i < s.first + s.count; i++) {
            const Vertex& v = f.vertices[i];
            const auto on = [](float at, float end) { return std::fabs(at) < 0.13f || std::fabs(at - end) < 0.13f; };
            edge += v.motion && (on(v.x, 640) || on(v.y, 448));
        }
        if (edge * 2 > s.count) for (u32 i = s.first; i < s.first + s.count; i++) if (f.vertices[i].motion) f.vertices[i].motion = still;
    }
}
bool g_log_motions;
// A character is a body that bends, a mesh that has each new pose at once, and stiff pieces: head, hands, what they
// hold. If each piece travelled by itself between two poses, it would come loose from the body for a moment. So the
// pieces take the motion of their body. Which mesh bends, and which pieces belong to it, is learned by watching.
struct Habit { u16 bends = 0; bool soft = false; s8 belongs = 0; };
std::unordered_map<u64, Habit> g_habits;                    // by looks
u64 g_kept_together, g_apart_lost;
double g_apart_most;                                        // pixels a piece would have been away from its body
bool origin(const Placed& p, double (&o)[3]) {              // in the engine's units, seen from the eye
    const Matrix& m = p.m;
    const double w = m[15], s2 = m[12] * m[12] + m[13] * m[13] + m[14] * m[14];
    if (!(w > 0.01) || !(s2 > 1e-12)) return false;
    const double fx2 = (m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) / s2 - p.cx * p.cx, fy2 = (m[4] * m[4] + m[5] * m[5] + m[6] * m[6]) / s2 - p.cy * p.cy;
    if (!(fx2 > 1) || !(fy2 > 1)) return false;
    o[0] = (m[3] - p.cx * w) / std::sqrt(fx2); o[1] = (m[7] - p.cy * w) / std::sqrt(fy2); o[2] = w;
    return true;
}
void keep_together(std::vector<Matrix>& back, const std::vector<s32>& from, u32 camera, std::vector<u32>& found) {
    if (g_habits.size() > 50000) g_habits.clear();
    std::vector<u32> bodies;
    for (u32 i = 1; i < g_placed.size(); i++) {
        const Placed& p = g_placed[i];
        if (!p.vertices || p.flat) continue;
        Habit& h = g_habits[p.looks[0]];
        if (from[i] >= 0 && !h.soft && g_placed_before[(size_t)from[i]].vertices == p.vertices && p.vertices >= 24) {
            const Placed& b = g_placed_before[(size_t)from[i]];
            int off = 0;
            for (u32 k = 0; k < std::min(p.samples, 4u); k++) {
                double x, y;
                off += moved(back[i], g_frame_now.vertices[p.sample[k]], x, y) && (std::fabs(x - b.at[k][0]) > 1 || std::fabs(y - b.at[k][1]) > 1);
            }
            h.bends = (u16)(h.bends << 1 | (off >= 2));
            h.soft = std::popcount(h.bends) >= 8;
        }
        if (h.soft) bodies.push_back(i);
    }
    if (bodies.empty()) return;
    constexpr double kReach = 2.6;                          // a hand is nearer to its body; PK is about two units high
    constexpr u32 kApart = 12;                              // places in the order of drawing
    const auto is_found = [&](u32 i) { return from[i] >= 0; };
    std::sort(bodies.begin(), bodies.end(), [](u32 a, u32 b) { return g_placed[a].vertices > g_placed[b].vertices; });
    for (u32 i = 1; i < g_placed.size(); i++) {
        const Placed& p = g_placed[i];
        double o[3], best = kReach;
        if (!p.vertices || p.flat || !origin(p, o)) continue;
        Habit& h = g_habits[p.looks[0]];
        u32 body = 0;
        for (u32 b : bodies) {
            double q[3];
            if (b == i || (b > i ? b - i : i - b) > kApart || (h.soft && g_placed[b].vertices <= p.vertices) || !origin(g_placed[b], q)) continue;
            const double d = std::hypot(o[0] - q[0], o[1] - q[1], o[2] - q[2]);
            // a cape bends too: the largest of those at the same place is the body
            if (d < best - 0.3) { best = d; body = b; }
        }
        if (!body) continue;
        const bool goes = is_found(body) && distance(back[body], g_placed[body], &back[camera]) > 1.5;
        if (goes && is_found(i)) h.belongs = (s8)std::clamp(h.belongs + (distance(back[i], p, &back[camera]) > 0.7 ? 1 : -8), 0, 40);
        if (h.belongs < 8 || (h.soft && best > 0.3)) continue;  // another character close by goes its own way
        const Matrix with = is_found(body) ? back[body] : back[camera];
        if (distance(with, p) >= kTooFar) continue;
        static const bool loose = getenv("PK_LOOSE");       // for comparison: as it was
        const double apart = distance(is_found(i) ? back[i] : back[camera], p, &with);
        if (g_log_motions && apart > 25) printf("  apart %.0f, look %llx, picture %llu\n", apart, (unsigned long long)p.looks[0], (unsigned long long)g_frames.load());
        if (loose) continue;
        if (is_found(i)) g_apart_most = std::max(g_apart_most, apart);
        else g_apart_lost++;
        back[i] = with;
        g_kept_together++;
        if (std::find(found.begin(), found.end(), i) == found.end()) found.push_back(i);
    }
}
void find_motions() {
    Frame& f = g_frame_now;
    f.motions.assign(g_placed.size() + 1, Motion{});           // the last one stays still
    for (Motion& m : f.motions) { for (int i = 0; i < 4; i++) m.m[i * 5] = 1; m.cx = 320; m.cy = 224; }
    hold_sheets(f);
    std::vector<Matrix> back(g_placed.size());              // takes this picture's places back to the previous ones
    std::vector<u32> found, lost;
    std::vector<s32> from(g_placed.size(), -1);             // which of the things before it is
    u64 all = 0, ok = 0;
    for (u32 i = 1; i < g_placed.size(); i++) {
        Placed& p = g_placed[i];
        if (!p.vertices) continue;
        f.motions[i].cx = p.cx; f.motions[i].cy = p.cy;
        all += p.vertices;
        Matrix inverse;
        double best = kTooFar;
        const bool ready = invert(p.m, inverse);
        bool seen = false;
        if (ready) for (u64 look : p.looks) {
            auto it = g_look_before.find(look);
            if (it == g_look_before.end()) continue;
            seen = true;
            for (u32 j : it->second) {
                Matrix d = multiply(g_placed_before[j].m, inverse);
                double far = distance(d, p);
                if (far < best) { best = far; back[i] = d; from[i] = (s32)j; }
            }
            if (best < kTooFar) break;
        }
        if (best < kTooFar) { ok += p.vertices; found.push_back(i); g_matched++; }
        else { from[i] = -1; lost.push_back(i); g_unmatched++; (!ready ? g_no_inverse : !seen ? g_no_look : g_far)++; }
    }
    f.still = !all || ok * 5 < all * 2;
    (f.still ? g_pictures_still : g_pictures_moved)++;
    if (f.still) return;
    // Things that do not move by themselves all agree on one motion, that of the camera. New things take it.
    std::sort(found.begin(), found.end(), [](u32 a, u32 b) { return g_placed[a].vertices > g_placed[b].vertices; });
    u32 camera = found[0];
    u64 most = 0;
    for (u32 a = 0; a < std::min<size_t>(found.size(), 24); a++) {
        u64 votes = 0;
        for (u32 b = 0; b < std::min<size_t>(found.size(), 96); b++) if (distance(back[found[b]], g_placed[found[b]], &back[found[a]]) < 1) votes += g_placed[found[b]].vertices;
        if (votes > most) { most = votes; camera = found[a]; }
    }
    if (g_log_motions && getenv("PK_PARTS")) for (u32 i = 1; i < g_placed.size(); i++) {
        const Placed& p = g_placed[i];
        if (!p.vertices || p.flat) continue;
        const double dc = std::find(found.begin(), found.end(), i) == found.end() ? -1 : distance(back[i], p, &back[camera]);
        if (dc >= 0 && dc < 0.7) continue;
        printf("  part %u v %u look %llx origin %.0f %.0f depth %.2f, against the camera %.1f, %s, belongs %d\n", i, p.vertices, (unsigned long long)p.looks[0], p.m[3] / p.m[15], p.m[7] / p.m[15], p.m[15], dc, g_habits[p.looks[0]].soft ? "bends" : "stiff", g_habits[p.looks[0]].belongs);
    }
    if (g_log_motions) {
        const auto place = [&](u32 i) { const Vertex& v = g_frame_now.vertices[g_placed[i].sample[0]]; return std::pair((int)v.x, (int)v.y); };
        for (u32 i : lost) { const auto [x, y] = place(i); printf("  lost %u at %d %d, %u vertices, look %llx, %s\n", i, x, y, g_placed[i].vertices, (unsigned long long)g_placed[i].looks[0], g_look_before.count(g_placed[i].looks[0]) ? "too far" : "never seen"); }
    }
    for (u32 i : lost) if (distance(back[camera], g_placed[i]) < kTooFar) { back[i] = back[camera]; found.push_back(i); }
    keep_together(back, from, camera, found);
    for (u32 i : found) for (int j = 0; j < 16; j++) f.motions[i].m[j] = (float)back[i][j];
}
// Where a point of a 4:3 view is found in the wider one. The game works out for 4:3 where to put what it marks in
// the world; seen from the middle of the picture, the wider view shows that place at the same distance.
float widened(float x, float wide) { return 320 + (x - 320) / wide; }
// Something the game marks (R2, or the first enemies) is tinted and outlined by copying a piece of the picture on
// itself several times. Where it ends at the edge of 4:3, the thing may go on beyond.
void arrange_copies(float wide) {
    Frame& f = g_frame_now;
    for (auto& s : f.steps) {
        if (s.effect || s.state.texturing <= Texturing::Image || s.state.target_width < 640 || s.state.texture_width != 1024) continue;
        for (u32 i = s.first; i + 5 < s.first + s.count; i += 6) {
            Vertex* v = &f.vertices[i];
            float x0 = 1e9f, x1 = -1e9f;
            for (int k = 0; k < 6; k++) { x0 = std::min(x0, v[k].x); x1 = std::max(x1, v[k].x); }
            if (x1 - x0 > 600 || v[0].motion) continue;     // the whole picture
            for (int k = 0; k < 6; k++) {
                if (v[k].x < 1 || v[k].x > 638) continue;
                const float from = v[k].s / v[k].q * 1024 - v[k].x;
                v[k].x = widened(v[k].x, wide);
                v[k].s = (v[k].x + from) / 1024 * v[k].q;
            }
        }
    }
}
// Where the hero's helper tells what an enemy is, a green sheet covers the right half of the picture, and in it are the
// enemy's figure, turning on itself, and its number. The figure stands in the world, before anything else in the list:
// a wider view brings it nearer to the middle, and it goes back to its place in the sheet.
bool arrange_figure(float wide) {
    Frame& f = g_frame_now;
    bool sheet = false;
    for (auto& s : f.steps) if (!s.effect && s.count == 6 && s.state.texturing == Texturing::Image && s.state.texture == 0xab912327ef5064d9) {
        const Vertex* v = &f.vertices[s.first];
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (int k = 0; k < 6; k++) { x0 = std::min(x0, v[k].x); x1 = std::max(x1, v[k].x); y0 = std::min(y0, v[k].y); y1 = std::max(y1, v[k].y); }
        sheet |= std::fabs(x0 - 320) < 2 && x1 > 638 && y0 < 2 && y1 > 280 && y1 < 340;
    }
    if (!sheet) return false;
    for (auto& s : f.steps) {
        if (s.effect || s.state.texturing == Texturing::None || !s.count || !f.vertices[s.first].motion) continue;
        const u32 m = f.vertices[s.first].motion;
        const Placed& p = g_placed[m];
        const double x = p.m[3] / p.m[15], as_was = 320 + (x - 320) * wide;
        if (as_was > 380 && as_was < 580 && s.count > 300) {
            const float by = (float)(as_was - x);
            for (Vertex& v : f.vertices) if (v.motion == m) v.x += by;
            if (m < f.motions.size()) {                      // the same movement, seen from there
                auto& d = f.motions[m].m;
                for (int i = 0; i < 4; i++) d[i * 4 + 3] -= by * d[i * 4];
                for (int j = 0; j < 4; j++) d[j] += by * d[12 + j];
            }
        }
        break;
    }
    return true;
}
// In a wider view, things drawn on the screen keep their shape: the panels in the corners stay there, marks stay
// on what they mark. Only what covers the whole width (fades, bars, backgrounds) is stretched.
void arrange_flat(float wide) {
    Frame& f = g_frame_now;
    arrange_copies(wide);
    const bool identified = arrange_figure(wide);
    // The four corners of the frame round an enemy: they may come close to the panels.
    static const std::set<u64> marks = {0x1fb5ad96d606abfb, 0xb52c8291c2cf2ac4, 0xe1f6ace7002a8438, 0x3da70f31b90e0e14};
    struct Group { float x0, y0, x1, y1; };
    std::vector<Group> groups;
    std::vector<s32> of(f.vertices.size() / 3, -1);
    auto movable = [&](const DrawState& s) { return s.target_width >= 640 && s.texturing <= Texturing::Image && s.depth != ~0u; };
    constexpr float gap = 14;
    std::vector<u32> number;                                // of the enemy, in the green sheet
    bool talking = false;                                   // the bar for texts is there: no panels, all in the middle
    for (auto& s : f.steps) {
        if (s.effect || !movable(s.state)) continue;
        if (s.state.texturing == Texturing::Image && marks.count(s.state.texture)) {
            for (u32 i = s.first; i < s.first + s.count; i++) if (g_flat[i / 3]) f.vertices[i].x = widened(f.vertices[i].x, wide);
            continue;
        }
        // Pieces cut from one large shape: what shares an edge with a full-width piece is full width too.
        const u32 from = s.first / 3, to = (s.first + s.count) / 3;
        std::vector<u8> broad(to - from);
        for (u32 t = from; t < to; t++) {
            const Vertex* v = &f.vertices[t * 3];
            broad[t - from] = std::max({v[0].x, v[1].x, v[2].x}) - std::min({v[0].x, v[1].x, v[2].x}) > 560;
        }
        auto touch = [&](u32 a, u32 b) {
            u32 same = 0;
            for (u32 i = 0; i < 3; i++) for (u32 j = 0; j < 3; j++) same += f.vertices[a * 3 + i].x == f.vertices[b * 3 + j].x && f.vertices[a * 3 + i].y == f.vertices[b * 3 + j].y;
            return same >= 2;
        };
        for (u32 a = from; a < to; a++) if (broad[a - from]) for (u32 b = a > from + 8 ? a - 8 : from; b < std::min(a + 9, to); b++)
            if (!broad[b - from] && touch(a, b)) broad[b - from] = 1;
        for (u32 t = s.first / 3; t < (s.first + s.count) / 3; t++) {
            if (!g_flat[t]) continue;
            const Vertex* v = &f.vertices[t * 3];
            Group g{std::min({v[0].x, v[1].x, v[2].x}), std::min({v[0].y, v[1].y, v[2].y}), std::max({v[0].x, v[1].x, v[2].x}), std::max({v[0].y, v[1].y, v[2].y})};
            if (broad[t - from]) { talking |= g.y0 > 200 && g.y1 > 440 && s.state.texturing == Texturing::None; continue; }
            if (identified && g.x0 > 318 && g.y1 < 318) {   // the sheet itself stays; what is written in it goes to its middle
                if (s.state.texture == 0x9a6087e3238549d2) number.push_back(t);
                if (s.state.texture == 0x9a6087e3238549d2 || g.x1 - g.x0 > 300) continue;
            }
            s32 home = -1;
            for (s32 i = 0; i < (s32)groups.size(); i++) {
                Group& o = groups[i];
                if (o.x0 > o.x1 || g.x0 > o.x1 + gap || g.x1 < o.x0 - gap || g.y0 > o.y1 + gap || g.y1 < o.y0 - gap) continue;
                if (home < 0) { home = i; o = {std::min(o.x0, g.x0), std::min(o.y0, g.y0), std::max(o.x1, g.x1), std::max(o.y1, g.y1)}; }
                else {                                      // this one joins two groups
                    Group& h = groups[home];
                    h = {std::min(o.x0, h.x0), std::min(o.y0, h.y0), std::max(o.x1, h.x1), std::max(o.y1, h.y1)};
                    for (s32& x : of) if (x == i) x = home;
                    o = {1, 1, 0, 0};
                }
            }
            if (home < 0) { home = (s32)groups.size(); groups.push_back(g); }
            of[t] = home;
        }
    }
    float left = 1e9f, right = -1e9f;
    for (u32 t : number) for (int i = 0; i < 3; i++) { left = std::min(left, f.vertices[t * 3 + i].x); right = std::max(right, f.vertices[t * 3 + i].x); }
    for (u32 t : number) for (int i = 0; i < 3; i++) { float& x = f.vertices[t * 3 + i].x; x = 480 + (x - (left + right) / 2) / wide; }
    for (u32 t = 0; t < of.size(); t++) {
        if (of[t] < 0) continue;
        const Group& g = groups[of[t]];
        if (g.x0 < 8 && g.x1 > 632) continue;               // tiles of a full-width picture
        // 0 keeps the distance from the left edge, 1 from the right; gradual, for panels that slide in.
        const bool panel = !talking && (g.y0 > 270 || (g.y1 < 130 && (g.x1 < 200 || g.x0 > 440)));
        const float side = panel ? std::clamp(((g.x0 + g.x1) / 2 - 200) / 240, 0.0f, 1.0f) : 0.5f, shift = (640 - 640 / wide) * side;
        Vertex* v = &f.vertices[t * 3];
        const bool tall = std::max({v[0].y, v[1].y, v[2].y}) - std::min({v[0].y, v[1].y, v[2].y}) > 200;   // backgrounds reach the edge
        for (int i = 0; i < 3; i++) v[i].x = tall && v[i].x > 636 ? 640 : tall && v[i].x < 4 ? 0 : v[i].x / wide + shift;
    }
}
u32 g_saved;                                                // the surface of the picture given last
std::atomic<float> g_view_wide{1}, g_view_margin{0};
std::atomic<bool> g_playing{false}, g_asks{false};
bool only_mentioned(float x0, float x1, float y) { return (x1 - x0 < 14.5f && x0 > 110 && y > 310) || x1 - x0 > 22; }
void finish_picture(u32 shown, float wide, float margin, double time) {
    flush();
    static float wide_before = 1, margin_before = 0;
    Frame& f = g_frame_now;
    bool world = false;
    for (auto& p : g_placed) world |= !p.flat && p.vertices;
    // When the console puts one surface on screen the game has already drawn the next picture on the other.
    // It is complete, so it can be shown now, one picture earlier than on the console.
    static std::set<u32> screens;
    static const bool as_console = getenv("PK_LATE");
    screens.insert(shown);
    if (!as_console) for (auto& step : f.steps) if (screens.count(step.state.target)) shown = step.state.target;
    g_saved = shown;
    f.shown = shown; f.time = time; f.margin = margin;
    f.wide = world ? wide : 1;
    bool panel = false;                                     // the base of the hero's panel, of the last level's too
    for (auto& step : f.steps) panel |= step.state.texture == 0xb2cef96d70e83021;
    g_playing = panel;
    // One of the four round buttons on the screen: the game waits for the player. In the helper's texts, which are at the
    // bottom, right of the helper, and smaller, a button is only mentioned; and so it is in his lessons, where it is large.
    bool asks = false;
    for (auto& step : f.steps) if (step.state.texturing == Texturing::Image && step.state.texture == kLettering) for (u32 i = step.first; i + 5 < step.first + step.count; i += 6) {
        float s = 0, t = 0, x0 = 1e9f, x1 = -1e9f, y = 0;
        for (u32 k = i; k < i + 6; k++) { const Vertex& v = f.vertices[k]; s += v.s / v.q * 256 / 6; t += v.t / v.q * 256 / 6; y += v.y / 6; x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); }
        asks |= s < 88 && t > 42 && t < 62 && !only_mentioned(x0, x1, y);
        static const bool tell_sizes = getenv("PK_MARKS");
        static std::set<std::pair<int, int>> told;
        if (tell_sizes && s < 88 && t > 42 && t < 62 && told.insert({(int)(x1 - x0), (int)y / 8}).second) printf("round button %.1f wide at %.0f %.0f, picture %llu\n", x1 - x0, x0, y, (unsigned long long)g_frames.load());
    }
    g_asks = asks;
    static const bool tell_marks = getenv("PK_MARKS");      // tests: where the frame round a target is
    if (tell_marks) for (auto& step : f.steps) if (step.state.texture == 0x1fb5ad96d606abfb && step.count) { printf("target marked at %.0f %.0f, picture %llu\n", f.vertices[step.first].x, f.vertices[step.first].y, (unsigned long long)g_frames.load()); break; }
    if (tell_marks) for (auto& step : f.steps) if (step.state.texture == kLettering) for (u32 i = step.first; i + 2 < step.first + step.count; i += 3) {
        const Vertex* v = &f.vertices[i];
        const float s = (v[0].s / v[0].q + v[1].s / v[1].q + v[2].s / v[2].q) / 3 * 256, t = (v[0].t / v[0].q + v[1].t / v[1].q + v[2].t / v[2].q) / 3 * 256;
        const int cell = s > 38 && s < 72 && t > 2 && t < 34 ? 1 : s > 187 && s < 221 && t > 37 && t < 69 ? 2 : s > 189 && s < 219 && t > 3 && t < 33 ? 3 : 0;
        static u64 last[4];
        if (cell && g_frames > last[cell] + 40) printf("lettering cell %d at %.0f %.0f, picture %llu\n", cell, v[0].x, v[0].y, (unsigned long long)g_frames.load());
        if (cell) last[cell] = g_frames;
    }
    if (margin > 0) find_motions();
    else f.motions.assign(1, Motion{});
    if (f.wide != wide_before || margin != margin_before) f.still = true;
    if (f.wide > 1.001f) arrange_flat(f.wide);
    wide_before = f.wide; margin_before = margin;
    if (g_trace) fprintf(g_trace, "---- picture %llu ends, shown %x, %zu steps, wide %.2f%s\n", (unsigned long long)g_frames.load(), shown, f.steps.size(), f.wide, f.still ? ", still" : "");
    for (Placed& p : g_placed) for (u32 k = 0; k < std::min(p.samples, 4u); k++) { p.at[k][0] = f.vertices[p.sample[k]].x; p.at[k][1] = f.vertices[p.sample[k]].y; }
    g_look_before.clear();
    for (u32 i = 1; i < g_placed.size(); i++) if (g_placed[i].vertices) for (u64 look : g_placed[i].looks) g_look_before[look].push_back(i);
    g_placed_before = std::move(g_placed);
    g_placed = {};
    g_placed.resize(1);
    g_place = 0;
    change_buttons(f);
    sharpen_flat(f, g_flat);
    const size_t room = f.vertices.size();
    render_submit(std::move(f));
    f = {};
    f.vertices.reserve(room + room / 4);
    g_flat.clear();
}

u64 g_display[16];
bool g_flip;
u32 shown() { u64 fb = g_display[0] & 2 ? g_display[9] : g_display[7]; return bits(fb, 0, 9); }
} // namespace

void scene_packet(const u8* p, u32 n) { for (u32 at = 0; at + 16 <= n;) at += consume(p + at, n - at); }
void scene_packet_alone(const u8* p, u32 n, const Placement& at) {
    const Placed& last = g_placed.back();
    const bool flat = at.m[3] == 0 && at.m[7] == 0 && at.m[11] == 0;
    if (g_placed.size() == 1 || memcmp(last.raw, at.m, sizeof at.m)) {
        g_placed.emplace_back();
        memcpy(g_placed.back().raw, at.m, sizeof at.m);
        g_placed.back().flat = flat;
    }
    if (g_placed.back().looks.size() < 4) g_placed.back().looks.push_back(at.look);
    g_place = flat ? 0 : (u32)g_placed.size() - 1;
    g_flat_now = flat;
    g_whole_places = true;
    Path keep = g_path;                                     // vertex programs have their own packet stream
    g_path = {};
    consume(p, n);
    g_path = keep;
    g_whole_places = false;
    g_place = 0;
    g_flat_now = true;
}
void scene_display_write(u32 a, u64 v) {
    u32 i = (a & 0xff) >> 4;
    if ((i == 7 || i == 9) && g_display[i] != v) g_flip = true;
    g_display[i] = v;
}
void scene_view(float wide, float margin) { g_view_wide = wide; g_view_margin = margin; }
static bool g_hold;
void scene_hold(bool on) { g_hold = on; }
void scene_vblank() {
    if (!g_flip || g_hold) return;
    g_flip = false;
    // The console's pictures are evenly spaced; the moments they arrive here are not quite.
    static double steady = 0;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(), step = 1 / 59.94;
    steady += step * std::max(1.0, std::round((now - steady) / step));
    steady += (now - steady) * (std::fabs(now - steady) > step ? 1 : 0.05);
    gfx_submit([picture = shown(), wide = g_view_wide.load(), margin = g_view_margin.load(), time = steady] {
        finish_picture(picture, wide, margin, time);
        g_frames++;
    });
}
void scene_trace(const char* path) {
    gfx_finish();
    flush();
    if (g_trace) fclose(g_trace);
    g_trace = path ? fopen(path, "w") : nullptr;
    g_trace_index = 0;
}
bool scene_pixels(u32& w, u32& h, std::vector<u32>& rgba) { gfx_finish(); flush(); return render_pixels(g_saved, 448, w, h, rgba); }
void scene_log_motions(bool on) { g_log_motions = on; }
bool scene_save(const char* png) { gfx_finish(); flush(); return render_save(g_saved, 448, png); }
u64 scene_shown() { return g_frames; }
bool scene_playing() { return g_playing; }
bool scene_asks() { return g_asks; }
void scene_report() {
    if (g_pictures_moved + g_pictures_still) printf("  in between: %llu pictures, %llu without; objects recognised %llu, not %llu (no inverse %llu, never seen %llu, too far %llu)\n", (unsigned long long)g_pictures_moved,
        (unsigned long long)g_pictures_still, (unsigned long long)g_matched, (unsigned long long)g_unmatched, (unsigned long long)g_no_inverse, (unsigned long long)g_no_look, (unsigned long long)g_far);
    if (g_kept_together) printf("  in between: %llu pieces kept with their body, up to %.0f pixels away otherwise, %llu not found by themselves\n", (unsigned long long)g_kept_together, g_apart_most, (unsigned long long)g_apart_lost);
    printf("  shown frames %llu, draw calls %llu, triangles %llu\n", (unsigned long long)g_frames.load(), (unsigned long long)g_draw_calls, (unsigned long long)g_triangles);
    printf("  display: mode %llx, sources %llx %llx, areas %llx %llx\n", (unsigned long long)g_display[0], (unsigned long long)g_display[7],
           (unsigned long long)g_display[9], (unsigned long long)g_display[8], (unsigned long long)g_display[10]);
    for (auto& [k, n] : g_fixed_notes) g_notes[k] += n;
    g_fixed_notes.clear();
    for (auto& [k, n] : g_notes) printf("  note: %s x%llu\n", k.c_str(), (unsigned long long)n);
}
void scene_prompts(u32 set, const std::vector<PromptPlace>& places, std::vector<u32>&& pictures) { g_buttons[set & 3].places = places; g_buttons[set & 3].pictures = std::move(pictures); }
void scene_sharp_signs(bool on) { g_sharp = on && render_filter() != TextureFilter::Pixel; }
void scene_prompt_set(u32 set) { g_button_set = set & 3; }
