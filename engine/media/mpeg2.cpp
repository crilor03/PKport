#include "mpeg2.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

struct Mpeg2::Bits {
    const u8* p;
    size_t size, at = 0;                // position in bits
    u32 peek(u32 n) const {
        u64 v = 0;
        size_t byte = at >> 3;
        for (u32 i = 0; i < 6; i++) v = v << 8 | (byte + i < size ? p[byte + i] : 0);
        return n ? (u32)(v << (16 + (at & 7)) >> (64 - n)) : 0;
    }
    u32 get(u32 n) { u32 v = peek(n); at += n; return v; }
    void skip(u32 n) { at += n; }
    bool over() const { return at > size * 8; }
};

namespace {
struct Code { s16 value; u8 length; };
struct Table {                          // direct lookup on the next 16 bits
    std::vector<Code> t = std::vector<Code>(65536, Code{0, 0});
    void add(const char* bits, int value) {
        u32 v = 0, n = 0;
        for (; *bits; bits++) if (*bits != ' ') { v = v << 1 | (u32)(*bits - '0'); n++; }
        for (u32 i = 0; i < 1u << (16 - n); i++) t[v << (16 - n) | i] = {(s16)value, (u8)n};
    }
};
struct Entry { const char* bits; int value; };
template <size_t N> Table make(const Entry (&e)[N]) { Table t; for (auto& x : e) t.add(x.bits, x.value); return t; }

const Entry kIncrement[] = {{"1", 1}, {"011", 2}, {"010", 3}, {"0011", 4}, {"0010", 5}, {"00011", 6}, {"00010", 7}, {"0000111", 8}, {"0000110", 9},
    {"00001011", 10}, {"00001010", 11}, {"00001001", 12}, {"00001000", 13}, {"00000111", 14}, {"00000110", 15}, {"0000010111", 16}, {"0000010110", 17},
    {"0000010101", 18}, {"0000010100", 19}, {"0000010011", 20}, {"0000010010", 21}, {"00000100011", 22}, {"00000100010", 23}, {"00000100001", 24},
    {"00000100000", 25}, {"00000011111", 26}, {"00000011110", 27}, {"00000011101", 28}, {"00000011100", 29}, {"00000011011", 30}, {"00000011010", 31},
    {"00000011001", 32}, {"00000011000", 33}, {"00000001000", 100}};
enum { Quant = 1, Forward = 2, Backward = 4, Pattern = 8, Intra = 16 };
const Entry kTypeI[] = {{"1", Intra}, {"01", Intra | Quant}};
const Entry kTypeP[] = {{"1", Forward | Pattern}, {"01", Pattern}, {"001", Forward}, {"00011", Intra}, {"00010", Forward | Pattern | Quant},
    {"00001", Pattern | Quant}, {"000001", Intra | Quant}};
const Entry kTypeB[] = {{"10", Forward | Backward}, {"11", Forward | Backward | Pattern}, {"010", Backward}, {"011", Backward | Pattern}, {"0010", Forward},
    {"0011", Forward | Pattern}, {"00011", Intra}, {"00010", Forward | Backward | Pattern | Quant}, {"000011", Forward | Pattern | Quant},
    {"000010", Backward | Pattern | Quant}, {"000001", Intra | Quant}};
const Entry kPattern[] = {{"111", 60}, {"1101", 4}, {"1100", 8}, {"1011", 16}, {"1010", 32}, {"10011", 12}, {"10010", 48}, {"10001", 20}, {"10000", 40},
    {"01111", 28}, {"01110", 44}, {"01101", 52}, {"01100", 56}, {"01011", 1}, {"01010", 61}, {"01001", 2}, {"01000", 62}, {"001111", 24}, {"001110", 36},
    {"001101", 3}, {"001100", 63}, {"0010111", 5}, {"0010110", 9}, {"0010101", 17}, {"0010100", 33}, {"0010011", 6}, {"0010010", 10}, {"0010001", 18},
    {"0010000", 34}, {"00011111", 7}, {"00011110", 11}, {"00011101", 19}, {"00011100", 35}, {"00011011", 13}, {"00011010", 49}, {"00011001", 21},
    {"00011000", 41}, {"00010111", 14}, {"00010110", 50}, {"00010101", 22}, {"00010100", 42}, {"00010011", 15}, {"00010010", 51}, {"00010001", 23},
    {"00010000", 43}, {"00001111", 25}, {"00001110", 37}, {"00001101", 26}, {"00001100", 38}, {"00001011", 29}, {"00001010", 45}, {"00001001", 53},
    {"00001000", 57}, {"00000111", 30}, {"00000110", 46}, {"00000101", 54}, {"00000100", 58}, {"000000111", 31}, {"000000110", 47}, {"000000101", 55},
    {"000000100", 59}, {"000000011", 27}, {"000000010", 39}, {"000000001", 0}};
const Entry kMotion[] = {{"1", 0}, {"01", 1}, {"001", 2}, {"0001", 3}, {"000011", 4}, {"0000101", 5}, {"0000100", 6}, {"0000011", 7}, {"000001011", 8},
    {"000001010", 9}, {"000001001", 10}, {"0000010001", 11}, {"0000010000", 12}, {"0000001111", 13}, {"0000001110", 14}, {"0000001101", 15}, {"0000001100", 16}};
const Entry kDcLuma[] = {{"100", 0}, {"00", 1}, {"01", 2}, {"101", 3}, {"110", 4}, {"1110", 5}, {"11110", 6}, {"111110", 7}, {"1111110", 8}, {"11111110", 9},
    {"111111110", 10}, {"111111111", 11}};
const Entry kDcChroma[] = {{"00", 0}, {"01", 1}, {"10", 2}, {"110", 3}, {"1110", 4}, {"11110", 5}, {"111110", 6}, {"1111110", 7}, {"11111110", 8},
    {"111111110", 9}, {"1111111110", 10}, {"1111111111", 11}};
constexpr int RL(int run, int level) { return run << 8 | level; }
constexpr int kEnd = 0x7ffe, kEscape = 0x7fff;
#define COEFFICIENT_TAIL \
    {"000000011100", RL(3, 3)}, {"000000010010", RL(4, 3)}, {"000000011110", RL(6, 2)}, {"000000010101", RL(7, 2)}, {"000000010001", RL(8, 2)}, \
    {"000000011111", RL(17, 1)}, {"000000011010", RL(18, 1)}, {"000000011001", RL(19, 1)}, {"000000010111", RL(20, 1)}, {"000000010110", RL(21, 1)}, \
    {"0000000010110", RL(1, 6)}, {"0000000010101", RL(1, 7)}, {"0000000010100", RL(2, 5)}, {"0000000010011", RL(3, 4)}, {"0000000010010", RL(5, 3)}, \
    {"0000000010001", RL(9, 2)}, {"0000000010000", RL(10, 2)}, {"0000000011111", RL(22, 1)}, {"0000000011110", RL(23, 1)}, {"0000000011101", RL(24, 1)}, \
    {"0000000011100", RL(25, 1)}, {"0000000011011", RL(26, 1)}, \
    {"00000000011111", RL(0, 16)}, {"00000000011110", RL(0, 17)}, {"00000000011101", RL(0, 18)}, {"00000000011100", RL(0, 19)}, {"00000000011011", RL(0, 20)}, \
    {"00000000011010", RL(0, 21)}, {"00000000011001", RL(0, 22)}, {"00000000011000", RL(0, 23)}, {"00000000010111", RL(0, 24)}, {"00000000010110", RL(0, 25)}, \
    {"00000000010101", RL(0, 26)}, {"00000000010100", RL(0, 27)}, {"00000000010011", RL(0, 28)}, {"00000000010010", RL(0, 29)}, {"00000000010001", RL(0, 30)}, \
    {"00000000010000", RL(0, 31)}, {"000000000011000", RL(0, 32)}, {"000000000010111", RL(0, 33)}, {"000000000010110", RL(0, 34)}, {"000000000010101", RL(0, 35)}, \
    {"000000000010100", RL(0, 36)}, {"000000000010011", RL(0, 37)}, {"000000000010010", RL(0, 38)}, {"000000000010001", RL(0, 39)}, {"000000000010000", RL(0, 40)}, \
    {"000000000011111", RL(1, 8)}, {"000000000011110", RL(1, 9)}, {"000000000011101", RL(1, 10)}, {"000000000011100", RL(1, 11)}, {"000000000011011", RL(1, 12)}, \
    {"000000000011010", RL(1, 13)}, {"000000000011001", RL(1, 14)}, {"0000000000010011", RL(1, 15)}, {"0000000000010010", RL(1, 16)}, {"0000000000010001", RL(1, 17)}, \
    {"0000000000010000", RL(1, 18)}, {"0000000000010100", RL(6, 3)}, {"0000000000011010", RL(11, 2)}, {"0000000000011001", RL(12, 2)}, {"0000000000011000", RL(13, 2)}, \
    {"0000000000010111", RL(14, 2)}, {"0000000000010110", RL(15, 2)}, {"0000000000010101", RL(16, 2)}, {"0000000000011111", RL(27, 1)}, {"0000000000011110", RL(28, 1)}, \
    {"0000000000011101", RL(29, 1)}, {"0000000000011100", RL(30, 1)}, {"0000000000011011", RL(31, 1)}
const Entry kCoefficient0[] = {{"10", kEnd}, {"000001", kEscape}, {"11", RL(0, 1)}, {"011", RL(1, 1)}, {"0100", RL(0, 2)}, {"0101", RL(2, 1)}, {"00101", RL(0, 3)},
    {"00111", RL(3, 1)}, {"00110", RL(4, 1)}, {"000110", RL(1, 2)}, {"000111", RL(5, 1)}, {"000101", RL(6, 1)}, {"000100", RL(7, 1)}, {"0000110", RL(0, 4)},
    {"0000100", RL(2, 2)}, {"0000111", RL(8, 1)}, {"0000101", RL(9, 1)}, {"00100110", RL(0, 5)}, {"00100001", RL(0, 6)}, {"00100101", RL(1, 3)}, {"00100100", RL(3, 2)},
    {"00100111", RL(10, 1)}, {"00100011", RL(11, 1)}, {"00100010", RL(12, 1)}, {"00100000", RL(13, 1)}, {"0000001010", RL(0, 7)}, {"0000001100", RL(1, 4)},
    {"0000001011", RL(2, 3)}, {"0000001111", RL(4, 2)}, {"0000001001", RL(5, 2)}, {"0000001110", RL(14, 1)}, {"0000001101", RL(15, 1)}, {"0000001000", RL(16, 1)},
    {"000000011101", RL(0, 8)}, {"000000011000", RL(0, 9)}, {"000000010011", RL(0, 10)}, {"000000010000", RL(0, 11)}, {"000000011011", RL(1, 5)}, {"000000010100", RL(2, 4)},
    {"0000000011010", RL(0, 12)}, {"0000000011001", RL(0, 13)}, {"0000000011000", RL(0, 14)}, {"0000000010111", RL(0, 15)}, COEFFICIENT_TAIL};
const Entry kCoefficient1[] = {{"0110", kEnd}, {"000001", kEscape}, {"10", RL(0, 1)}, {"010", RL(1, 1)}, {"110", RL(0, 2)}, {"00101", RL(2, 1)}, {"0111", RL(0, 3)},
    {"00111", RL(3, 1)}, {"000110", RL(4, 1)}, {"00110", RL(1, 2)}, {"000111", RL(5, 1)}, {"0000110", RL(6, 1)}, {"0000100", RL(7, 1)}, {"11100", RL(0, 4)},
    {"0000111", RL(2, 2)}, {"0000101", RL(8, 1)}, {"1111000", RL(9, 1)}, {"11101", RL(0, 5)}, {"000101", RL(0, 6)}, {"1111001", RL(1, 3)}, {"00100110", RL(3, 2)},
    {"1111010", RL(10, 1)}, {"00100001", RL(11, 1)}, {"00100101", RL(12, 1)}, {"00100100", RL(13, 1)}, {"000100", RL(0, 7)}, {"00100111", RL(1, 4)}, {"11111100", RL(2, 3)},
    {"11111101", RL(4, 2)}, {"000000100", RL(5, 2)}, {"000000101", RL(14, 1)}, {"000000111", RL(15, 1)}, {"0000001101", RL(16, 1)}, {"1111011", RL(0, 8)},
    {"1111100", RL(0, 9)}, {"00100011", RL(0, 10)}, {"00100010", RL(0, 11)}, {"00100000", RL(1, 5)}, {"0000001100", RL(2, 4)}, {"11111010", RL(0, 12)},
    {"11111011", RL(0, 13)}, {"11111110", RL(0, 14)}, {"11111111", RL(0, 15)}, COEFFICIENT_TAIL};

struct Tables {
    Table increment = make(kIncrement), type_i = make(kTypeI), type_p = make(kTypeP), type_b = make(kTypeB), pattern = make(kPattern), motion = make(kMotion),
          dc_luma = make(kDcLuma), dc_chroma = make(kDcChroma), coefficient[2] = {make(kCoefficient0), make(kCoefficient1)};
};
const Tables& tables() { static const Tables t; return t; }

const u8 kZigzag[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
const u8 kDefaultIntra[64] = {8, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};

void inverse_dct(s16* b) {
    static float k[8][8];
    static bool ready = false;
    if (!ready) {
        for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) k[x][u] = (float)(std::cos((2 * x + 1) * u * 3.14159265358979 / 16) * (u ? 0.5 : 0.35355339059327));
        ready = true;
    }
    float t[64]{}, o[64]{};
    for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) {
        float c = b[v * 8 + u];
        if (c != 0) for (int x = 0; x < 8; x++) t[v * 8 + x] += c * k[x][u];
    }
    for (int y = 0; y < 8; y++) for (int v = 0; v < 8; v++) for (int x = 0; x < 8; x++) o[y * 8 + x] += t[v * 8 + x] * k[y][v];
    for (int i = 0; i < 64; i++) b[i] = (s16)std::floor(o[i] + 0.5f);
}
u8 clamp8(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
} // namespace

