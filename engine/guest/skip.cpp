// A scene is not cut off: the scripts behind it open doors, place enemies and mark things as seen. It runs to its end
// with the clock hurried on, out of sight and hearing, which takes a second or two.
#include "skip.h"

#include "camera.h"
#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>

namespace {
constexpr float kHold = 54, kForget = 12;       // fields until the ring is full, and until it is empty again
constexpr int kFields = 4;                      // for each picture of a hurried scene
constexpr u64 kLongest = 60 * 60 * 5;           // no scene lasts five minutes
std::atomic<float> g_progress{0};
std::atomic<bool> g_offer{false}, g_skipping{false}, g_takes{false}, g_done{false};
bool g_film = false, g_fresh = false;           // fresh: the button was up at some moment since this began
std::chrono::steady_clock::time_point g_began;
u64 g_since = 0, g_from = 0, g_touched = 0;
}

void skip_film(bool playing) { g_film = playing; g_done = false; g_fresh = false; g_since = kernel_vblanks(); g_progress = 0; }
bool skip_film_wanted() { return g_done; }
bool skip_film_playing() { return g_film; }
bool skip_takes_cross() { return g_takes; }
SkipView skip_view() { return {g_progress, g_offer, g_skipping}; }

void skip_vblank() {
    const u64 now = kernel_vblanks();
    const u16 buttons = pad_held();
    const bool held = buttons & PadCross, scene = camera_scene() && !scene_asks();      // the results of a level wait for a button
    if (!held) { g_fresh = true; g_takes = false; }
    if (g_skipping) {
        if (scene && now - g_from < kLongest) return;
        g_skipping = false;
        g_progress = 0;
        kernel_hurry(0);
        printf("scene: skipped by the player, %.1f seconds in %.1f\n", (double)(now - g_from) / 59.94, std::chrono::duration<double>(std::chrono::steady_clock::now() - g_began).count());
    }
    static bool was = false;
    if (scene != was) { was = scene; g_since = now; if (!g_film) g_fresh = false; }
    const bool can = g_film || (scene && now - g_since > 20);
    if (buttons) g_touched = now;
    g_offer = can && g_touched > g_since && now - g_touched < 180;
    g_progress = std::clamp(g_progress + (can && held && g_fresh && !g_done ? 1 / kHold : -1 / kForget), 0.0f, 1.0f);
    if (g_progress < 1) return;
    g_takes = true;
    if (g_film) { g_done = true; return; }
    g_skipping = true;
    g_from = now;
    g_began = std::chrono::steady_clock::now();
    kernel_hurry(kFields);
}
