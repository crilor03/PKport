// Runs the original program from its entry point until a missing service or the
// time limit stops it. Buttons can be pressed on schedule to get past screens.
#include "camera.h"
#include "core.h"
#include "prompts.h"
#include "ra.h"
#include "skip.h"
#include "words.h"
#include "frontend.h"
#include "mod_layer.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

struct Press { u64 frame; u16 button; };
static std::vector<Press> g_presses;

static bool parse(const std::string& text) {    // "start@60,cross@200": held for six frames
    static const struct { const char* name; u16 bit; } names[] = {
        {"start", PadStart}, {"select", PadSelect}, {"cross", PadCross}, {"circle", PadCircle}, {"square", PadSquare},
        {"triangle", PadTriangle}, {"up", PadUp}, {"down", PadDown}, {"left", PadLeft}, {"right", PadRight}};
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find(',', at), text.size()), sign = text.find('@', at);
        if (sign == std::string::npos || sign > end) return false;
        std::string name = text.substr(at, sign - at);
        size_t before = g_presses.size();
        for (auto& n : names) if (name == n.name) g_presses.push_back({strtoull(&text[sign + 1], nullptr, 10), n.bit});
        if (g_presses.size() == before) return false;
        at = end + 1;
    }
    return true;
}

// "bot:seed" plays by itself: runs around, jumps, attacks, confirms messages. Same seed, same run.
struct Bot {
    u32 state = 1; u64 until = 0, from = 0; PadState now;
    u32 random(u32 n) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state % n; }
    void read(PadState& s) {
        u64 f = kernel_vblanks();
        if (f < 600) { if (f >= 60 && f % 60 < 6) s.buttons = PadStart; return; }
        if (f >= until) {
            now = {};
            until = f + 10 + random(70);
            float angle = (random(3) ? (float)random(120) - 60 : (float)random(360)) * 3.14159f / 180;  // mostly forward
            if (random(10)) { now.lx = (u8)(128 + 127 * std::sin(angle)); now.ly = (u8)(128 - 127 * std::cos(angle)); }
            if (!random(4)) now.rx = random(2) ? 0 : 255;
            static const u16 press[] = {PadCross, PadCross, PadCross, PadSquare, PadSquare, PadCircle, PadTriangle, PadR1, PadL1, PadR2, PadL2};
            for (u32 i = random(3); i; i--) now.buttons |= press[random(11)];
        }
        s = now;
        if (f % 24 < 10) s.buttons = 0;         // buttons are tapped, not held
    }
};
static Bot g_bot;

// Test aid: carries the hero to a place, as if the player had walked there. Everything after that
// (leaving the level, saving, loading the next one) is done by the game itself.
// The engine finds the sector of an object from its previous one, so a jump also needs the right sector:
// among those whose box holds the place, the one with the highest priority, then the smallest.
static u32 sector_at(u32 any, const float (&at)[3]) {
    u32 best = 0;
    float best_size = 0;
    for (u32 s = rd<u32>(rd<u32>(any + 0x1C) + 8); s; s = rd<u32>(s + 0x14)) {
        if (rd<u32>(s) != 4) continue;
        u32 data = rd<u32>(s + 4), flags = rd<u32>(data + 0x64);
        float size = 1;
        bool inside = !(flags & 1);
        for (u32 i = 0; i < 3; i++) {
            float lo = rd<float>(data + 0x48 + 4 * i), hi = rd<float>(data + 0x54 + 4 * i);
            inside = inside && lo <= at[i] && at[i] <= hi;
            size *= hi - lo;
        }
        if (!inside) continue;
        u32 now = flags >> 24 & 15, then = best ? rd<u32>(rd<u32>(best + 4) + 0x64) >> 24 & 15 : 0;
        if (!best || now > then || (now == then && size < best_size)) { best = s; best_size = size; }
    }
    return best;
}

