// The game itself: window, keyboard, controllers and sound output (SDL3).
#include "frontend.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
SDL_Window* g_window;
SDL_AudioStream* g_audio;
SDL_Gamepad* g_pad;
struct Settings {
    int width = 1280, height = 720;
    float scale = 0, aspect = 0, rate = 0;       // 0 = automatic
    bool fullscreen = false, vsync = true, videos = true;
    float master = 1, music = 1, effects = 1, dead_zone = 0.15f;
    std::map<std::string, SDL_Scancode> keys = {
        {"up", SDL_SCANCODE_UP}, {"down", SDL_SCANCODE_DOWN}, {"left", SDL_SCANCODE_LEFT}, {"right", SDL_SCANCODE_RIGHT},
        {"cross", SDL_SCANCODE_SPACE}, {"square", SDL_SCANCODE_F}, {"circle", SDL_SCANCODE_E}, {"triangle", SDL_SCANCODE_Q},
        {"start", SDL_SCANCODE_RETURN}, {"select", SDL_SCANCODE_TAB}, {"l1", SDL_SCANCODE_1}, {"r1", SDL_SCANCODE_LSHIFT}, {"l2", SDL_SCANCODE_2},
        {"r2", SDL_SCANCODE_3}, {"l3", SDL_SCANCODE_Z}, {"r3", SDL_SCANCODE_X}, {"stick_up", SDL_SCANCODE_W}, {"stick_down", SDL_SCANCODE_S},
        {"stick_left", SDL_SCANCODE_A}, {"stick_right", SDL_SCANCODE_D}, {"look_up", SDL_SCANCODE_I}, {"look_down", SDL_SCANCODE_K},
        {"look_left", SDL_SCANCODE_J}, {"look_right", SDL_SCANCODE_L}};
} g_set;
const std::map<std::string, u16> kButtons = {
    {"up", PadUp}, {"down", PadDown}, {"left", PadLeft}, {"right", PadRight}, {"cross", PadCross}, {"square", PadSquare}, {"circle", PadCircle},
    {"triangle", PadTriangle}, {"start", PadStart}, {"select", PadSelect}, {"l1", PadL1}, {"r1", PadR1}, {"l2", PadL2}, {"r2", PadR2}, {"l3", PadL3}, {"r3", PadR3}};

