// The picture is first spread out very smoothly. The line half-way between two colours is then a smooth curve, whatever
// the steps of the small picture were, and the change from one colour to the other is made steep along that curve. Where
// neighbours differ little (shading, gradients) the smooth picture stays. No point gets a colour its neighbours lack.
#include "sharpen.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kSteep = 3.2f;                  // how much shorter the change becomes
constexpr float kSoft = 0.05f, kHard = 0.22f;   // difference between neighbours from which on it is an edge
struct Tap { int from; float smooth[4], plain[4], mix; };
std::vector<Tap> taps(u32 n, u32 times) {
    std::vector<Tap> t(n * times);
    for (u32 i = 0; i < t.size(); i++) {
        const float at = ((float)i + 0.5f) / (float)times - 0.5f, base = std::floor(at), f = at - base, g = 1 - f;
        t[i] = {(int)base - 1, {g * g * g / 6, (4 - 6 * f * f + 3 * f * f * f) / 6, (4 - 6 * g * g + 3 * g * g * g) / 6, f * f * f / 6},
                {-0.5f * f * g * g, 1 + f * f * (1.5f * f - 2.5f), 1 + g * g * (1.5f * g - 2.5f), -0.5f * g * f * f}, f};
    }
    return t;
}
}

std::vector<u32> sharpen(const u32* rgba, u32 w, u32 h, u32 times) {
    const u32 W = w * times, H = h * times;
    const auto clamp_x = [&](int x) { return (size_t)std::clamp(x, 0, (int)w - 1); };
    const auto clamp_y = [&](int y) { return (size_t)std::clamp(y, 0, (int)h - 1); };
    // colours count as much as they are visible, or what is written in invisible points would shine through
    std::vector<float> in((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const float a = (float)(rgba[i] >> 24) / 128;
        for (int c = 0; c < 3; c++) in[i * 4 + c] = (float)(rgba[i] >> c * 8 & 255) / 255 * a;
        in[i * 4 + 3] = a;
    }
    // least and most of each point and its eight neighbours
    std::vector<float> low(in.size()), high(in.size());
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) for (int c = 0; c < 4; c++) {
        float lo = 1e9f, hi = -1e9f;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const float v = in[(clamp_y((int)y + j) * w + clamp_x((int)x + i)) * 4 + c]; lo = std::min(lo, v); hi = std::max(hi, v); }
        low[((size_t)y * w + x) * 4 + c] = lo; high[((size_t)y * w + x) * 4 + c] = hi;
    }
    const std::vector<Tap> across = taps(w, times), down = taps(h, times);
    std::vector<float> wide[2] = {std::vector<float>((size_t)W * h * 4), std::vector<float>((size_t)W * h * 4)};        // smooth, plain
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < W; x++) {
        const Tap& t = across[x];
        for (int k = 0; k < 4; k++) {
            const float* p = &in[(y * (size_t)w + clamp_x(t.from + k)) * 4];
            for (int c = 0; c < 4; c++) { wide[0][((size_t)y * W + x) * 4 + c] += p[c] * t.smooth[k]; wide[1][((size_t)y * W + x) * 4 + c] += p[c] * t.plain[k]; }
        }
    }
    std::vector<u32> out((size_t)W * H);
    std::vector<float> row[2] = {std::vector<float>((size_t)W * 4), std::vector<float>((size_t)W * 4)};
    std::vector<float> least((size_t)W * 4), most((size_t)W * 4);      // for this line, going gradually from point to point
    for (u32 y = 0; y < H; y++) {
        const Tap& t = down[y];
        const size_t above = clamp_y(t.from + 1) * w, below = clamp_y(t.from + 2) * w;
        for (u32 x = 0; x < W; x++) {
            const Tap& s = across[x];
            const size_t left = clamp_x(s.from + 1), right = clamp_x(s.from + 2);
            const float k[4] = {(1 - s.mix) * (1 - t.mix), s.mix * (1 - t.mix), (1 - s.mix) * t.mix, s.mix * t.mix};
            const size_t at[4] = {(above + left) * 4, (above + right) * 4, (below + left) * 4, (below + right) * 4};
            for (int c = 0; c < 4; c++) {
                least[x * 4 + c] = low[at[0] + c] * k[0] + low[at[1] + c] * k[1] + low[at[2] + c] * k[2] + low[at[3] + c] * k[3];
                most[x * 4 + c] = high[at[0] + c] * k[0] + high[at[1] + c] * k[1] + high[at[2] + c] * k[2] + high[at[3] + c] * k[3];
            }
        }
        for (int s = 0; s < 2; s++) {
            std::fill(row[s].begin(), row[s].end(), 0.0f);
            for (int k = 0; k < 4; k++) {
                const float *p = &wide[s][clamp_y(t.from + k) * W * 4], weight = s ? t.plain[k] : t.smooth[k];
                for (size_t i = 0; i < (size_t)W * 4; i++) row[s][i] += p[i] * weight;
            }
        }
        for (u32 x = 0; x < W; x++) {
            float v[4];
            for (int c = 0; c < 4; c++) {
                const float lo = least[x * 4 + c], hi = most[x * 4 + c], range = hi - lo, middle = (lo + hi) / 2;
                const float edge = std::clamp(middle + (row[0][x * 4 + c] - middle) * kSteep, lo, hi), plain = std::clamp(row[1][x * 4 + c], lo, hi);
                float k = std::clamp((range - kSoft) / (kHard - kSoft), 0.0f, 1.0f);
                k = k * k * (3 - 2 * k);
                v[c] = plain + (edge - plain) * k;
            }
            const float a = v[3];
            u32 p = (u32)std::clamp(std::lround(a * 128), 0l, 255l) << 24;
            if (a > 0.004f) for (int c = 0; c < 3; c++) p |= (u32)std::clamp(std::lround(v[c] / a * 255), 0l, 255l) << c * 8;
            else p |= rgba[(size_t)(y / times) * w + x / times] & 0xffffff;
            out[(size_t)y * W + x] = p;
        }
    }
    return out;
}
