#include "prompts.h"

#include "render.h"            // before the Windows headers, which use the name DrawState
#include "scene.h"
#include "skip.h"
#include "canvas.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {
const Color kInk{0.10f, 0.11f, 0.14f}, kCap{0.93f, 0.94f, 0.97f}, kSide{0.62f, 0.64f, 0.70f}, kDark{0.13f, 0.14f, 0.17f}, kRim{0.62f, 0.64f, 0.70f}, kWhite{1, 1, 1};

std::string short_name(std::string s) {
    static const std::pair<const char*, const char*> names[] = {{"Up", "\u2191"}, {"Down", "\u2193"}, {"Left", "\u2190"}, {"Right", "\u2192"}, {"Return", "Enter"}, {"Escape", "Esc"}, {"Backspace", "Back"},
        {"PageUp", "PgUp"}, {"PageDown", "PgDn"}, {"CapsLock", "Caps"}, {"Left Shift", "Shift"}, {"Right Shift", "Shift"}, {"Left Ctrl", "Ctrl"}, {"Right Ctrl", "Ctrl"}, {"Left Alt", "Alt"}, {"Right Alt", "Alt"},
        {"Insert", "Ins"}, {"Delete", "Del"}, {"Left GUI", "Win"}, {"Right GUI", "Win"}};
    for (auto& [from, to] : names) if (s == from) return to;
    if (s.starts_with("Keypad ")) return s.substr(7);
    return s;
}
// Text in the middle of a place, as large as fits.
void word(Canvas& c, const std::string& t, Rect r, float most, Color ink) {
    float size = most;
    const float w = c.text_width(t, size, true);
    if (w > r.w) size *= r.w / w;
    c.text(t, {r.x - 10, r.y - 10, r.w + 20, r.h + 20}, size, ink, Align::Center, true, true);
}
void key(Canvas& c, Rect r, const std::string& name) {
    const float round = r.h * 0.2f;
    c.box(r, kSide, round);
    c.box({r.x + r.w * 0.05f, r.y + r.h * 0.03f, r.w * 0.9f, r.h * 0.84f}, kCap, round * 0.8f);
    word(c, short_name(name), {r.x + r.w * 0.1f, r.y + r.h * 0.03f, r.w * 0.8f, r.h * 0.82f}, r.h * 0.62f, kInk);
}
// Four small keys, as they lie on the keyboard.
void keys(Canvas& c, Rect r, const std::string& up, const std::string& left, const std::string& down, const std::string& right) {
    const float s = r.w / 3.15f, g = (r.w - 3 * s) / 2, y = r.y + (r.h - 2 * s - g) / 2;
    key(c, {r.x + s + g, y, s, s}, up);
    key(c, {r.x, y + s + g, s, s}, left);
    key(c, {r.x + s + g, y + s + g, s, s}, down);
    key(c, {r.x + 2 * (s + g), y + s + g, s, s}, right);
}
void mouse(Canvas& c, Rect r, int button) {                // -1: the mouse itself is moved, sideways
    if (button < 0) {
        const float y = r.y + r.h / 2, a = r.w * 0.13f;
        for (int side : {0, 1}) {
            const float tip = side ? r.x + r.w * 0.98f : r.x + r.w * 0.02f, back = side ? tip - a : tip + a;
            for (float d : {-a, a}) { c.line(tip, y, back, y + d, kInk, r.w * 0.12f); }
            for (float d : {-a, a}) { c.line(tip, y, back, y + d, kWhite, r.w * 0.06f); }
        }
        r = {r.x + r.w * 0.16f, r.y + r.h * 0.1f, r.w * 0.68f, r.h * 0.8f};
    }
    const Rect m = {r.x + r.w * 0.19f, r.y + r.h * 0.02f, r.w * 0.62f, r.h * 0.96f};
    const Color lit{0.25f, 0.72f, 1.0f};
    c.box(m, kCap, m.w * 0.45f);
    const float top = m.h * 0.44f;
    c.push({button == 2 ? m.x + m.w / 2 : m.x, m.y, button == 1 ? m.w : m.w / 2, top});
    if (button == 0 || button == 2) c.box(m, lit, m.w * 0.45f);
    c.pop();
    c.line(m.x, m.y + top, m.x + m.w, m.y + top, kInk, r.w * 0.045f);
    c.line(m.x + m.w / 2, m.y, m.x + m.w / 2, m.y + top, kInk, r.w * 0.045f);
    c.box({m.x + m.w * 0.38f, m.y + m.h * 0.1f, m.w * 0.24f, m.h * 0.24f}, button == 1 ? lit : kSide, m.w * 0.12f);
    c.frame(m, kInk, r.w * 0.05f, m.w * 0.45f);
}
void disc(Canvas& c, Rect r) { const float s = std::min(r.w, r.h); const Rect q = {r.x + (r.w - s) / 2, r.y + (r.h - s) / 2, s, s}; c.box(q, kRim, s / 2); c.box(q.in(s * 0.06f), kDark, s * 0.44f); }
void cross(Canvas& c, Rect r, int lit) {                   // the four directions; -1: all alike
    const float s = std::min(r.w, r.h), a = s * 0.34f, x = r.x + (r.w - s) / 2, y = r.y + (r.h - s) / 2, m = (s - a) / 2;
    c.box({x + m, y, a, s}, kRim, a * 0.2f); c.box({x, y + m, s, a}, kRim, a * 0.2f);
    const float e = s * 0.05f;
    c.box({x + m + e, y + e, a - 2 * e, s - 2 * e}, kDark, a * 0.15f); c.box({x + e, y + m + e, s - 2 * e, a - 2 * e}, kDark, a * 0.15f);
    const Rect part[4] = {{x + m + 2 * e, y + 2 * e, a - 4 * e, m - e}, {x + m + 2 * e, y + m + a - e, a - 4 * e, m - e}, {x + 2 * e, y + m + 2 * e, m - e, a - 4 * e}, {x + m + a - e, y + m + 2 * e, m - e, a - 4 * e}};
    if (lit >= 0) c.box(part[lit], kWhite, a * 0.1f);
}
// A button of an Xbox controller, by its name in SDL.
void pad_button(Canvas& c, Rect r, const std::string& b) {
    static const std::tuple<const char*, const char*, Color> faces[] = {{"a", "A", {0.42f, 0.86f, 0.32f}}, {"b", "B", {1.0f, 0.36f, 0.34f}}, {"x", "X", {0.36f, 0.66f, 1.0f}}, {"y", "Y", {1.0f, 0.82f, 0.25f}}};
    for (auto& [id, t, ink] : faces) if (b == id) { disc(c, r); word(c, t, r, std::min(r.w, r.h) * 0.74f, ink); return; }
    static const char* ways[] = {"dpup", "dpdown", "dpleft", "dpright"};
    for (int i = 0; i < 4; i++) if (b == ways[i]) { cross(c, r, i); return; }
    if (b == "leftstick" || b == "rightstick") { disc(c, r); const float s = std::min(r.w, r.h); c.frame(Rect{r.x + (r.w - s) / 2, r.y + (r.h - s) / 2, s, s}.in(s * 0.2f), kRim, s * 0.04f, s * 0.3f); word(c, b == "leftstick" ? "L" : "R", r, s * 0.42f, kWhite); return; }
    if (b == "start" || b == "back") {
        disc(c, r);
        const float s = std::min(r.w, r.h), x = r.x + r.w / 2, y = r.y + r.h / 2;
        if (b == "start") for (int i = -1; i <= 1; i++) c.line(x - s * 0.2f, y + (float)i * s * 0.13f, x + s * 0.2f, y + (float)i * s * 0.13f, kWhite, s * 0.06f);
        else { c.frame({x - s * 0.2f, y - s * 0.16f, s * 0.26f, s * 0.22f}, kWhite, s * 0.05f, 1); c.frame({x - s * 0.06f, y - s * 0.04f, s * 0.26f, s * 0.22f}, kWhite, s * 0.05f, 1); }
        return;
    }
    const bool trigger = b.ends_with("trigger"), shoulder = b.ends_with("shoulder");
    const std::string t = trigger ? (b[0] == 'l' ? "LT" : "RT") : shoulder ? (b[0] == 'l' ? "LB" : "RB") : b;
    const Rect q = trigger ? Rect{r.x + r.w * 0.08f, r.y + r.h * 0.02f, r.w * 0.84f, r.h * 0.96f} : Rect{r.x, r.y + r.h * 0.2f, r.w, r.h * 0.6f};
    const float round = trigger ? q.w * 0.34f : q.h * 0.3f;
    c.box(q, kRim, round); c.box(q.in(r.h * 0.05f), kDark, round * 0.85f);
    word(c, t, q.in(r.h * 0.08f), r.h * 0.5f, kWhite);
}
// Where the lettering has its buttons (256 x 256, upside down).
struct Place { const char* what; float x0, y0, x1, y1; };
constexpr Place kPlaces[] = {{"stick", 38, 2, 72, 34}, {"r1", 77, 3, 107, 33}, {"l1", 113, 3, 143, 33}, {"cross", 151, 3, 183, 35}, {"r2", 189, 3, 219, 33}, {"l2", 224, 3, 254, 33},
    {"b:cross", 1, 42, 21, 62}, {"circle", 24, 42, 44, 62}, {"square", 45, 42, 65, 62}, {"triangle", 68, 42, 88, 62}, {"right stick", 187, 37, 221, 69}};