// config/game.ini: "name = value" lines. Entries that are missing are added with their defaults, so the file
// always shows everything there is to change.
void load_settings(const fs::path& file) {
    std::ifstream in(file);
    std::string text;
    std::set<std::string> seen;
    auto ratio = [](const std::string& v) {
        float a = 0, b = 0;
        return sscanf(v.c_str(), "%f:%f", &a, &b) == 2 && a > 0 && b > 0 ? a / b : (float)atof(v.c_str());
    };
    for (std::string line; std::getline(in, line);) {
        text += line + "\n";
        line = line.substr(0, line.find('#'));
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) { size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); };
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        double n = atof(v.c_str());                 // "auto" counts as 0
        seen.insert(k);
        if (k == "render_scale") g_set.scale = n <= 0 ? 0 : std::clamp((float)n, 0.5f, 8.0f);
        else if (k == "aspect_ratio") g_set.aspect = ratio(v) <= 0 ? 0 : std::clamp(ratio(v), 1.3333f, 2.1333f);
        else if (k == "frame_rate") g_set.rate = n <= 0 ? 0 : std::clamp((float)n, 60.0f, 500.0f);
        else if (k == "vsync") g_set.vsync = n != 0;
        else if (k == "window_width") g_set.width = std::clamp((int)n, 320, 7680);
        else if (k == "window_height") g_set.height = std::clamp((int)n, 240, 4320);
        else if (k == "fullscreen") g_set.fullscreen = n != 0;
        else if (k == "videos") g_set.videos = n != 0;
        else if (k == "volume_master") g_set.master = std::clamp((float)n, 0.0f, 1.0f);
        else if (k == "volume_music") g_set.music = std::clamp((float)n, 0.0f, 1.0f);
        else if (k == "volume_effects") g_set.effects = std::clamp((float)n, 0.0f, 1.0f);
        else if (k == "stick_dead_zone") g_set.dead_zone = std::clamp((float)n, 0.0f, 0.9f);
        else if (k.starts_with("key_") && g_set.keys.count(k.substr(4))) {
            SDL_Scancode s = SDL_GetScancodeFromName(v.c_str());
            if (s != SDL_SCANCODE_UNKNOWN) g_set.keys[k.substr(4)] = s;
            else printf("settings: unknown key '%s' for %s\n", v.c_str(), k.c_str());
        } else printf("settings: unknown entry '%s'\n", k.c_str());
    }
    in.close();
    // Files from before there was a wide picture hold the old defaults: 1280x960 at twice the console's size.
    if (!seen.count("aspect_ratio") && g_set.width == 1280 && g_set.height == 960 && g_set.scale == 2) {
        g_set.height = 720; g_set.scale = 0;
        for (auto [from, to] : {std::pair<std::string, std::string>{"window_height = 960", "window_height = 720"}, {"render_scale = 2", "render_scale = auto"}})
            if (size_t at = text.find(from); at != std::string::npos) text.replace(at, from.size(), to);
    }
    std::string more;
    auto entry = [&](const std::string& k, const std::string& v, const char* help = "") { if (!seen.count(k)) more += (*help ? "# " + std::string(help) + "\n" : "") + k + " = " + v + "\n"; };
    entry("aspect_ratio", "auto", "auto follows the window; or 4:3, 16:9, 16:10, up to 32:15");
    entry("frame_rate", "auto", "auto follows the screen; or 60 (as on the console, least delay), 120, 144...");
    entry("vsync", "1");
    entry("render_scale", "auto", "auto matches the window; or 1 to 8 times the console's 640x448 (above the window's size it smooths edges)");
    entry("window_width", std::to_string(g_set.width)); entry("window_height", std::to_string(g_set.height));
    for (auto [k, v] : {std::pair{"fullscreen", "0"}, {"videos", "1"}, {"volume_master", "1"}, {"volume_music", "1"}, {"volume_effects", "1"}, {"stick_dead_zone", "0.15"}}) entry(k, v);
    for (auto& [k, s] : g_set.keys) entry("key_" + k, SDL_GetScancodeName(s));
    if (more.empty()) return;
    if (text.empty()) text = "# PK settings. Changes apply the next time the game starts.\n";
    std::ofstream(file) << text << more;
}
void read_input(PadState& s) {
    const bool* k = SDL_GetKeyboardState(nullptr);
    auto down = [&](const char* n) { return k[g_set.keys.at(n)]; };
    bool alt = SDL_GetModState() & SDL_KMOD_ALT;            // Alt+Enter changes the window, not the game
    for (auto& [n, bit] : kButtons) if (down(n.c_str()) && !(alt && bit == PadStart)) s.buttons |= bit;
    auto axis = [&](const char* less, const char* more, u8& v) { if (down(less) != down(more)) v = down(less) ? 0 : 255; };
    axis("stick_left", "stick_right", s.lx); axis("stick_up", "stick_down", s.ly);
    axis("look_left", "look_right", s.rx); axis("look_up", "look_down", s.ry);
    if (!g_pad) return;
    static const struct { SDL_GamepadButton from; u16 to; } map[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, PadCross}, {SDL_GAMEPAD_BUTTON_EAST, PadCircle}, {SDL_GAMEPAD_BUTTON_WEST, PadSquare}, {SDL_GAMEPAD_BUTTON_NORTH, PadTriangle},
        {SDL_GAMEPAD_BUTTON_BACK, PadSelect}, {SDL_GAMEPAD_BUTTON_START, PadStart}, {SDL_GAMEPAD_BUTTON_LEFT_STICK, PadL3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, PadR3},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PadL1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PadR1}, {SDL_GAMEPAD_BUTTON_DPAD_UP, PadUp}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PadDown},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PadLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PadRight}};
    for (auto& m : map) if (SDL_GetGamepadButton(g_pad, m.from)) s.buttons |= m.to;
    if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000) s.buttons |= PadL2;
    if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000) s.buttons |= PadR2;
    auto stick = [&](SDL_GamepadAxis ax, SDL_GamepadAxis ay, u8& x, u8& y) {
        float fx = SDL_GetGamepadAxis(g_pad, ax) / 32767.0f, fy = SDL_GetGamepadAxis(g_pad, ay) / 32767.0f;
        if (fx * fx + fy * fy < g_set.dead_zone * g_set.dead_zone) return;
        x = (u8)std::clamp(128 + fx * 127.5f, 0.0f, 255.0f); y = (u8)std::clamp(128 + fy * 127.5f, 0.0f, 255.0f);
    };
    stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, s.lx, s.ly);
    stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, s.rx, s.ry);
}
void rumble(u8 small_motor, u8 large_motor) {
    if (g_pad) SDL_RumbleGamepad(g_pad, (Uint16)(large_motor * 257), small_motor ? 0xffff : 0, 1000);
}

float screen_rate() {
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_window));
    return m && m->refresh_rate > 0 ? m->refresh_rate : 60;
}

