#include "scene.h"

#include "frontend.h"
#include "render.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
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
    if ((f != C32 && f != C24) || block % 32 || !render_has_target(block / 32) || !w || !h) return;
    u32 dx = bits(pos, 32, 11), dy = bits(pos, 48, 11);
    std::vector<u32> t(w * h);
    Cursor c(f, block, bw);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
        memcpy(&t[y * w + x], g_mem + c(dx + x, dy + y) * 4 % kMemory, 4);
        if (f == C24) t[y * w + x] |= 0x80000000u;
    }
    render_load_target(block / 32, bw * 64, w, h, t.data(), dx, dy);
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
struct Cached { u64 content = 0; u32 version = 0; };
std::map<std::pair<u64, u64>, Cached> g_cache;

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
    static std::vector<u32> px;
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
    if (!render_has_image(hash)) render_add_image(hash, w, h, px.data());
    c = {hash, newest};
    if (known.size() > 20000) known.clear();
    known[raw] = hash;
    return hash;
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
    if (!g_batch.empty()) { render_draw(g_state, g_batch.data(), (u32)g_batch.size()); g_draw_calls++; g_triangles += g_batch.size() / 3; }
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
        if (direct && block % 32 == 0 && render_has_target(block / 32)) {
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
    Vertex v{r.x, r.y, r.z, {}, r.s, r.t, r.q, r.fog};
    memcpy(v.color, colour, 4);
    if (prim() >> 8 & 1) { v.s = r.u / g_state.texture_width; v.t = r.v / g_state.texture_height; v.q = 1; }
    else if (v.q == 0) v.q = 1e-20f;
    return v;
}
void triangle(const Raw& a, const Raw& b, const Raw& c) {
    bool smooth = prim() >> 3 & 1;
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
        if (g_trace) render_save(g_state.target, 448, ("temp/shots/fx" + std::to_string(g_trace_index) + "_before.png").c_str());
        render_effect(g_state.target, (Effect)g_effect);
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
            break;
        }
        case 0: case 1: case 2: note("points and lines are not drawn"); break;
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
            case 4: g_fog = (hi >> 36 & 255) / 255.0f; vertex(lo & 0xffff, lo >> 32 & 0xffff, hi >> 4 & 0xffffff, !(hi >> 47 & 1)); break;
            case 5: vertex(lo & 0xffff, lo >> 32 & 0xffff, (u32)hi, !(hi >> 47 & 1)); break;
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
u64 g_display[16];
bool g_flip;
u32 shown() { u64 fb = g_display[0] & 2 ? g_display[9] : g_display[7]; return bits(fb, 0, 9); }
} // namespace

void scene_packet(const u8* p, u32 n) { for (u32 at = 0; at + 16 <= n;) at += consume(p + at, n - at); }
void scene_packet_alone(const u8* p, u32 n) {
    Path keep = g_path;                                     // vertex programs have their own packet stream
    g_path = {};
    consume(p, n);
    g_path = keep;
}
void scene_display_write(u32 a, u64 v) {
    u32 i = (a & 0xff) >> 4;
    if ((i == 7 || i == 9) && g_display[i] != v) g_flip = true;
    g_display[i] = v;
}
static bool g_hold;
void scene_hold(bool on) { g_hold = on; }
void scene_vblank() {
    if (!g_flip || g_hold) return;
    g_flip = false;
    gfx_submit([picture = shown()] { flush(); render_present(picture, 448); g_frames++; });
}
void scene_trace(const char* path) {
    gfx_finish();
    flush();
    if (g_trace) fclose(g_trace);
    g_trace = path ? fopen(path, "w") : nullptr;
    g_trace_index = 0;
}
bool scene_save(const char* png) { gfx_finish(); flush(); return render_save(shown(), 448, png); }
u64 scene_shown() { return g_frames; }
void scene_report() {
    printf("  shown frames %llu, draw calls %llu, triangles %llu\n", (unsigned long long)g_frames.load(), (unsigned long long)g_draw_calls, (unsigned long long)g_triangles);
    printf("  display: mode %llx, sources %llx %llx, areas %llx %llx\n", (unsigned long long)g_display[0], (unsigned long long)g_display[7],
           (unsigned long long)g_display[9], (unsigned long long)g_display[8], (unsigned long long)g_display[10]);
    for (auto& [k, n] : g_fixed_notes) g_notes[k] += n;
    g_fixed_notes.clear();
    for (auto& [k, n] : g_notes) printf("  note: %s x%llu\n", k.c_str(), (unsigned long long)n);
}
