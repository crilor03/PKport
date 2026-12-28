// The game itself: window, keyboard, controllers and sound output (SDL3).
#include "camera.h"
#include "core.h"
#include "frontend.h"
#include "mod_layer.h"
#include "mouse.h"
#include "pictures.h"
#include "popups.h"
#include "prompts.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"
#include "skip.h"
#include "words.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
SDL_Window* g_window;
SDL_AudioStream* g_audio;
SDL_Gamepad* g_pad;
pk::Settings g_set;
fs::path g_root;
pk::ra::Session* g_achievements;
pk::ra::Judge* g_judge;
std::map<std::string, SDL_Scancode> g_keys;      // console button or direction -> key
struct PadInput { SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID; SDL_GamepadAxis trigger = SDL_GAMEPAD_AXIS_INVALID; };
std::map<std::string, PadInput> g_pad_map;
float g_dead_zone = 0.15f;
bool g_rumble = true, g_fullscreen = false;
MouseAim g_aim;
bool g_mouse = true, g_captured = false, g_aiming = false;
float g_mouse_x = 0.08f, g_mouse_y = 0.08f;       // degrees for a dot
u16 g_mouse_buttons[3];                         // left, middle, right
std::string g_prompts = "auto";
Prompts g_shown_buttons = Prompts::Console;
bool g_by_pad = false;                          // what the player used last
bool g_quit = false;
const std::map<std::string, u16> kButtons = {
    {"up", PadUp}, {"down", PadDown}, {"left", PadLeft}, {"right", PadRight}, {"cross", PadCross}, {"square", PadSquare}, {"circle", PadCircle},
    {"triangle", PadTriangle}, {"start", PadStart}, {"select", PadSelect}, {"l1", PadL1}, {"r1", PadR1}, {"l2", PadL2}, {"r2", PadR2}, {"l3", PadL3}, {"r3", PadR3}};

float limited(const char* key, float low, float high) { return std::clamp((float)g_set.number(key), low, high); }