void quit() {
    if (g_pad) SDL_RumbleGamepad(g_pad, 0, 0, 0);
    printf("closed by the player\n");
    sound_report();
    scene_report();
    fflush(stdout);
    SDL_HideWindow(g_window);
    _Exit(0);
}
void events(u64 pictures) {
    // One line every ten seconds: how many of the 599 possible pictures were really drawn.
    static u64 shown = 0;
    if (pictures % 600 == 0) {
        static double v0, d0, i0;
        double v, d, i = kernel_idle_ms();
        gfx_load(v, d);
        static u64 given = 0;
        printf("pace: %llu new pictures in the last 10 seconds of game time, %llu given to the screen; per picture: waiting %.1f ms, vertices %.1f, drawing %.1f\n",
               (unsigned long long)(scene_shown() - shown), (unsigned long long)(render_shown() - given), (i - i0) / 600, (v - v0) / 600, (d - d0) / 600);
        shown = scene_shown(); given = render_shown(); v0 = v; d0 = d; i0 = i;
        fflush(stdout);
    }
    for (SDL_Event e; SDL_PollEvent(&e);) switch (e.type) {
        case SDL_EVENT_QUIT: quit(); break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED: render_set_rate(screen_rate()); break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            printf("window: now %dx%d\n", e.window.data1, e.window.data2);
            gfx_submit([w = (u32)e.window.data1, h = (u32)e.window.data2] { render_resize(w, h); }); break;
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && (e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                g_set.fullscreen = !g_set.fullscreen;
                SDL_SetWindowFullscreen(g_window, g_set.fullscreen);
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!g_pad && (g_pad = SDL_OpenGamepad(e.gdevice.which))) printf("controller: %s\n", SDL_GetGamepadName(g_pad));
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (g_pad && SDL_GetGamepadID(g_pad) == e.gdevice.which) { SDL_CloseGamepad(g_pad); g_pad = nullptr; printf("controller removed\n"); }
            break;
    }
}
void output(const s16* pcm, u32 frames) {
    // The sound card's clock differs slightly from ours: steer towards 60 ms of queued sound.
    int queued = SDL_GetAudioStreamQueued(g_audio) / 4;
    if (queued > 48000 / 4) SDL_ClearAudioStream(g_audio);
    SDL_SetAudioStreamFrequencyRatio(g_audio, std::clamp(1 + (queued - 2880) / 480000.0f, 0.99f, 1.01f));
    SDL_PutAudioStreamData(g_audio, pcm, (int)frames * 4);
}
void failed(const char* text) {
    fflush(stdout);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PK", text, g_window);
}
} // namespace

int main(int argc, char** argv) {
    // The workspace is the first folder above the program that holds the extracted game files.
    fs::path root = argc > 1 && std::string(argv[1]) != "-" ? fs::path(argv[1]) : fs::absolute(fs::path(argv[0])).parent_path();
    const fs::path exe = "assets/extracted/files/SLUS_204.78", disc = "assets/extracted/disc/game.bin";
    while (!fs::exists(root / exe) && root.has_relative_path()) root = root.parent_path();
    if (!fs::exists(root / exe) || !fs::exists(root / disc)) { failed("The extracted game files were not found. See docs/BUILD_INSTRUCTIONS.md."); return 1; }
    fs::create_directories(root / "logs");
    fs::create_directories(root / "config");
    if (!freopen((root / "logs/game.log").string().c_str(), "w", stdout)) return 1;
    load_settings(root / "config/game.ini");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { failed(SDL_GetError()); return 1; }
    g_window = SDL_CreateWindow("PK: Out of the Shadows", g_set.width, g_set.height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (g_set.fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (!g_window) { failed(SDL_GetError()); return 1; }
    int w, h;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    void* handle = SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    render_set_rate(screen_rate());
    PictureOptions options{g_set.scale, g_set.aspect, g_set.rate > 0 ? g_set.rate : screen_rate(), g_set.vsync};
    printf("picture: window %dx%d, screen %.1f Hz, %.1f pictures per second wanted\n", w, h, screen_rate(), options.rate);
    if (!render_open(handle, (u32)w, (u32)h, options)) { failed("Direct3D 11 could not be started. See logs/game.log."); return 1; }

    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) && (g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr))) {
        SDL_ResumeAudioStreamDevice(g_audio);
        sound_set_output(output);
    } else printf("no sound device: %s\n", SDL_GetError());
    sound_set_volume(g_set.master, g_set.music, g_set.effects);

    video_enable(g_set.videos);
    pad_set_source(read_input, rumble);
    kernel_on_vblank(events);
    rt_on_stop([](const char* why) { failed((std::string("The game had to stop: ") + why + "\n\nDetails are in logs/game.log.").c_str()); });
    if (!services_open_disc((root / disc).string().c_str()) || !memcard_open_folder((root / "saves/memcard1").string().c_str()) ||
        !rt_load_game((root / exe).string().c_str(), 0)) { failed("The game files could not be opened. See logs/game.log."); return 1; }
    if (argc > 2) rt_first_map(argv[2]);        // development aid
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        rt_stop("the program ended", c.r[2].uw[0], 0);
    });
}
