#include "ui.h"

#include <algorithm>
#include <cmath>

void Ui::begin() {
    now.clear();
    said.clear();
    hot.clear();
    layer = 0;
    clips.clear();
    if (in.pressed) by_keys = false;
    if (in.key >= Key::Up && in.key <= Key::Right) go(in.key);
    if (in.key == Key::Ok) by_keys = true;
}
void Ui::end() {
    widgets = now;
    if (in.released) { down.clear(); drag.clear(); }
    in.pressed = in.released = false;
    in.wheel = 0;
    in.key = Key::None;
    in.typed.clear();
    in.erase = false;
    force.clear();
}

// Arrow keys: the nearest thing in that direction.
void Ui::go(Key k) {
    by_keys = true;
    const int top = dialog ? 1 : 0;
    const Widget* from = nullptr;
    for (auto& w : widgets) if (w.id == focus && w.layer == top) from = &w;
    const Widget* best = nullptr;
    float distance = 1e9f;
    for (auto& w : widgets) {
        if (!w.enabled || w.layer != top || &w == from) continue;
        if (!from) { best = &w; break; }
        const float ax = from->r.x + from->r.w / 2, ay = from->r.y + from->r.h / 2, bx = w.r.x + w.r.w / 2, by = w.r.y + w.r.h / 2;
        float along = k == Key::Up ? ay - by : k == Key::Down ? by - ay : k == Key::Left ? ax - bx : bx - ax, across;
        if (k == Key::Up || k == Key::Down) across = std::max({0.0f, w.r.x - (from->r.x + from->r.w), from->r.x - (w.r.x + w.r.w)}) + std::fabs(ax - bx) * 0.1f;
        else across = std::max({0.0f, w.r.y - (from->r.y + from->r.h), from->r.y - (w.r.y + w.r.h)}) + std::fabs(ay - by) * 0.4f;
        if (along < 4) continue;
        const float d = along + across * 2.5f;
        if (d < distance) { distance = d; best = &w; }
    }
    if (!best) return;
    focus = best->id;
    for (auto& [id, view] : views) {                // bring it into view
        if (best->r.x < view.x || best->r.x > view.x + view.w || best->id.find(id) != 0) continue;
        if (best->r.y < view.y) offsets[id] -= view.y - best->r.y + 8;
        if (best->r.y + best->r.h > view.y + view.h) offsets[id] += best->r.y + best->r.h - view.y - view.h + 8;
    }
}

bool Ui::active(const std::string& id, Rect r, bool enabled) {
    const bool mine = layer == (dialog ? 1 : 0);
    now.push_back({id, r, enabled && mine, layer});
    if (!enabled || !mine) return false;
    bool seen = true;
    for (auto& q : clips) seen = seen && q.has(in.x, in.y);
    const bool over = seen && r.has(in.x, in.y);
    if (over && !by_keys) hot = id;
    if (over && in.pressed) { down = id; focus = id; }
    return (over && in.released && down == id) || (in.key == Key::Ok && focus == id && by_keys) || force == id;
}
float Ui::ease(const std::string& id, float to, float speed) {
    auto [it, fresh] = moves.try_emplace(id, to);
    it->second += (to - it->second) * std::min(1.0f, dt * speed);
    if (std::fabs(it->second - to) < 0.002f) it->second = to;
    return it->second;
}

