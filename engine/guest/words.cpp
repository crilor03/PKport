#include "words.h"

#include "runtime.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
constexpr u32 kTexts = 0xb277d0, kTextsEnd = 0xb3d7d0;          // of all five languages, in the part of memory every level shares
// "=" and "]" are pictures in the game's lettering: R2, and in blue the right stick. A text only ever gets shorter.
#define GREY "\\c128:128:128:"
#define GREEN "\\c0:160:0:"
constexpr const char *kR2 = "\\c255:255:255:=", *kStick = "\\c128:255:255:]";
struct Change { const char *was, *now; };
const Change kChanges[] = {
    {GREY " R2 Button", " \\c255:255:255:="}, {GREY "R2\\c255:255:255: " GREY "Button", kR2}, {GREY "Right analog stick", kStick},
    {GREY "Touche R2", kR2}, {GREY "Joystick analogique droit", kStick},
    {GREY "BOT\xf3N R2", kR2}, {GREY "JOYSTICK  ANAL\xf3GICO DERECHO", kStick},
    {GREY "Tasto R2", kR2}, {GREY "Levetta analogica destra", kStick},
    {GREY "R2" GREEN "-" GREY "Taste", kR2}, {GREY "Rechter analog" GREEN "-" GREY "stick", kStick}};
// Start has no picture there: the name of the key takes its place.
const Change kStart[] = {{"Press Start button", "Press *"}, {"touche Start", "touche *"}, {"BOT\xf3N Start", "BOT\xf3N *"}, {"tasto START", "tasto *"}, {"Start-taste", "*-taste"}};
struct Text { u32 at; std::string was, now; };
std::vector<Text> g_texts;
bool g_pictures = false, g_told = false;
std::string g_start;

void put(u32 at, const std::string& s, size_t room) { memcpy(g_ram + at, s.data(), s.size()); memset(g_ram + at + s.size(), 0, room - s.size()); }
bool is(u32 at, const std::string& s) { return !memcmp(g_ram + at, s.c_str(), s.size() + 1); }
void find() {
    g_texts.clear();
    const auto add = [](const char* was, const std::string& now) {
        const u8 *from = g_ram + kTexts, *end = g_ram + kTextsEnd;
        const size_t n = strlen(was);
        for (const u8* p = from; (p = std::search(p, end, (const u8*)was, (const u8*)was + n)) != end; p++) {
            const u8 *first = p, *last = p;
            while (first > from && first[-1]) first--;
            while (last < end && *last) last++;
            const u32 at = (u32)(first - g_ram);
            auto t = std::find_if(g_texts.begin(), g_texts.end(), [at](const Text& x) { return x.at == at; });
            if (t == g_texts.end()) { const std::string s((const char*)first, (size_t)(last - first)); t = g_texts.insert(t, {at, s, s}); }
            if (size_t k = t->now.find(was); k != std::string::npos && t->now.size() - n + now.size() <= t->was.size()) t->now.replace(k, n, now);
        }
    };
    for (auto& c : kChanges) add(c.was, c.now);
    const bool plain = !g_start.empty() && std::all_of(g_start.begin(), g_start.end(), [](char c) { return isalnum((unsigned char)c) || c == ' '; });
    if (plain) for (auto& c : kStart) { std::string s = c.now; s.replace(s.find('*'), 1, g_start); add(c.was, s); }
}
void restore() { for (auto& t : g_texts) if (is(t.at, t.now)) put(t.at, t.was, t.was.size()); g_texts.clear(); }
}

void words_use(bool pictures, const std::string& start_key) {
    if (pictures == g_pictures && start_key == g_start) return;
    restore();
    g_pictures = pictures;
    g_start = start_key;
}
void words_vblank() {
    if (!g_pictures || kernel_vblanks() % 30) return;
    if (!g_texts.empty() && is(g_texts[0].at, g_texts[0].now)) return;
    find();                                     // not loaded yet, or loaded again
    for (auto& t : g_texts) put(t.at, t.now, t.was.size());
    if (!g_texts.empty() && !g_told) { g_told = true; printf("texts: %zu name the player's own buttons\n", g_texts.size()); }
}