size_t Mpeg2::unit_end(size_t from) const {
    for (size_t i = from; i + 3 < in_.size(); i++) if (!in_[i] && !in_[i + 1] && in_[i + 2] == 1) return i;
    return in_.size();
}
void Mpeg2::sequence(Bits& b) {
    shown_width = b.get(12); shown_height = b.get(12);
    b.skip(8 + 18 + 1 + 10 + 1);
    memcpy(intra_, kDefaultIntra, 64);
    memset(inter_, 16, 64);
    if (b.get(1)) for (int i = 0; i < 64; i++) intra_[kZigzag[i]] = (u8)b.get(8);
    if (b.get(1)) for (int i = 0; i < 64; i++) inter_[kZigzag[i]] = (u8)b.get(8);
    u32 w = (shown_width + 15) & ~15u, h = (shown_height + 15) & ~15u;
    if (w == width && h == height) return;
    width = w; height = h;
    for (auto& p : pic_) { p.y.assign(w * h, 16); p.cb.assign(w * h / 4, 128); p.cr.assign(w * h / 4, 128); }
}
void Mpeg2::extension(Bits& b) {
    u32 id = b.get(4);
    if (id == 1) {
        b.skip(8);
        bool progressive = b.get(1);
        if (!progressive || b.get(2) != 1) supported_ = false;
    } else if (id == 8) {
        for (auto& d : fcode_) for (int& f : d) f = (int)b.get(4);
        dc_precision_ = (int)b.get(2);
        u32 structure = b.get(2);
        b.skip(1);
        bool frame_only = b.get(1), concealment = b.get(1);
        nonlinear_ = b.get(1); intra_vlc_ = b.get(1); alternate_ = b.get(1);
        if (structure != 3 || !frame_only || concealment || nonlinear_ || alternate_) supported_ = false;
    }
}
void Mpeg2::block(Bits& b, int i, bool intra, int scale, int* dc, s16* out) {
    memset(out, 0, 64 * sizeof(s16));
    const Tables& t = tables();
    const Table& c = t.coefficient[intra && intra_vlc_];
    int n = 0, sum = 0;
    if (intra) {
        int channel = i < 4 ? 0 : i - 3;
        Code s = (i < 4 ? t.dc_luma : t.dc_chroma).t[b.peek(16)];
        if (!s.length) { errors++; b.at = b.size * 8 + 1; return; }
        b.skip(s.length);
        if (s.value) {
            int v = (int)b.get((u32)s.value);
            dc[channel] += v >> (s.value - 1) ? v : v - (1 << s.value) + 1;
        }
        out[0] = (s16)(dc[channel] << (3 - dc_precision_));
        sum = out[0];
        n = 1;
    }
    for (;;) {
        int run, level;
        if (!intra && n == 0 && b.peek(1)) { run = 0; level = b.get(2) & 1 ? -1 : 1; }
        else {
            Code s = c.t[b.peek(16)];
            if (!s.length) { errors++; b.at = b.size * 8 + 1; return; }
            b.skip(s.length);
            if (s.value == kEnd) break;
            if (s.value == kEscape) { run = (int)b.get(6); level = (int)b.get(12); if (level > 2047) level -= 4096; }
            else { run = s.value >> 8; level = s.value & 255; if (b.get(1)) level = -level; }
        }
        n += run;
        if (n > 63) { errors++; b.at = b.size * 8 + 1; return; }
        int z = kZigzag[n++], v;
        if (intra) v = level * scale * intra_[z] * 2 / 32;
        else v = (2 * level + (level > 0 ? 1 : -1)) * scale * inter_[z] / 32;
        v = std::clamp(v, -2048, 2047);
        out[z] = (s16)v;
        sum += v;
    }
    if (!(sum & 1)) out[63] ^= 1;
    inverse_dct(out);
}
void Mpeg2::predict(const Picture& ref, Picture& out, u32 mx, u32 my, const int* mv, bool average) {
    auto plane = [&](const std::vector<u8>& s, std::vector<u8>& d, int w, int h, int x0, int y0, int n, int vx, int vy) {
        int sx = x0 + (vx >> 1), sy = y0 + (vy >> 1), hx = vx & 1, hy = vy & 1;
        sx = std::clamp(sx, 0, w - n - hx); sy = std::clamp(sy, 0, h - n - hy);
        const u8* p = &s[(size_t)(sy * w + sx)];
        u8* q = &d[(size_t)(y0 * w + x0)];
        for (int y = 0; y < n; y++, p += w, q += w) for (int x = 0; x < n; x++) {
            int v = p[x];
            if (hx && hy) v = (v + p[x + 1] + p[x + w] + p[x + w + 1] + 2) >> 2;
            else if (hx) v = (v + p[x + 1] + 1) >> 1;
            else if (hy) v = (v + p[x + w] + 1) >> 1;
            q[x] = (u8)(average ? (q[x] + v + 1) >> 1 : v);
        }
    };
    int w = (int)width, h = (int)height;
    plane(ref.y, out.y, w, h, (int)mx * 16, (int)my * 16, 16, mv[0], mv[1]);
    plane(ref.cb, out.cb, w / 2, h / 2, (int)mx * 8, (int)my * 8, 8, mv[0] / 2, mv[1] / 2);
    plane(ref.cr, out.cr, w / 2, h / 2, (int)mx * 8, (int)my * 8, 8, mv[0] / 2, mv[1] / 2);
}
void Mpeg2::slice(Bits& b, u32 row, Picture& out) {
    const Tables& t = tables();
    int scale = (int)b.get(5) * 2, dc[3], mv[2][2]{}, base = 128 << dc_precision_, last = 0;
    auto reset_dc = [&] { dc[0] = dc[1] = dc[2] = base; };
    reset_dc();
    if (b.get(1)) { b.skip(8); while (b.get(1)) b.skip(8); }
    u32 across = width / 16, down = height / 16;
    if (row >= down) return;
    int mb = (int)(row * across) - 1;
    bool first = true;
    const Picture &before = pic_[type_ == 3 ? older_ : newer_], &after = pic_[newer_];
    auto motion = [&](int flags, u32 x, u32 y) {
        if (flags & Forward) predict(before, out, x, y, mv[0], false);
        if (flags & Backward) predict(after, out, x, y, mv[1], flags & Forward);
    };
    while (!b.over() && b.peek(23)) {
        int step = 0;
        for (;;) {
            Code c = t.increment.t[b.peek(16)];
            if (!c.length) { errors++; return; }
            b.skip(c.length);
            if (c.value == 100) step += 33; else { step += c.value; break; }
        }
        for (int i = 1; i < step && !first; i++) {          // macroblocks left out repeat the prediction
            if (++mb >= (int)(across * down)) return;
            reset_dc();
            if (type_ == 2) { memset(mv, 0, sizeof mv); motion(Forward, (u32)mb % across, (u32)mb / across); }
            else motion(last, (u32)mb % across, (u32)mb / across);
        }
        mb += first ? step : 1;
        first = false;
        if (mb >= (int)(across * down)) { errors++; return; }
        u32 x = (u32)mb % across, y = (u32)mb / across;
        Code c = (type_ == 1 ? t.type_i : type_ == 2 ? t.type_p : t.type_b).t[b.peek(16)];
        if (!c.length) { errors++; return; }
        b.skip(c.length);
        int flags = c.value;
        if (flags & Quant) scale = (int)b.get(5) * 2;
        for (int d = 0; d < 2; d++) if (flags & (d ? Backward : Forward)) for (int k = 0; k < 2; k++) {
            Code m = t.motion.t[b.peek(16)];
            if (!m.length) { errors++; return; }
            b.skip(m.length);
            int f = 1 << (fcode_[d][k] - 1), delta = m.value;
            if (delta) {
                bool negative = b.get(1);
                if (f > 1) delta = (delta - 1) * f + (int)b.get((u32)fcode_[d][k] - 1) + 1;
                if (negative) delta = -delta;
            }
            int v = mv[d][k] + delta, high = 16 * f;
            if (v < -high) v += 2 * high;
            if (v >= high) v -= 2 * high;
            mv[d][k] = v;
        }
        int coded = 0;
        if (flags & Intra) { memset(mv, 0, sizeof mv); coded = 63; }
        else {
            reset_dc();
            if (type_ == 2 && !(flags & Forward)) { memset(mv, 0, sizeof mv); motion(Forward, x, y); }
            else motion(flags, x, y);
            if (flags & Pattern) {
                Code p = t.pattern.t[b.peek(16)];
                if (!p.length) { errors++; return; }
                b.skip(p.length);
                coded = p.value;
            }
        }
        last = flags & (Forward | Backward);
        for (int i = 0; i < 6; i++) if (coded >> (5 - i) & 1) {
            s16 d[64];
            block(b, i, flags & Intra, scale, dc, d);
            if (b.over()) { errors++; return; }
            u8* q; u32 stride;
            if (i < 4) { stride = width; q = &out.y[(y * 16 + (u32)(i >> 1) * 8) * width + x * 16 + (u32)(i & 1) * 8]; }
            else { stride = width / 2; q = &(i == 4 ? out.cb : out.cr)[y * 8 * stride + x * 8]; }
            for (int r = 0; r < 8; r++, q += stride) for (int k = 0; k < 8; k++) q[k] = clamp8(d[r * 8 + k] + (flags & Intra ? 0 : q[k]));
        }
    }
}