// --- "hold to skip" -----------------------------------------------------------------
// The signs are drawn once, for each kind of button; the ring is painted into a copy whenever it grows.
struct Sign { u32 w[3]{}, h[3]{}; std::vector<u32> px[3]; } g_signs[4];         // 0: "hold", 1: "skipping", 2: "press"
constexpr float kSign = 64, kSignScale = 2.5f;              // height, and how much finer it is drawn
void make_signs(Canvas& c, const PromptNames& n, bool italian) {
    for (int set = 0; set < 4; set++) for (int kind = 0; kind < 3; kind++) {
        const bool typed = set == (int)Prompts::Keyboard || (set == (int)Prompts::Mouse && !n.mouse.count("cross"));       // a small key is hard to read
        const std::string name = typed ? " " + short_name(n.keys.at("cross")) : "";
        const std::string words[3] = {italian ? "Tieni premuto" + name + " per saltare" : "Hold" + name + " to skip", italian ? "Salto la scena" : "Skipping", italian ? "Premi" + name + " per saltare" : "Press" + name + " to skip"};
        const float w = kSign + (kind == 2 ? c.text_width(words[2], 19, true) : std::max(c.text_width(words[0], 19, true), c.text_width(words[1], 19, true))) + 26;
        c.scaled((int)(w * kSignScale), (int)(kSign * kSignScale), kSignScale);
        if (!c.begin()) return;
        c.clear();
        c.box({0, 0, w, kSign}, Color{0.02f, 0.03f, 0.06f, 0.78f}, kSign / 2);
        const Rect r = {16, 16, kSign - 32, kSign - 32};
        if (kind != 1) {
            if (set == (int)Prompts::Xbox) pad_button(c, r, n.pad.at("cross"));
            else if (auto m = n.mouse.find("cross"); set == (int)Prompts::Mouse && m != n.mouse.end()) mouse(c, r, m->second);
            else if (set != (int)Prompts::Console) key(c, r, n.keys.at("cross"));
            else {                                          // the PlayStation's cross
                disc(c, r);
                const float s = r.w * 0.2f, x = r.x + r.w / 2, y = r.y + r.h / 2;
                for (float d : {-s, s}) c.line(x - s, y - d, x + s, y + d, Color{0.55f, 0.66f, 1.0f}, r.w * 0.1f);
            }
        }
        c.text(words[kind], {kSign - 2, 0, w - kSign, kSign}, 19, kWhite, Align::Left, true, true);
        c.end();
        Sign& s = g_signs[set];
        if (!c.pixels(s.w[kind], s.h[kind], s.px[kind])) return;
    }
}
// A ring round the button, from `from` on, clockwise; both in turns.
void ring(std::vector<u32>& px, u32 w, u32 h, float from, float length) {
    const float c = (float)h / 2, inner = c * 0.72f, outer = c * 0.88f;
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < std::min(w, h); x++) {
        const float dx = (float)x + 0.5f - c, dy = (float)y + 0.5f - c, d = std::hypot(dx, dy);
        const float in = std::clamp(std::min(d - inner, outer - d) + 0.5f, 0.0f, 1.0f);
        if (in <= 0) continue;
        float turn = std::atan2(dx, -dy) / 6.2831853f - from;
        turn -= std::floor(turn);
        const float lit = std::clamp((length - turn) * d * 6.2831853f, 0.0f, 1.0f);
        const float ink[3] = {0.18f + 0.0f * lit, 0.2f + 0.75f * lit, 0.26f + 0.24f * lit};
        u32& p = px[(size_t)y * w + x];
        u32 out = 0;
        for (int s = 0; s < 24; s += 8) out |= (u32)std::lround((float)(p >> s & 255) * (1 - in) + ink[s / 8] * 255 * in) << s;
        p = out | (u32)std::lround((float)(p >> 24) * (1 - in) + 255 * in) << 24;
    }
}
}

