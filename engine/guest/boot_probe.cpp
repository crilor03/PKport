// Runs the original program from its entry point until a missing service or the
// time limit stops it. Buttons can be pressed on schedule to get past screens.
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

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

int main(int argc, char** argv) {
    if (argc < 4) {
        puts("usage: boot_probe <game executable> <disc image> <memory card folder> [seconds] [button@frame,... or -] [first map]");
        return 1;
    }
    if (argc > 5 && std::string(argv[5]) != "-") {
        if (!parse(argv[5])) { puts("cannot understand the button schedule"); return 1; }
        pad_set_source([](PadState& s) {
            for (auto& p : g_presses) if (kernel_vblanks() >= p.frame && kernel_vblanks() < p.frame + 6) s.buttons |= p.button;
        }, [](u8, u8) {});
    }
    if (!services_open_disc(argv[2])) { puts("cannot open disc image"); return 1; }
    if (!memcard_open_folder(argv[3])) { puts("cannot open memory card folder"); return 1; }
    if (!rt_load_game(argv[1], argc > 4 ? atoi(argv[4]) : 10)) return 1;
    if (argc > 6) {                             // the game's own list of maps to start with
        std::string map = std::string("GAME:") + argv[6];
        if (map.size() > 29) { puts("map name is too long"); return 1; }
        memset(g_ram + 0x3324c0, 0, 30);
        memcpy(g_ram + 0x3324c0, map.data(), map.size());
    }
    video_enable(getenv("PK_VIDEOS") != nullptr);
    if (const char* wav = getenv("PK_WAV")) {   // raw 48 kHz 16-bit stereo
        static FILE* f = fopen(wav, "wb");
        if (f) sound_set_output([](const s16* p, u32 n) { fwrite(p, 4, n, f); });
    }
    if (const char* speed = getenv("PK_SPEED")) kernel_set_speed(atof(speed));
    // PK_SHOTS="600,900" saves those frames as PNG files in the folder PK_SHOT_DIR.
    if (const char* shots = getenv("PK_SHOTS")) {
        if (!render_open(nullptr, 0, 0, 1)) return 1;
        static std::vector<u64> frames;
        static std::string prefix = std::string(getenv("PK_SHOT_DIR") ? getenv("PK_SHOT_DIR") : "temp") + "/" + (argc > 6 ? argv[6] : "MAP1") + "_";
        for (const char* p = shots; *p;) { char* e; frames.push_back(strtoull(p, &e, 10)); p = *e ? e + 1 : e; }
        kernel_on_vblank([](u64 n) {
            static const u64 trace = getenv("PK_TRACE") ? strtoull(getenv("PK_TRACE"), nullptr, 10) : 0;
            if (trace && n == trace) scene_trace("temp/trace.txt");
            if (trace && n == trace + 4) scene_trace(nullptr);
            for (u64 f : frames) if (f == n) printf("picture %llu %s\n", (unsigned long long)n, scene_save((prefix + std::to_string(n) + ".png").c_str()) ? "saved" : "NOT saved");
        });
    }
    printf("translated entry points: %u, starting at 0x%x\n", g_dispatch_count, g_entry);
    fflush(stdout);
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        rt_stop("entry point returned", c.r[2].uw[0], 0);
    });
}