const Mpeg2::Picture* Mpeg2::next() {
    for (;;) {
        // Find one complete picture: from here to the next picture, group or sequence header.
        size_t p = unit_end(at_);
        size_t end = p, picture = 0;
        bool found = false;
        for (size_t i = p; i + 3 < in_.size(); i = unit_end(i + 3)) {
            u8 id = in_[i + 3];
            if (found && (id == 0 || id == 0xb3 || id == 0xb8 || id == 0xb7)) { end = i; break; }
            if (id == 0 && !found) { found = true; picture = i; }
            end = in_.size();
        }
        (void)picture;
        if (!found || (end == in_.size() && !ended_)) {
            if (!ended_) return nullptr;
            if (!found) {
                if (flushed_ || !have_ref_) return nullptr;
                flushed_ = true;
                return &pic_[newer_];
            }
        }
        int shown = -1;
        Picture* out = nullptr;
        for (size_t i = p; i < end;) {
            size_t e = std::min(unit_end(i + 3), end);
            u8 id = in_[i + 3];
            Bits b{&in_[i + 4], e - i - 4};
            if (id == 0xb3) sequence(b);
            else if (id == 0xb5) extension(b);
            else if (id == 0) { b.skip(10); type_ = (int)b.get(3); out = nullptr; }
            else if (id >= 1 && id <= 0xaf && width && supported_) {
                if (!out) {
                    pictures++;
                    if (type_ == 3) { shown = 3 - older_ - newer_; out = &pic_[shown]; }
                    else {                                  // the previous reference is now due on screen
                        int next = older_;
                        older_ = newer_; newer_ = next;
                        out = &pic_[newer_];
                        if (have_ref_) shown = older_;
                        have_ref_ = true;
                    }
                }
                // While decoding a reference, predictions come from the one before it.
                if (type_ != 3) { int keep = newer_; newer_ = older_; slice(b, id - 1u, pic_[keep]); newer_ = keep; }
                else slice(b, id - 1u, *out);
            }
            i = e;
        }
        at_ = end;
        if (at_ > 1 << 20) { in_.erase(in_.begin(), in_.begin() + (long long)at_); at_ = 0; }
        if (!supported_) return nullptr;
        if (shown >= 0) return &pic_[shown];
    }
}

void Mpeg2::to_rgba(const Picture& p, u32 stride, u32 w, u32 h, u32* out) {
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
        int l = (p.y[y * stride + x] - 16) * 298, cb = p.cb[y / 2 * (stride / 2) + x / 2] - 128, cr = p.cr[y / 2 * (stride / 2) + x / 2] - 128;
        *out++ = clamp8((l + 409 * cr + 128) >> 8) | clamp8((l - 100 * cb - 208 * cr + 128) >> 8) << 8 | clamp8((l + 516 * cb + 128) >> 8) << 16 | 0xff000000u;
    }
}