static void move_to_sector(u32 info, u32 sector) {   // list node: object, next, previous, list; list: first, last, count
    u32 node = rd<u32>(info + 4), next = rd<u32>(node + 4), before = rd<u32>(node + 8), list = rd<u32>(node + 12);
    if (!sector || rd<u32>(info) == sector) return;
    wr<u32>(before ? before + 4 : list, next);
    wr<u32>(next ? next + 8 : list + 4, before);
    wr<u32>(list + 8, rd<u32>(list + 8) - 1);
    list = rd<u32>(sector + 4);
    before = rd<u32>(list + 4);
    wr<u32>(node + 4, 0); wr<u32>(node + 8, before); wr<u32>(node + 12, list);
    wr<u32>(before ? before + 4 : list, node);
    wr<u32>(list + 4, node);
    wr<u32>(list + 8, rd<u32>(list + 8) + 1);
    wr<u32>(info, sector);
}
constexpr u32 HERO = 0xCA4A98;
// Hero, companion and camera live in the part of memory common to all levels.
static void place_hero(float x, float y, float z) {
    for (u32 who : {HERO, 0xC96E70u, 0xB437D0u}) {
        u32 node = rd<u32>(rd<u32>(who + 4) + 12), dynamics = rd<u32>(who + 8), sector = rd<u32>(who + 0x20);
        const float to[3] = {x, y, z};
        if (who != 0xB437D0) move_to_sector(sector, sector_at(rd<u32>(sector), to));   // the camera finds its own
        for (u32 at : {rd<u32>(node + 0x20) + 0x40, rd<u32>(node + 0x24) + 0x40, dynamics + 0xCC, dynamics + 0x12C, dynamics + 0x2FC, dynamics + 0x35C, sector + 8}) {
            wr<float>(at, x); wr<float>(at + 4, y); wr<float>(at + 8, z);
        }
    }
}
// The same place for three pictures. If the engine had not switched the new sector on yet it switches the
// hero off and resets it. Then it is switched on again, carried back, and the jump is repeated.
static void place_hero_step(float x, float y, float z, bool& done) {
    static u32 was[2], step, tries;
    static float from[3];
    if (!kernel_waiting()) return;              // in the middle of a picture half the engine would see the old place
    u32 game = rd<u32>(HERO + 4), mind = rd<u32>(rd<u32>(rd<u32>(HERO + 12)) + 4), matrix = rd<u32>(rd<u32>(game + 12) + 0x20);
    if (step == 0) {
        was[0] = rd<u32>(mind + 8); was[1] = rd<u32>(mind + 12);
        if (tries == 0) for (u32 i = 0; i < 3; i++) from[i] = rd<float>(matrix + 0x40 + 4 * i);
    }
    u32 now = step++;
    if (now < 3) return place_hero(x, y, z);
    if (now == 3) {
        if (rd<u32>(game + 0x28) & 0x400) { step = tries = 0; done = true; return; }
        wr<u32>(game + 0x28, rd<u32>(game + 0x28) | 0x400);
        wr<u32>(mind + 8, was[0]); wr<u32>(mind + 12, was[1]);
        if (++tries == 20) { printf("the hero cannot be placed there\n"); step = tries = 0; done = true; }
    }
    else if (now < 7) place_hero(from[0], from[1], from[2]);
    else if (now > 20 + tries) step = 0;
}
// PK_TOUR=<file> plays through the maps in one run (see tests/playthrough.txt). Lines: map, frames since
// that map began to load, then "go x y z", "poke address value" or "tap button every". Each step runs once.
struct Step { std::string map; u64 at; std::string what; float x, y, z; u32 a, b; bool done; };
static std::vector<Step> g_tour;
static std::string g_map = "START";
static u64 g_map_since;
static int g_maps_seen;
static bool tour_load(const char* file) {
    FILE* f = fopen(file, "r");
    if (!f) return false;
    for (char line[200]; fgets(line, sizeof line, f);) {
        char map[32], what[32], rest[100] = "", button[32] = "";
        unsigned long long at;
        if (line[0] == '#' || sscanf(line, "%31s %llu %31s %99[^\n]", map, &at, what, rest) < 3) continue;
        Step s{map, at, what, 0, 0, 0, 0, 0, false};
        bool ok = s.what == "go" ? sscanf(rest, "%f %f %f", &s.x, &s.y, &s.z) == 3 : s.what == "poke" ? sscanf(rest, "%x %x", &s.a, &s.b) == 2
                : s.what == "tap" && sscanf(rest, "%31s %u", button, &s.b) == 2;
        if (s.what == "tap") s.a = !strcmp(button, "cross") ? PadCross : !strcmp(button, "start") ? PadStart : !strcmp(button, "up") ? PadUp : !strcmp(button, "down") ? PadDown : !strcmp(button, "triangle") ? PadTriangle : 0;
        if (!ok) { printf("cannot understand: %s", line); fclose(f); return false; }
        g_tour.push_back(s);
    }
    fclose(f);
    return true;
}
static void tour_text(const std::string& t) {
    size_t cut = t.find("load area : GAMEBIN\\");
    if (cut == std::string::npos) return;
    std::string name = t.substr(t.find_last_of('\\') + 1);
    while (!name.empty() && isspace((u8)name.back())) name.pop_back();
    for (char& ch : name) ch = (char)toupper((u8)ch);
    if (name == "FIX") return;
    g_map = name; g_map_since = kernel_vblanks();
    printf("tour: map %d %s at picture %llu, %u bytes of sound memory in use\n", ++g_maps_seen, name.c_str(), (unsigned long long)g_map_since, sound_memory_used());
    fflush(stdout);
    if (g_maps_seen > 1 && name == "MAP1") rt_stop("tour finished: back in the menu", g_maps_seen, 0);
}
static void tour_pad(PadState& s) {
    u64 t = kernel_vblanks() - g_map_since;
    for (auto& k : g_tour) if (k.what == "tap" && k.map == g_map && t >= k.at && (t - k.at) % k.b < 6) s.buttons |= (u16)k.a;
    if (skip_film_playing() && (g_map == "START" || g_map == "MAP1")) s.buttons = kernel_vblanks() % 90 < 70 ? PadCross : 0;           // films are stopped the player's way
}
// PK_ORBIT=<first picture>:<pictures>:<degrees> turns the camera's place round the hero in each of those pictures.
static struct { unsigned long long at, n; float step; } g_orbit;
static void orbit_picture(u64 now) {
    if (!g_orbit.n || now < g_orbit.at || now >= g_orbit.at + g_orbit.n) return;
    const u32 who = 0xB437D0, node = rd<u32>(rd<u32>(who + 4) + 12), dynamics = rd<u32>(who + 8), sector = rd<u32>(who + 0x20), hero = rd<u32>(rd<u32>(rd<u32>(HERO + 4) + 12) + 0x20) + 0x40;
    const u32 m = rd<u32>(node + 0x20) + 0x40;
    const float a = g_orbit.step / 57.29578f, x = rd<float>(m) - rd<float>(hero), y = rd<float>(m + 4) - rd<float>(hero + 4);
    const float nx = rd<float>(hero) + x * std::cos(a) - y * std::sin(a), ny = rd<float>(hero + 4) + x * std::sin(a) + y * std::cos(a), z = rd<float>(m + 8);
    for (u32 at : {rd<u32>(node + 0x20) + 0x40, rd<u32>(node + 0x24) + 0x40, dynamics + 0xCC, dynamics + 0x12C, dynamics + 0x2FC, dynamics + 0x35C, sector + 8}) { wr<float>(at, nx); wr<float>(at + 4, ny); wr<float>(at + 8, z); }
}
static void tour_picture() {
    u64 t = kernel_vblanks() - g_map_since;
    for (auto& k : g_tour) {
        if (k.map != g_map || k.done || t < k.at) continue;
        if (k.what == "go") place_hero_step(k.x, k.y, k.z, k.done);
        else if (k.what == "poke") { wr<u32>(k.a, k.b); k.done = true; }
    }
}