void read_settings() {
    const fs::path file = g_root / "config/game.ini";
    g_set.load(file);
    for (auto& p : g_set.problems) printf("settings: %s\n", p.c_str());
    g_set.save(file);                               // so that the file always shows everything there is to change
    pk::Settings standard;
    standard.reset();
    for (auto& i : pk::Settings::all()) {
        std::string k = i.key;
        if (k.starts_with("key_")) {
            SDL_Scancode c = SDL_GetScancodeFromName(g_set.get(k).c_str());
            if (c == SDL_SCANCODE_UNKNOWN) { printf("settings: unknown key '%s' for %s\n", g_set.get(k).c_str(), k.c_str()); c = SDL_GetScancodeFromName(standard.get(k).c_str()); }
            g_keys[k.substr(4)] = c;
        } else if (k.starts_with("pad_")) {
            PadInput in{SDL_GetGamepadButtonFromString(g_set.get(k).c_str()), SDL_GetGamepadAxisFromString(g_set.get(k).c_str())};
            if (in.button == SDL_GAMEPAD_BUTTON_INVALID && in.trigger == SDL_GAMEPAD_AXIS_INVALID) {
                printf("settings: unknown controller button '%s' for %s\n", g_set.get(k).c_str(), k.c_str());
                in = {SDL_GetGamepadButtonFromString(standard.get(k).c_str()), SDL_GetGamepadAxisFromString(standard.get(k).c_str())};
            }
            g_pad_map[k.substr(4)] = in;
        }
    }
    g_dead_zone = limited("stick_dead_zone", 0, 0.9f);
    g_rumble = g_set.on("rumble");
    g_mouse = g_set.on("mouse");
    g_mouse_x = 0.08f * limited("mouse_speed", 0.1f, 3);
    g_mouse_y = g_set.on("mouse_invert") ? -g_mouse_x : g_mouse_x;
    int n = 0;
    for (const char* b : {"mouse_left", "mouse_middle", "mouse_right"}) { auto it = kButtons.find(g_set.get(b)); g_mouse_buttons[n++] = it == kButtons.end() ? 0 : it->second; }
    g_fullscreen = g_set.on("fullscreen");
    camera_enable(g_set.get("camera") == "free");
    camera_options(limited("camera_speed", 0.1f, 3), g_set.on("camera_invert"));
    g_prompts = g_set.get("button_prompts");
}
std::string key_name(const char* button) { const std::string n = SDL_GetScancodeName(g_keys.at(button)); return n == "Return" ? "Enter" : n; }
// The buttons shown in the game are those of what the player is using, from the next picture on.
void show_buttons() {
    Prompts p = g_by_pad ? Prompts::Xbox : g_captured ? Prompts::Mouse : Prompts::Keyboard;
    if (g_by_pad && g_pad) {
        const SDL_GamepadType t = SDL_GetGamepadType(g_pad);
        if (t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5) p = Prompts::Console;     // the original ones are right
    }
    if (g_prompts == "xbox") p = Prompts::Xbox;
    else if (g_prompts == "keyboard") p = g_captured ? Prompts::Mouse : Prompts::Keyboard;
    else if (g_prompts == "console") p = Prompts::Console;
    static Prompts now = Prompts::Console;
    if (p != now) { now = p; printf("buttons: %s\n", p == Prompts::Xbox ? "Xbox controller" : p == Prompts::Keyboard ? "keyboard" : p == Prompts::Mouse ? "keyboard and mouse" : "as on the console"); }
    g_shown_buttons = p;
    words_use(p != Prompts::Console, p == Prompts::Keyboard || p == Prompts::Mouse ? key_name("start") : "");
    scene_prompt_set((u32)p);
}
void using_pad(bool pad) { if (pad != g_by_pad) { g_by_pad = pad; show_buttons(); } }
void make_buttons() {
    PromptNames n;
    pk::Settings standard;
    standard.reset();
    for (auto& [k, code] : g_keys) n.keys[k] = SDL_GetScancodeName(code);
    for (auto& [k, in] : g_pad_map) { const char* s = in.button != SDL_GAMEPAD_BUTTON_INVALID ? SDL_GetGamepadStringForButton(in.button) : SDL_GetGamepadStringForAxis(in.trigger); n.pad[k] = s ? s : standard.get("pad_" + k); }
    for (auto& [k, bit] : kButtons) for (int i : {1, 2, 0}) if (g_mouse && g_mouse_buttons[i] == bit) n.mouse[k] = i;
    const char* folder = getenv("PK_PROMPTS");      // tests: the pictures as files
    prompts_make(g_root / "assets/processed/launcher", n, pk::italian(g_set.get("language")), folder ? folder : "");
    show_buttons();
}
u64 g_test_start = 0, g_test_hold = 0, g_test_lock = 0;
int g_test_swipe = 0, g_test_swiping = 0;
void read_input(PadState& s) {
    if (kernel_vblanks() < g_test_start) s.buttons |= PadStart;
    if (kernel_vblanks() < g_test_hold) s.buttons |= PadCross;
    if (kernel_vblanks() < g_test_lock) s.buttons |= PadR2;
    const bool* k = SDL_GetKeyboardState(nullptr);
    auto down = [&](const char* n) { return k[g_keys.at(n)]; };
    bool alt = SDL_GetModState() & SDL_KMOD_ALT;            // Alt+Enter changes the window, not the game
    for (auto& [n, bit] : kButtons) if (down(n.c_str()) && !(alt && bit == PadStart)) s.buttons |= bit;
    auto axis = [&](const char* less, const char* more, u8& v) { if (down(less) != down(more)) v = down(less) ? 0 : 255; };
    axis("stick_left", "stick_right", s.lx); axis("stick_up", "stick_down", s.ly);
    axis("look_left", "look_right", s.rx); axis("look_up", "look_down", s.ry);
    if (g_captured) {
        const SDL_MouseButtonFlags m = SDL_GetMouseState(nullptr, nullptr);
        for (int i = 0; i < 3; i++) if (m & SDL_BUTTON_MASK(i + 1)) s.buttons |= g_mouse_buttons[i];
        const bool looks = s.buttons & PadR1, holds = !looks && s.buttons & PadR2;
        static bool held = false;
        g_aiming = looks || holds;
        if (g_aiming) { u8 x, y; if (looks) g_aim.pay(x, y); else g_aim.flick(x, y, !held); if (x != 128) s.rx = x; if (y != 128) s.ry = y; }
        else g_aim.forget();
        held = holds;
        static const bool tell = getenv("PK_TEST_USE");
        static u8 last = 128;
        if (tell && holds && s.rx != last && s.rx != 128) printf("next target to the %s at %llu\n", s.rx > 128 ? "right" : "left", (unsigned long long)kernel_vblanks());
        last = s.rx;
    }
    if (!g_pad) return;
    for (auto& [n, bit] : kButtons) {
        const PadInput& in = g_pad_map.at(n);
        if (in.button != SDL_GAMEPAD_BUTTON_INVALID ? SDL_GetGamepadButton(g_pad, in.button) : SDL_GetGamepadAxis(g_pad, in.trigger) > 8000) s.buttons |= bit;
    }
    auto stick = [&](SDL_GamepadAxis ax, SDL_GamepadAxis ay, u8& x, u8& y) {
        float fx = SDL_GetGamepadAxis(g_pad, ax) / 32767.0f, fy = SDL_GetGamepadAxis(g_pad, ay) / 32767.0f;
        if (fx * fx + fy * fy < g_dead_zone * g_dead_zone) return;
        x = (u8)std::clamp(128 + fx * 127.5f, 0.0f, 255.0f); y = (u8)std::clamp(128 + fy * 127.5f, 0.0f, 255.0f);
    };
    stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, s.lx, s.ly);
    stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, s.rx, s.ry);
}
void rumble(u8 small_motor, u8 large_motor) {
    if (g_pad && g_rumble) SDL_RumbleGamepad(g_pad, (Uint16)(large_motor * 257), small_motor ? 0xffff : 0, 1000);
}