void prompts_skip_sign(Prompts set) {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    static float alpha = 0, light = 1, spin = 0;
    const auto now = Clock::now();
    if (now - last < std::chrono::milliseconds(15)) return;
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - last).count());
    last = now;
    const SkipView v = skip_view();
    const bool on = v.offer || v.progress > 0 || v.skipping;
    const float before = light;
    alpha = std::clamp(alpha + (on ? dt / 0.12f : -dt / 0.25f), 0.0f, 1.0f);
    light = std::clamp(light + (v.skipping ? -dt / 0.2f : dt / 0.3f), 0.0f, 1.0f);
    if (light != before) render_dim(light);
    static bool shown = false;
    const Sign& s = g_signs[(int)set & 3];
    if (alpha <= 0 || s.px[2].empty()) { if (shown) render_corner(0, 0, nullptr, 0, 0); shown = false; return; }
    static int kind = 0;                        // while it fades it stays what it was
    if (on) kind = v.skipping ? 1 : v.quick ? 2 : 0;
    std::vector<u32> px = s.px[kind];
    const u32 w = s.w[kind], h = s.h[kind];
    spin += dt;
    if (kind == 1) ring(px, w, h, spin * 1.1f, 0.3f); else if (kind == 0) ring(px, w, h, 0, v.progress);
    render_corner(w, h, px.data(), 0.075f, alpha);
    shown = true;
}
void prompts_make(const std::filesystem::path& art, const PromptNames& n, bool italian, const std::string& test_folder) {
    std::vector<PromptPlace> places;
    for (auto& p : kPlaces) places.push_back({(u32)p.x0, (u32)p.y0, (u32)p.x1, (u32)p.y1});
    Canvas c;
    if (!c.open(nullptr, art)) { printf("buttons: their pictures cannot be drawn; the game shows its own\n"); return; }
    c.scaled(1024, 1024, 4);
    for (Prompts set : {Prompts::Xbox, Prompts::Keyboard, Prompts::Mouse}) {
        if (!c.begin()) return;
        c.clear();
        for (auto& p : kPlaces) {
            const Rect r = {p.x0, 256 - p.y1, p.x1 - p.x0, p.y1 - p.y0};
            const std::string what = std::string(p.what) == "b:cross" ? "cross" : p.what;
            if (what == "right stick") {
                if (set == Prompts::Xbox) pad_button(c, r, "rightstick");
                else if (set == Prompts::Mouse) mouse(c, r, -1);
                else keys(c, r, n.keys.at("look_up"), n.keys.at("look_left"), n.keys.at("look_down"), n.keys.at("look_right"));
            } else if (what == "stick") { if (set == Prompts::Xbox) pad_button(c, r, "leftstick"); else keys(c, r, n.keys.at("stick_up"), n.keys.at("stick_left"), n.keys.at("stick_down"), n.keys.at("stick_right")); }
            else if (what == "cross" && what == p.what) { if (set == Prompts::Xbox) cross(c, r, -1); else keys(c, r, n.keys.at("up"), n.keys.at("left"), n.keys.at("down"), n.keys.at("right")); }
            else if (set == Prompts::Xbox) pad_button(c, r, n.pad.at(what));
            else if (auto m = n.mouse.find(what); set == Prompts::Mouse && m != n.mouse.end()) mouse(c, r, m->second);
            else key(c, r, n.keys.at(what));
        }
        c.end();
        u32 w, h;
        std::vector<u32> px;
        if (!c.pixels(w, h, px) || w != 1024 || h != 1024) return;
        if (!test_folder.empty()) render_write_png((test_folder + "/buttons" + std::to_string((int)set) + ".png").c_str(), w, h, px.data());
        std::vector<u32> flipped(px.size());
        for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
            const u32 v = px[(size_t)(h - 1 - y) * w + x], a = v >> 24;
            u32 out = (a * 128 + 127) / 255 << 24;              // as the console counts, and colours that are not yet multiplied
            for (int s = 0; s < 24; s += 8) out |= (a ? std::min(255u, ((v >> s & 255) * 255 + a / 2) / a) : 0) << s;
            flipped[(size_t)y * w + x] = out;
        }
        scene_prompts((u32)set, places, std::move(flipped));
    }
    make_signs(c, n, italian);
}