// PK_WATCH="2100:90bcdc" lists the code that touches that word during the 20 pictures from there on.
static struct { u64 at; u32 addr; u8* page; bool on, stepping; std::map<std::pair<u64, bool>, u32> hits; } g_watch;
static LONG CALLBACK watch_fault(EXCEPTION_POINTERS* e) {
    DWORD old;
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_watch.on) {
        u8* a = (u8*)e->ExceptionRecord->ExceptionInformation[1];
        if (a < g_watch.page || a >= g_watch.page + 4096) return EXCEPTION_CONTINUE_SEARCH;
        u32 guest = (u32)(a - g_ram);
        if (guest <= g_watch.addr + 3 && guest + 15 >= g_watch.addr) g_watch.hits[{e->ContextRecord->Rip - (u64)GetModuleHandleW(nullptr), e->ExceptionRecord->ExceptionInformation[0] == 1}]++;
        static int told = 0;
        if (guest <= g_watch.addr + 3 && guest + 15 >= g_watch.addr && e->ExceptionRecord->ExceptionInformation[0] == 1 && told++ < 3) {
            void* f[40]; const int n = RtlCaptureStackBackTrace(0, 40, f, nullptr);
            printf("written at %llu, picture %llu, stack", (unsigned long long)kernel_vblanks(), (unsigned long long)scene_shown());
            for (int i = 0; i < n; i++) printf(" %llx", (unsigned long long)((u8*)f[i] - (u8*)GetModuleHandleW(nullptr)));
            printf("\n");
        }
        VirtualProtect(g_watch.page, 4096, PAGE_READWRITE, &old);
        e->ContextRecord->EFlags |= 0x100;
        g_watch.stepping = true;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP && g_watch.stepping) {
        g_watch.stepping = false;
        if (g_watch.on) VirtualProtect(g_watch.page, 4096, PAGE_NOACCESS, &old);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void watch_picture(u64 n) {
    DWORD old;
    if (!g_watch.at) return;
    if (n == g_watch.at) {
        g_watch.page = (u8*)((u64)(g_ram + g_watch.addr) & ~4095ull);
        AddVectoredExceptionHandler(1, watch_fault);
        g_watch.on = true;
        VirtualProtect(g_watch.page, 4096, PAGE_NOACCESS, &old);
    }
    if (n == g_watch.at + 20) {
        g_watch.on = false;
        VirtualProtect(g_watch.page, 4096, PAGE_READWRITE, &old);
        for (auto& [k, count] : g_watch.hits) printf("watch: %s at %llx x%u\n", k.second ? "write" : "read ", (unsigned long long)k.first, count);
    }
}

int main(int argc, char** argv) {
    if (argc < 4) {
        puts("usage: boot_probe <game executable> <disc image> <memory card folder> [seconds] [button@frame,... or -] [first map]");
        return 1;
    }
    if (argc > 5 && std::string(argv[5]).starts_with("bot:")) {
        g_bot.state = 2463534242u + (u32)atoi(argv[5] + 4) * 7919u;
        pad_set_source([](PadState& s) { g_bot.read(s); }, [](u8, u8) {});
    } else if (argc > 5 && std::string(argv[5]) != "-") {
        if (!parse(argv[5])) { puts("cannot understand the button schedule"); return 1; }
        pad_set_source([](PadState& s) {
            for (auto& p : g_presses) if (kernel_vblanks() >= p.frame && kernel_vblanks() < p.frame + 6) s.buttons |= p.button;
        }, [](u8, u8) {});
    }
    if (const char* t = getenv("PK_TOUR")) {
        if (!tour_load(t)) { puts("cannot read the tour"); return 1; }
        services_on_text(tour_text);
        pad_set_source([](PadState& s) { tour_pad(s); }, [](u8, u8) {});
    }
    // PK_STICK=<first picture>:<pictures>:<x>:<y>:<left x>:<left y>:<buttons, hexadecimal> holds the sticks and buttons; the direction of the camera is printed around it.
    static struct { unsigned long long at, n; int x, y, lx, ly; unsigned b; } stick;
    if (const char* k = getenv("PK_STICK")) {
        if (sscanf(k, "%llu:%llu:%d:%d:%d:%d:%x", &stick.at, &stick.n, &stick.x, &stick.y, &stick.lx, &stick.ly, &stick.b) != 7) { puts("cannot understand PK_STICK"); return 1; }
        static bool bot = argc > 5 && std::string(argv[5]).starts_with("bot:");     // the automatic player until then
        pad_set_source([](PadState& s) {
            const u64 t = kernel_vblanks();
            if (bot && t < stick.at) return g_bot.read(s);
            for (auto& p : g_presses) if (t >= p.frame && t < p.frame + 6) s.buttons |= p.button;
            static struct { unsigned long long at, n, every, times; int x; } push;     // PK_PUSH=<first>:<fields>:<x>:<every>:<times>: pushes of the right stick beside it
            static const bool pushing = getenv("PK_PUSH") && sscanf(getenv("PK_PUSH"), "%llu:%llu:%d:%llu:%llu", &push.at, &push.n, &push.x, &push.every, &push.times) == 5;
            const bool pushed = pushing && t >= push.at && t < push.at + push.every * push.times && (t - push.at) % push.every < push.n;
            if (t >= stick.at && t < stick.at + stick.n) { s.rx = (u8)stick.x; s.ry = (u8)stick.y; s.lx = (u8)stick.lx; s.ly = (u8)stick.ly; s.buttons |= (u16)stick.b; if (pushed && push.x < 0) s.buttons |= (u16)-push.x; else if (pushed) s.rx = (u8)push.x; }
        }, [](u8, u8) {});
    }
    if (const char* m = getenv("PK_MODS")) mods_open(m, getenv("PK_DUMP") != nullptr);    // folder that holds mods and config
    if (!services_open_disc(argv[2])) { puts("cannot open disc image"); return 1; }
    if (!memcard_open_folder(argv[3])) { puts("cannot open memory card folder"); return 1; }
    if (!rt_load_game(argv[1], argc > 4 ? atoi(argv[4]) : 10)) return 1;
    if (argc > 6 && !rt_first_map(argv[6])) { puts("map name is too long"); return 1; }
    video_enable(getenv("PK_VIDEOS") != nullptr);
    if (const char* wav = getenv("PK_WAV")) {   // raw 48 kHz 16-bit stereo
        static FILE* f = fopen(wav, "wb");
        if (f) sound_set_output([](const s16* p, u32 n) { fwrite(p, 4, n, f); });
    }
    if (const char* speed = getenv("PK_SPEED")) kernel_set_speed(atof(speed));
    // PK_SHOTS="600,900" saves those frames as PNG files in the folder PK_SHOT_DIR.
    // PK_DUMP_RAM="600" writes the whole game memory at those frames.
    // PK_POKE="600:5b0ece=1,700:dee5f0=ff" changes 32-bit values (hexadecimal) at those frames.
    static auto list = [](const char* name) {
        std::vector<u64> v;
        if (const char* p = getenv(name)) while (*p) { char* e; v.push_back(strtoull(p, &e, 10)); if (e == p) break; p = *e ? e + 1 : e; }
        return v;
    };
    static std::vector<u64> shots = list("PK_SHOTS"), dumps = list("PK_DUMP_RAM"), traces = list("PK_TRACE");
    static std::string prefix = std::string(getenv("PK_SHOT_DIR") ? getenv("PK_SHOT_DIR") : "temp") + "/" + (argc > 6 ? argv[6] : "MAP1") + "_";
    struct Poke { u64 at; u32 addr, value; bool hold; };
    static std::vector<Poke> pokes;
    if (const char* p = getenv("PK_POKE")) while (*p) {
        Poke k{};
        int used = 0;
        unsigned long long at;
        if (sscanf(p, "%llu+:%x=%x%n", &at, &k.addr, &k.value, &used) == 3) k.hold = true;    // from there on, in every picture
        else if (sscanf(p, "%llu:%x=%x%n", &at, &k.addr, &k.value, &used) != 3) { puts("cannot understand PK_POKE"); return 1; }
        k.at = at;
        pokes.push_back(k);
        p += used;
        if (*p == ',') p++;
    }
    if (getenv("PK_STICKS")) {                              // the two sticks of the lettering in plain colours: red left, blue right
        std::vector<u32> px(1024 * 1024);
        const std::vector<PromptPlace> places = {{38, 2, 72, 34}, {187, 37, 221, 69}};
        for (int n = 0; n < 2; n++) for (u32 y = places[(size_t)n].y0 * 4; y < places[(size_t)n].y1 * 4; y++) for (u32 x = places[(size_t)n].x0 * 4; x < places[(size_t)n].x1 * 4; x++) px[y * 1024 + x] = n ? 0x80ff0000 : 0x800000ff;
        scene_prompts(1, places, std::move(px));
        scene_prompt_set(1);
    }
    if (const char* d = getenv("PK_DISTANCE")) world_distance((float)atof(d));
    if (const char* d = getenv("PK_COUNT")) scene_count(strtoull(d, nullptr, 16));       // a texture: says how much of it is drawn, and how many effects there are
    if (const char* b = getenv("PK_BUTTONS")) {             // 1 Xbox, 2 keyboard, 3 keyboard and mouse: the pictures the game shows, with the standard keys
        pk::Settings standard;
        standard.reset();
        PromptNames names;
        for (auto& i : pk::Settings::all()) {
            const std::string k = i.key, v = standard.get(k);
            if (k.starts_with("key_")) names.keys[k.substr(4)] = v;
            else if (k.starts_with("pad_")) names.pad[k.substr(4)] = v;
        }
        names.mouse[standard.get("mouse_left")] = 0; names.mouse[standard.get("mouse_middle")] = 1; names.mouse[standard.get("mouse_right")] = 2;
        prompts_make("assets/processed/launcher", names, false, "");
        scene_prompt_set((u32)atoi(b));
        words_use(true, *b == '1' ? "" : "Enter");
    }
    if (const char* w = getenv("PK_WORDS")) words_use(true, w);       // the texts with pictures of buttons; the name of the key that is Start
    if (getenv("PK_CAMERA") && !getenv("PK_CAMERA_FROM")) camera_enable(true);
    if (const char* o = getenv("PK_ORBIT")) sscanf(o, "%llu:%llu:%f", &g_orbit.at, &g_orbit.n, &g_orbit.step);
    if (const char* w = getenv("PK_WATCH")) { unsigned long long at = 0; sscanf(w, "%llu:%x", &at, &g_watch.addr); g_watch.at = at; }
    // PK_GO="1500:76.87:6.86:10.47" carries the hero to that place at that frame.
    struct Go { u64 at; float x, y, z; bool done; };
    static std::vector<Go> goes;
    if (const char* p = getenv("PK_GO")) while (*p) {
        Go g{};
        unsigned long long at;
        int used = 0;
        if (sscanf(p, "%llu:%f:%f:%f%n", &at, &g.x, &g.y, &g.z, &used) != 4) { puts("cannot understand PK_GO"); return 1; }
        g.at = at;
        goes.push_back(g);
        p += used;
        if (*p == ',') p++;
    }
        // PK_ASPECT=1.7778 draws a wider view, PK_BETWEEN=0,0.5 also saves each picture as it is at those moments
    // on the way from the one before (0 is the one before).
    static std::vector<float> between;
    if (const char* p = getenv("PK_BETWEEN")) while (*p) { char* e; between.push_back(strtof(p, &e)); if (e == p) break; p = *e ? e + 1 : e; }
    PictureOptions options;
    if (const char* f = getenv("PK_FILTER")) options.filter = *f == 's' ? TextureFilter::Sharp : *f == 'p' ? TextureFilter::Pixel : TextureFilter::Original;
    options.scale = getenv("PK_SCALE") ? (float)atof(getenv("PK_SCALE")) : 1;
    options.aspect = getenv("PK_ASPECT") ? (float)atof(getenv("PK_ASPECT")) : 4.0f / 3;
    options.rate = between.empty() ? 60.0f : 120.0f;
    if (!shots.empty() && !render_open(nullptr, 0, 0, options)) return 1;
    kernel_on_vblank([](u64 n) {
        words_vblank();
        if (!traces.empty() && n == traces[0]) scene_trace("temp/trace.txt");
        if (!traces.empty() && n == traces[0] + (traces.size() > 1 ? traces[1] : 4)) scene_trace(nullptr);
        static const bool counting = getenv("PK_COUNT");
        if (counting && n >= 1400 && n % 20 == 0) {
            u32 triangles = 0, effects = 0; float area = 0;
            scene_counted(triangles, area);
            for (u32 i = 0; i < 500; i++) { const u32 kind = rd<u32>(0x637320 + 0x90 * i); effects += kind && kind != 0x60000000; }
            printf("count at %llu: %u triangles, %.0f points, %u effects\n", (unsigned long long)n, triangles, area, effects);
        }
        static u64 shown = 0;
        if (n % 300 == 0 && !shots.empty()) {
            static auto last = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            static double v0, d0, i0;
            double v, d, i = kernel_idle_ms(), all = std::chrono::duration<double, std::milli>(now - last).count();
            gfx_load(v, d);
            printf("pace: %llu of 300 pictures, %.1f ms each; at work: game %.1f, vertices %.1f, drawing %.1f\n",
                   (unsigned long long)(scene_shown() - shown), all / 300, (all - i + i0) / 300, (v - v0) / 300, (d - d0) / 300);
            v0 = v; d0 = d; i0 = i;
            shown = scene_shown();
            last = now;
        }
        for (auto& k : pokes) if (k.hold && n > k.at) wr<u32>(k.addr, k.value); else if (k.at == n) { wr<u32>(k.addr, k.value); printf("poke %x = %x at %llu\n", k.addr, k.value, (unsigned long long)n); }
        for (auto& g : goes) if (n >= g.at && !g.done) place_hero_step(g.x, g.y, g.z, g.done);
        static struct { unsigned long long at, n; int fields; } hurry;      // PK_HURRY=<first>:<fields>:<fields for each picture>
        static const bool hurrying = getenv("PK_HURRY") && sscanf(getenv("PK_HURRY"), "%llu:%llu:%d", &hurry.at, &hurry.n, &hurry.fields) == 3;
        if (hurrying) kernel_hurry(n >= hurry.at && n < hurry.at + hurry.n ? hurry.fields : 0);
        static const u64 end = getenv("PK_END") ? strtoull(getenv("PK_END"), nullptr, 0) : 0;      // the last picture that matters
        if (end && n > end) rt_stop("time limit reached, as asked", (u32)n, 0);
        // PK_JUDGE=<folder>: the achievements of this computer, judged as in the game; what they say is printed.
        static pk::ra::Judge* judge = !getenv("PK_JUDGE") ? nullptr : new pk::ra::Judge(getenv("PK_JUDGE"), [](u32 a, u8* out, u32 k) -> u32 { if (a >= RAM_SIZE) return 0; k = std::min(k, RAM_SIZE - a); memcpy(out, g_ram + a, k); return k; },
            [](const pk::ra::Popup& p) { printf("popup: %s | %s, map %s, at %llu, %llu into it\n", p.title.c_str(), p.text.c_str(), g_map.c_str(), (unsigned long long)kernel_vblanks(), (unsigned long long)(kernel_vblanks() - g_map_since)); }, false);
        if (judge) judge->frame(false);
        static const bool tell_notes = getenv("PK_NOTES");      // what the players' notes on the memory say about progress
        if (tell_notes) {
            static const struct { u32 at; u8 bytes; const char* name; } list[] = {{0x7aa02b, 1, "clear"}, {0x7bd75d, 1, "clear2"}, {0xd02d8c, 4, "checkpoint"}, {0xd02d90, 4, "stars"}, {0xd02dc8, 1, "weapon"}, {0xd02e1c, 1, "card"},
                {0xd02e50, 4, "scientists"}, {0xd02e54, 4, "scientists2"}, {0xd02e58, 4, "data"}, {0xd02e5c, 4, "data2"}, {0xd02e88, 4, "inlevel"}, {0xd02ee4, 1, "upgrades"}, {0xd032d0, 4, "level"}, {0x360634, 1, "outfit"}, {0xd02d94, 4, "left"}, {0xcd3d7d, 1, "health"}};
            static u32 old[std::size(list)];
            for (size_t i = 0; i < std::size(list); i++) {
                const u32 v = list[i].bytes == 1 ? rd<u8>(list[i].at) : rd<u32>(list[i].at);
                if (v != old[i]) { printf("note %s %x -> %x at %llu, map %s, hud %d\n", list[i].name, old[i], v, (unsigned long long)n, g_map.c_str(), scene_playing()); old[i] = v; }
            }
        }
        static const bool tell_target = getenv("PK_TARGET");    // who is aimed at, and where he is seen from the camera: degrees to the right of the hero
        if (static u32 target = 0; tell_target && rd<u32>(0xCF17B4) != target) {
            target = rd<u32>(0xCF17B4);
            const auto place = [](u32 who) { return rd<u32>(rd<u32>(rd<u32>(who + 4) + 12) + 0x20) + 0x40; };
            const u32 e = target;
            if (e >= 0x100000 && e < RAM_SIZE - 64) {
                const u32 cam = place(0xB437D0), h = place(HERO), t = rd<u32>(e + 0x20) + 0x40;
                const float a = std::atan2(rd<float>(t + 4) - rd<float>(cam + 4), rd<float>(t) - rd<float>(cam)), b = std::atan2(rd<float>(h + 4) - rd<float>(cam + 4), rd<float>(h) - rd<float>(cam));
                printf("aimed at %x, %.1f degrees right of the hero, %.1f away, at %llu\n", target, -std::remainder(a - b, 6.2831853f) * 57.29578f, std::hypot(rd<float>(t) - rd<float>(h), rd<float>(t + 4) - rd<float>(h + 4)), (unsigned long long)n);
            } else printf("aimed at nobody (%x) at %llu\n", target, (unsigned long long)n);
        }
        static const bool tell_hud = getenv("PK_HUD");
        static bool hud = false, scene = false; 
        if (tell_hud && scene != skip_scene()) { scene = !scene; PadState s; pad_read(s); printf("scene %s at %llu, hud %d, buttons %x\n", scene ? "begins" : "ends", (unsigned long long)n, scene_playing(), s.buttons); }
        if (tell_hud) {                                     // the world goes on, nobody listens to the player, and it was not taken for a scene
            static u64 since = 0;
            u64 moved, heard, drawn;
            camera_ages(moved, heard, drawn);
            const bool odd = heard > 12 && drawn < 12 && !skip_scene() && !scene_asks();
            if (odd && !since) since = n;
            if (!odd && since) { if (n - since > 60) printf("nobody listens from %llu to %llu, map %s, camera moved %llu ago, hud %d\n", (unsigned long long)since, (unsigned long long)n, g_map.c_str(), (unsigned long long)moved, scene_playing()); since = 0; }
        }
        if (tell_hud && hud != scene_playing()) { hud = !hud; printf("hud %s at %llu, picture %llu\n", hud ? "on" : "off", (unsigned long long)n, (unsigned long long)scene_shown()); }
        static const u64 camera_from = getenv("PK_CAMERA_FROM") ? strtoull(getenv("PK_CAMERA_FROM"), nullptr, 0) : 0;     // switches it on there
        if (camera_from && n == camera_from) camera_enable(true);
        // PK_CAMERA="1500:60:2:0" turns the player's camera by so many degrees right and up in each of those pictures.
        static struct { unsigned long long at, n; float x, y; } turn;
        static const bool turning = getenv("PK_CAMERA") && sscanf(getenv("PK_CAMERA"), "%llu:%llu:%f:%f", &turn.at, &turn.n, &turn.x, &turn.y) == 4;
        if (turning && n >= turn.at && n < turn.at + turn.n) camera_turn(turn.x / 57.29578f, turn.y / 57.29578f);
        // PK_CHECK=<first picture>:<pictures>: moved back by a whole step, a picture must be the one before. Lists where
        // it is not, in blocks of 16 pixels.
        static struct { unsigned long long at, n; } look;
        static const bool looking = getenv("PK_CHECK") && sscanf(getenv("PK_CHECK"), "%llu:%llu", &look.at, &look.n) == 2;
        if (looking && n >= look.at && n < look.at + look.n) {
            static std::vector<u32> before, now, back;
            static u64 last = 0;
            u32 w = 0, h = 0;
            if (scene_shown() != last && scene_pixels(w, h, now)) {
                if (before.size() == now.size()) {
                    render_replay(0);
                    scene_pixels(w, h, back);
                    struct Block { float d; u32 x, y; };
                    std::vector<Block> worst;
                    for (u32 y = 0; y + 16 <= h; y += 16) for (u32 x = 0; x + 16 <= w; x += 16) {
                        u32 sum = 0;
                        for (u32 j = 0; j < 16; j++) for (u32 i = 0; i < 16; i++) for (int s = 0; s < 24; s += 8) sum += (u32)std::abs((int)(before[(y + j) * w + x + i] >> s & 255) - (int)(back[(y + j) * w + x + i] >> s & 255));
                        worst.push_back({sum / 768.0f, x, y});
                    }
                    std::sort(worst.begin(), worst.end(), [](const Block& a, const Block& b) { return a.d > b.d; });
                    printf("back %llu:", (unsigned long long)n);
                    for (int i = 0; i < 6; i++) printf(" %.0f@%u,%u", worst[(size_t)i].d, worst[(size_t)i].x, worst[(size_t)i].y);
                    printf("\n");
                    render_replay(1);
                }
                before = now;
                last = scene_shown();
            }
            scene_log_motions(true);
        }
        tour_picture();
        orbit_picture(n);
        static struct { unsigned long long at, n; } where;      // PK_WHERE=<first picture>:<pictures>: the same without a stick
        static const bool telling = getenv("PK_WHERE") && sscanf(getenv("PK_WHERE"), "%llu:%llu", &where.at, &where.n) == 2;
        if ((stick.n && n >= stick.at && n <= stick.at + stick.n && (n - stick.at) % 15 == 0) || (telling && n >= where.at && n <= where.at + where.n && (n - where.at) % 15 == 0)) {
            printf("%llu ", (unsigned long long)n);
            const u32 m = rd<u32>(rd<u32>(rd<u32>(0xB437D0u + 4) + 12) + 0x20) + 0x40;       // place of the camera, and of the hero
            const u32 h = rd<u32>(rd<u32>(rd<u32>(HERO + 4) + 12) + 0x20) + 0x40;
            const float x = rd<float>(m) - rd<float>(h), y = rd<float>(m + 4) - rd<float>(h + 4), z = rd<float>(m + 8) - rd<float>(h + 8);
            printf("camera: %.2f degrees around the hero, %.2f above, distance %.2f; hero at %.2f %.2f %.2f; looks %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f\n", atan2(y, x) * 57.29578, atan2(z, sqrt(x * x + y * y)) * 57.29578, sqrt(x * x + y * y + z * z), rd<float>(h), rd<float>(h + 4), rd<float>(h + 8),
                   rd<float>(m - 64), rd<float>(m - 60), rd<float>(m - 56), rd<float>(m - 48), rd<float>(m - 44), rd<float>(m - 40), rd<float>(m - 32), rd<float>(m - 28), rd<float>(m - 24));
        }
        watch_picture(n);
        for (u64 f : dumps) if (f == n) {
            FILE* o = fopen((prefix + std::to_string(n) + ".ram").c_str(), "wb");
            if (o) { fwrite(g_ram, 1, RAM_SIZE, o); fclose(o); printf("memory %llu written\n", (unsigned long long)n); }
        }
        for (u64 f : shots) if (f == n && !between.empty()) {
            gfx_finish();
            for (float t : between) {
                char name[40]; snprintf(name, sizeof name, "%llu_at%.2f.png", (unsigned long long)n, t);
                render_replay(t);
                scene_save((prefix + name).c_str());
            }
            render_replay(1);
        }
        for (u64 f : shots) if (f == n) printf("picture %llu %s\n", (unsigned long long)n, scene_save((prefix + std::to_string(n) + ".png").c_str()) ? "saved" : "NOT saved");
    });
    printf("translated entry points: %u, starting at 0x%x\n", g_dispatch_count, g_entry);
    fflush(stdout);
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        rt_stop("entry point returned", c.r[2].uw[0], 0);
    });
}