void capture(bool on) {
    if (on == g_captured) return;
    g_captured = on;
    show_buttons();
    g_aim.forget();
    SDL_SetWindowRelativeMouseMode(g_window, on);
}
bool wanted_pad(SDL_JoystickID id) {            // the chosen one, or any
    const char* n = SDL_GetGamepadNameForID(id);
    return g_set.get("controller") == "auto" || (n && g_set.get("controller") == n);
}
void open_pad(SDL_JoystickID id) {
    if ((g_pad = SDL_OpenGamepad(id))) { printf("controller: %s\n", SDL_GetGamepadName(g_pad)); g_by_pad = true; show_buttons(); }
}

float screen_rate() {
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_window));
    return m && m->refresh_rate > 0 ? m->refresh_rate : 60;
}

void quit() {
    // A save on its way to the disk is finished first, for at most three seconds.
    static u64 asked = SDL_GetTicks();
    g_quit = true;
    if (memcard_writing() && SDL_GetTicks() - asked < 3000) return;
    if (g_pad) SDL_RumbleGamepad(g_pad, 0, 0, 0);
    printf("closed by the player\n");
    SDL_HideWindow(g_window);
    if (g_judge) g_judge->finish();
    if (g_achievements) g_achievements->finish(4);
    mods_report();
    pk::write_status(g_root, {"closed", "", ""});
    sound_report();
    scene_report();
    fflush(stdout);
    _Exit(0);
}
// Tests: PK_TEST_USE="600:key,900:pad,950:start" acts as if that had just been used, or presses Start, or holds the console's cross ("300:hold=40" fields);
// "esc", "bar" and "click" send the window that key or the left mouse button; "lock=100" holds R2, "move=-8" moves the mouse by so many dots in each
// of 25 fields. PK_PHOTOS="620,920" saves the window (PK_PHOTO_DIR).
void test_event(char what) {
    SDL_Event e{};
    if (what == 'c') { e.type = SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button = SDL_BUTTON_LEFT; }
    else if (what == 'm') { e.type = SDL_EVENT_MOUSE_MOTION; e.motion.xrel = (float)g_test_swipe; }
    else { e.type = SDL_EVENT_KEY_DOWN; e.key.key = what == 'e' ? SDLK_ESCAPE : SDLK_SPACE; }
    SDL_PushEvent(&e);
}
void test_aids(u64 pictures) {
    static const char *use = getenv("PK_TEST_USE"), *photos = getenv("PK_PHOTOS"), *folder = getenv("PK_PHOTO_DIR");
    for (const char* p = use; p && *p;) {
        char* e;
        if (strtoull(p, &e, 10) == pictures && *e == ':') { if (e[1] == 's') g_test_start = pictures + 6; else if (e[1] == 'h') g_test_hold = pictures + (e[5] == '=' ? strtoull(e + 6, nullptr, 10) : 90); else if (e[1] == 'l') g_test_lock = pictures + strtoull(e + 6, nullptr, 10); else if (e[1] == 'm') { g_test_swipe = atoi(e + 6); g_test_swiping = 25; } else if (strchr("ebc", e[1])) test_event(e[1]); else using_pad(e[1] == 'p'); }
        p = strchr(p, ',');
        if (p) p++;
    }
    if (g_test_swiping > 0) { g_test_swiping--; test_event('m'); }
    for (const char* p = folder ? photos : nullptr; p && *p;) {
        char* e;
        if (strtoull(p, &e, 10) == pictures) render_photograph((std::string(folder) + "/" + std::to_string(pictures) + ".png").c_str());
        if (e == p) break;
        p = *e ? e + 1 : e;
    }
}
void events(u64 pictures) {
    if (g_quit) quit();
    test_aids(pictures);
    static bool told = false;                       // the launcher waits for the first picture
    if (!told && render_shown() > 0) { told = true; pk::write_status(g_root, {"running", "", ""}); }
    if (g_achievements) g_achievements->frame();
    if (g_judge) g_judge->frame(g_achievements && g_achievements->active());
    prompts_skip_sign(g_shown_buttons);
    words_vblank();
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
        case SDL_EVENT_WINDOW_FOCUS_LOST: capture(false); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: if (g_mouse && e.button.button == SDL_BUTTON_LEFT) capture(true); if (e.button.button == SDL_BUTTON_LEFT) skip_film_press(); using_pad(false); break;
        case SDL_EVENT_MOUSE_MOTION:
            if (!g_captured) break;
            if (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) > 2) using_pad(false);
            if (camera_enabled() && !g_aiming) camera_turn(e.motion.xrel * g_mouse_x * 0.0275f, -e.motion.yrel * g_mouse_y * 0.0275f);
            else g_aim.moved(e.motion.xrel * g_mouse_x, e.motion.yrel * g_mouse_y);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: if (g_pad && SDL_GetGamepadID(g_pad) == e.gbutton.which) using_pad(true); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: if (g_pad && SDL_GetGamepadID(g_pad) == e.gaxis.which && std::abs((int)e.gaxis.value) > 12000) using_pad(true); break;
        case SDL_EVENT_KEY_DOWN:
            using_pad(false);
            if (e.key.key == SDLK_ESCAPE) capture(false);
            if (!e.key.repeat && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_SPACE)) skip_film_press();
            if (!e.key.repeat && (e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                g_fullscreen = !g_fullscreen;
                SDL_SetWindowFullscreen(g_window, g_fullscreen);
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!g_pad) { if (wanted_pad(e.gdevice.which)) open_pad(e.gdevice.which); else printf("controller: %s is not the chosen one\n", SDL_GetGamepadNameForID(e.gdevice.which)); }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (g_pad && SDL_GetGamepadID(g_pad) == e.gdevice.which) { SDL_CloseGamepad(g_pad); g_pad = nullptr; printf("controller removed\n"); using_pad(false); }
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

int main(int, char**) {
    const std::vector<std::string> args = pk::arguments();
    const size_t argc = args.size();
    if (argc > 5 && args[2] == "--picture") return make_picture(pk::path_of(args[1]), args[3], strtoull(args[4].c_str(), nullptr, 10), pk::path_of(args[5]));
    const bool given = argc > 1 && args[1] != "-";
    g_root = given ? pk::path_of(args[1]) : pk::find_root(pk::program_file());
    const fs::path exe = "assets/extracted/files/SLUS_204.78", disc = "assets/extracted/disc/game.bin";
    std::error_code e;
    fs::create_directories(g_root / "logs", e);
    if (!_wfreopen((g_root / "logs/game.log").c_str(), L"w", stdout)) return 1;
    auto refuse = [](const char* text) { printf("%s\n", text); pk::write_status(g_root, {"error", text, ""}); failed(text); return 1; };
    if (!fs::exists(g_root / exe, e) || !fs::exists(g_root / disc, e)) return refuse("The game data was not found. Install it from the launcher.");
    pk::write_status(g_root, {"starting", "", ""});
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return refuse(SDL_GetError());
    read_settings();

    int screens = 0;
    SDL_DisplayID* list = SDL_GetDisplays(&screens), screen = SDL_GetPrimaryDisplay();
    if (int m = (int)g_set.number("monitor"); list && m > 0 && m <= screens) screen = list[m - 1];
    SDL_free(list);
    SDL_PropertiesID w = SDL_CreateProperties();
    SDL_SetStringProperty(w, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "PK: Out of the Shadows");
    SDL_SetNumberProperty(w, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(screen));
    SDL_SetNumberProperty(w, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(screen));
    SDL_SetNumberProperty(w, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, (int)limited("window_width", 320, 7680));
    SDL_SetNumberProperty(w, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, (int)limited("window_height", 240, 4320));
    SDL_SetNumberProperty(w, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (g_fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    g_window = SDL_CreateWindowWithProperties(w);
    SDL_DestroyProperties(w);
    if (!g_window) return refuse(SDL_GetError());
    int width, height;
    SDL_GetWindowSizeInPixels(g_window, &width, &height);
    void* handle = SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    render_set_rate(screen_rate());
    PictureOptions options;
    options.scale = g_set.number("render_scale") <= 0 ? 0 : limited("render_scale", 0.5f, 8);
    options.aspect = pk::aspect_of(g_set.get("aspect_ratio"));
    options.rate = g_set.number("frame_rate") <= 0 ? screen_rate() : limited("frame_rate", 60, 1000);
    options.vsync = g_set.on("vsync");
    options.blend_lines = g_set.on("tv_softness");
    options.filter = g_set.get("texture_filter") == "sharp" ? TextureFilter::Sharp : g_set.get("texture_filter") == "pixel" ? TextureFilter::Pixel : TextureFilter::Original;
    printf("picture: window %dx%d, screen %.1f Hz, %.1f pictures per second wanted%s\n", width, height, screen_rate(), options.rate, options.blend_lines ? ", lines mixed" : "");
    if (!render_open(handle, (u32)width, (u32)height, options)) return refuse("Direct3D 11 could not be started. See logs/game.log.");
    scene_sharp_signs(g_set.on("sharp_signs"));
    world_distance(g_set.number("view_distance") <= 0 ? 0 : limited("view_distance", 1, 100));
    printf("picture: things move up to %s, signs %s\n", g_set.number("view_distance") <= 0 ? "any distance" : (g_set.get("view_distance") + " times the console's distance").c_str(), g_set.on("sharp_signs") ? "with clean edges" : "as on the console");

    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioDeviceID device = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
        int n = 0;
        SDL_AudioDeviceID* devices = SDL_GetAudioPlaybackDevices(&n);
        for (int i = 0; i < n; i++) if (const char* t = SDL_GetAudioDeviceName(devices[i]); t && g_set.get("audio_device") == t) device = devices[i];
        SDL_free(devices);
        printf("sound: device %s\n", device == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK ? "chosen by Windows" : g_set.get("audio_device").c_str());
        g_audio = SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr);
    }
    if (g_audio) {
        SDL_ResumeAudioStreamDevice(g_audio);
        sound_set_output(output);
    } else printf("no sound device: %s\n", SDL_GetError());
    sound_set_volume(limited("volume_master", 0, 1), limited("volume_music", 0, 1), limited("volume_effects", 0, 1));

    video_enable(g_set.on("videos"));
    pad_set_source(read_input, rumble);
    kernel_on_vblank(events);
    services_on_text([](const std::string& t) {
        if (t.find("load area : GAMEBIN\\") == std::string::npos) return;
        std::string map = t.substr(t.find_last_of('\\') + 1);
        while (!map.empty() && isspace((unsigned char)map.back())) map.pop_back();
        if (map != "fix") pk::write_status(g_root, {"running", "", map});
    });
    rt_on_stop([](const char* why) {
        pk::write_status(g_root, {"error", std::string("The game had to stop: ") + why, ""});
        failed((std::string("The game had to stop: ") + why + "\n\nDetails are in logs/game.log.").c_str());
    });
    mods_open(g_root, g_set.on("dump_assets"));
    make_buttons();
    if (camera_enabled()) printf("camera: free\n");

    if (g_set.on("achievements")) {
        popups_open(g_root, pk::italian(g_set.get("language")));
        // The library's list of PlayStation 2 memory: 32 MB as the game sees them, then the scratchpad.
        static const auto read = [](uint32_t a, uint8_t* out, uint32_t n) -> uint32_t {
            if (a < RAM_SIZE) { n = std::min(n, RAM_SIZE - a); memcpy(out, g_ram + a, n); return n; }
            const uint32_t s = a - 0x02000000;
            if (s >= 0x4000 || n > 0x4000 - s) return 0;
            const u8* p = rt_slow_ptr(0x70000000 + s, n);
            if (p) memcpy(out, p, n);
            return p ? n : 0;
        };
        g_achievements = new pk::ra::Session(g_root, read, popups_add);
        g_judge = new pk::ra::Judge(g_root, read, popups_add, pk::italian(g_set.get("language")));
        g_achievements->on_unlock = [](uint32_t id) { g_judge->unlocked_by_session(id); };
    } else pk::ra::write_state(g_root, {"off", "", 0, 0});

    std::string card = g_set.get("save_card"), message;
    for (char c : card) if (!isalnum((unsigned char)c) && c != '-' && c != '_') { card = "memcard1"; break; }
    pk::Saves saves(g_root);
    saves.backup(card, true, message);              // what the card held before this session
    printf("save: card '%s'\n", card.c_str());
    if (!services_open_disc((g_root / disc).c_str()) || !memcard_open_folder((g_root / "saves" / card).c_str()) || !rt_load_game((g_root / exe).c_str(), 0))
        return refuse("The game files could not be opened. See logs/game.log.");
    if (const char* map = argc > 2 ? args[2].c_str() : getenv("PK_FIRST_MAP")) rt_first_map(map);        // development aid
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        rt_stop("the program ended", c.r[2].uw[0], 0);
    });
}