void Ui::panel(Rect r, float k) {
    c.box(r, look::panel.fade(k), 14);
    c.frame(r, look::edge.fade(0.75f * k), 1.5f, 14);
}
bool Ui::button(const std::string& id, Rect r, const std::string& text, bool enabled, Color tint) {
    const bool hit = active(id, r, enabled);
    const float h = ease(id, hovered(id) && enabled ? 1.0f : 0.0f), dim = enabled ? 1 : 0.35f;
    if (down == id) r = r.in(1.5f);
    c.box(r, mix(Color{tint.r * 0.25f, tint.g * 0.25f, tint.b * 0.25f, 0.6f}, Color{tint.r * 0.5f, tint.g * 0.5f, tint.b * 0.5f, 0.85f}, h).fade(dim), 10);
    c.frame(r, mix(tint.fade(0.8f), look::yellow, h).fade(dim), 1.5f + h, 10);
    c.title(text, r.x + r.w / 2, r.y + (r.h - 15) / 2, 15, mix(look::white, look::yellow, h).fade(dim), Align::Center, r.w - 20);
    said += text + "\n";
    return hit;
}
bool Ui::small(const std::string& id, Rect r, Icon icon, bool enabled, Color tint) {
    const bool hit = active(id, r, enabled);
    const float h = ease(id, hovered(id) && enabled ? 1.0f : 0.0f), dim = enabled ? 1 : 0.25f;
    if (h > 0) c.box(r, tint.fade(0.3f * h), 8);
    c.icon(icon, r.x + r.w / 2, r.y + r.h / 2, std::min(r.w, r.h) * 0.55f, mix(tint, look::yellow, h).fade(dim), 2);
    return hit;
}
bool Ui::toggle(const std::string& id, Rect r, bool on, bool enabled) {
    const bool hit = active(id, r, enabled);
    const float t = ease(id + "#on", on ? 1.0f : 0.0f), h = ease(id, hovered(id) && enabled ? 1.0f : 0.0f), dim = enabled ? 1 : 0.35f, radius = r.h / 2;
    c.box(r, mix(Color{0.1f, 0.1f, 0.25f, 0.9f}, Color{0.0f, 0.55f, 0.25f, 0.9f}, t).fade(dim), radius);
    c.frame(r, mix(mix(look::soft.fade(0.5f), look::bright, t), look::yellow, h).fade(dim), 1.5f, radius);
    const float d = r.h - 8;
    c.box({r.x + 4 + (r.w - d - 8) * t, r.y + 4, d, d}, mix(look::soft, look::white, t).fade(dim), d / 2);
    return hit;
}
int Ui::stepper(const std::string& id, Rect r, const std::string& value, bool enabled) {
    int step = 0;
    c.box(r, Color{0, 0.18f, 0.1f, 0.6f}, 8);
    c.frame(r, look::edge.fade(enabled ? 0.6f : 0.25f), 1, 8);
    if (small(id + "<", {r.x + 2, r.y, 34, r.h}, Icon::Left, enabled)) step = -1;
    if (small(id + ">", {r.x + r.w - 36, r.y, 34, r.h}, Icon::Right, enabled)) step = 1;
    c.text(value, {r.x + 38, r.y, r.w - 76, r.h}, 16, enabled ? look::yellow : look::soft, Align::Center, true, true);
    said += value + "\n";
    return step;
}
bool Ui::slider(const std::string& id, Rect r, float& v, int steps) {
    active(id, r);
    const float before = v, h = ease(id, hovered(id) || drag == id ? 1.0f : 0.0f);
    if (in.pressed && down == id) drag = id;
    if (drag == id && (in.held || in.pressed)) v = std::round(std::clamp((in.x - r.x) / r.w, 0.0f, 1.0f) * (float)steps) / (float)steps;
    if (by_keys && focus == id && in.key == Key::Ok) v = v >= 1 ? 0 : std::min(1.0f, (std::floor(v * (float)steps + 0.01f) + 1) / (float)steps);     // without a mouse: one step more
    const float y = r.y + r.h / 2;
    c.box({r.x, y - 4, r.w, 8}, Color{0, 0.2f, 0.1f, 0.9f}, 4);
    if (v > 0) c.box({r.x, y - 4, r.w * v, 8}, look::edge, 4);
    c.box({r.x + r.w * v - 9 - h, y - 9 - h, 18 + 2 * h, 18 + 2 * h}, mix(look::white, look::yellow, h), 10);
    return v != before;
}
bool Ui::field(const std::string& id, Rect r, std::string& text, const std::string& hint, bool secret) {
    active(id, r);
    const bool mine = focus == id && layer == (dialog ? 1 : 0);
    if (mine) {
        text += in.typed;
        if (in.erase) { while (!text.empty() && (text.back() & 0xc0) == 0x80) text.pop_back(); if (!text.empty()) text.pop_back(); }
        std::erase_if(text, [](char ch) { return (unsigned char)ch < 32; });
        if (text.size() > 200) text.resize(200);
    }
    const float h = ease(id, mine ? 1.0f : hovered(id) ? 0.5f : 0.0f);
    c.box(r, Color{0, 0.02f, 0.06f, 0.95f}, 8);
    c.frame(r, mix(look::edge.fade(0.6f), look::yellow, h), 1.5f, 8);
    std::string shown = text;
    if (secret) { shown.clear(); for (char ch : text) if ((ch & 0xc0) != 0x80) shown += "\u2022"; }
    c.text(shown.empty() && !mine ? hint : shown, {r.x + 14, r.y, r.w - 28, r.h}, 17, shown.empty() ? look::soft.fade(0.6f) : look::white, Align::Left, !shown.empty(), true);
    if (mine && std::fmod(time, 1.0f) < 0.6f) c.box({r.x + 16 + std::min(r.w - 34, c.text_width(shown, 17, true)), r.y + 10, 2, r.h - 20}, look::yellow);
    said += shown + "\n";
    return mine && in.key == Key::Ok;
}
Rect Ui::scroll(const std::string& id, Rect view, float content) {
    float& o = offsets[id];
    const float most = std::max(0.0f, content - view.h);
    if (view.has(in.x, in.y) && layer == (dialog ? 1 : 0)) o -= in.wheel * 60;
    o = std::clamp(o, 0.0f, most);
    const float shown = ease(id + "#at", o, 18);
    if (most > 0) {
        const float size = std::max(30.0f, view.h * view.h / content), at = view.y + (view.h - size) * shown / most;
        c.box({view.x + view.w + 6, at, 4, size}, look::edge.fade(0.7f), 2);
    }
    views[id] = view;
    clips.push_back(view);
    c.push(view);
    return {view.x, view.y - shown, view.w, content};
}
void Ui::unscroll(const std::string&) { c.pop(); if (!clips.empty()) clips.pop_back(); }
