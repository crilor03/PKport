// The launcher's window, keyboard, mouse and controllers. With "--test <script>" the same pages run without a
// window and are driven by a list of commands (tests/launcher_test.ps1).
#include "app.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

static Key key_of(SDL_Keycode k) {
    switch (k) {
        case SDLK_UP: return Key::Up; case SDLK_DOWN: return Key::Down; case SDLK_LEFT: return Key::Left; case SDLK_RIGHT: return Key::Right;
        case SDLK_RETURN: case SDLK_KP_ENTER: return Key::Ok; case SDLK_ESCAPE: return Key::Back; default: return Key::None;
    }
}
static Key key_of_button(int b) {
    switch (b) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return Key::Up; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Key::Down; case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Key::Left;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Key::Right; case SDL_GAMEPAD_BUTTON_SOUTH: return Key::Ok; case SDL_GAMEPAD_BUTTON_EAST: return Key::Back;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return Key::Previous; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return Key::Next; default: return Key::None;
    }
}
static void press(App& app, Key k) {
    if (k == Key::Back) { app.back(); return; }
    if (k == Key::Next || k == Key::Previous) {
        if (!app.typing() && !app.busy() && !app.ui.dialog) app.go(Page(((int)app.page + (k == Key::Next ? 1 : 4)) % 5));
        return;
    }
    app.ui.in.key = k;
}

// --- tests ---------------------------------------------------------------------------------------
static int run_script(App& app, const std::string& file) {
    std::string text;
    if (!pk::read_text(pk::path_of(file), text)) { printf("no script\n"); return 2; }
    app.ui.c.size(1280, 720);
    auto pictures = [&](int n) { for (int i = 0; i < n; i++) { app.ui.dt = 0.05f; app.ui.time += 0.05f; app.update(); app.ui.c.begin(); app.draw(); app.ui.c.end(); } };
    pictures(20);
    int bad = 0, line = 0;
    std::istringstream lines(text);
    for (std::string l; std::getline(lines, l);) {
        line++;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        const std::string cmd = l.substr(0, l.find(' ')), arg = l.size() > cmd.size() ? l.substr(cmd.size() + 1) : "";
        bool ok = true;
        std::string why;
        auto widget = [&](const std::string& id) { const Ui::Widget* w = nullptr; for (auto& x : app.ui.widgets) if (x.id == id && x.enabled) w = &x; return w; };
        if (cmd == "click") {                       // with the mouse, where the thing is drawn
            const Ui::Widget* w = widget(arg);
            if ((ok = w != nullptr)) {
                app.ui.in.x = w->r.x + w->r.w / 2; app.ui.in.y = w->r.y + w->r.h / 2;
                app.ui.in.pressed = app.ui.in.held = true; pictures(1);
                app.ui.in.released = true; app.ui.in.held = false; pictures(1);
                app.ui.in.x = app.ui.in.y = -1; pictures(12);
            } else why = "cannot be pressed";
        } else if (cmd == "at") {                   // at <id> <0..1>: somewhere along it
            const size_t s = arg.rfind(' ');
            const Ui::Widget* w = widget(arg.substr(0, s));
            if ((ok = w != nullptr)) {
                app.ui.in.x = w->r.x + w->r.w * (float)atof(arg.c_str() + s); app.ui.in.y = w->r.y + w->r.h / 2;
                app.ui.in.pressed = app.ui.in.held = true; pictures(2);
                app.ui.in.released = true; app.ui.in.held = false; pictures(1);
                app.ui.in.x = app.ui.in.y = -1; pictures(5);
            }
        } else if (cmd == "blocked") ok = !widget(arg);
        else if (cmd == "key") {
            const SDL_Keycode k = SDL_GetKeyFromName(arg.c_str());
            if (app.capturing() && k != SDLK_ESCAPE) app.captured(SDL_GetScancodeName(SDL_GetScancodeFromName(arg.c_str())), false);
            else if (k == SDLK_BACKSPACE) app.ui.in.erase = true;
            else press(app, k == SDLK_PAGEDOWN ? Key::Next : key_of(k));
            pictures(12);
        } else if (cmd == "pad") { app.captured(arg, true); pictures(2); }
        else if (cmd == "type") { app.ui.in.typed = arg; pictures(2); }
        else if (cmd == "mod" || cmd == "import" || cmd == "export" || cmd == "disc") { app.picked(cmd == "mod" ? Pick::ModZip : cmd == "import" ? Pick::SaveIn : cmd == "export" ? Pick::SaveOut : Pick::Disc, arg); pictures(2); }
        else if (cmd == "close") { HWND g = FindWindowW(nullptr, L"PK: Out of the Shadows"); ok = g && PostMessageW(g, WM_CLOSE, 0, 0); }
        else if (cmd == "skip") {                   // holds Space long enough to skip a film
            HWND g = FindWindowW(nullptr, L"PK: Out of the Shadows");
            ok = g && PostMessageW(g, WM_KEYDOWN, VK_SPACE, 0x00390001);
            SDL_Delay(1300);
            if (g) PostMessageW(g, WM_KEYUP, VK_SPACE, (LPARAM)0xc0390001);
        }
        else if (cmd == "start") {                  // the key Enter, for the game's window
            HWND g = FindWindowW(nullptr, L"PK: Out of the Shadows");
            ok = g && PostMessageW(g, WM_KEYDOWN, VK_RETURN, 0x001c0001);
            pictures(1); SDL_Delay(150);
            if (g) PostMessageW(g, WM_KEYUP, VK_RETURN, (LPARAM)0xc01c0001);
        }
        else if (cmd == "quit") { app.ask_quit(); pictures(2); ok = app.quit == (arg == "yes"); app.quit = false; }
        else if (cmd == "size") { int w = 0, h = 0; sscanf(arg.c_str(), "%d %d", &w, &h); app.ui.c.size(w, h); pictures(2); }
        else if (cmd == "shot") { pictures(12); ok = app.ui.c.save(pk::path_of(arg)); }
        else if (cmd == "wait") {                   // for a text, at most two minutes
            const Uint64 end = SDL_GetTicks() + 120000;
            do { SDL_PumpEvents(); pictures(1); SDL_Delay(15); ok = (app.ui.said + app.transcript).find(arg) != std::string::npos; } while (!ok && SDL_GetTicks() < end);
        } else if (cmd == "pause") { const Uint64 end = SDL_GetTicks() + (Uint64)atoi(arg.c_str()); while (SDL_GetTicks() < end) { pictures(1); SDL_Delay(15); } }
        else if (cmd == "see" || cmd == "hide") { ok = ((app.ui.said + app.transcript).find(arg) != std::string::npos) == (cmd == "see"); if (!ok && cmd == "see") why = app.ui.said; }
        else if (cmd == "forget") app.transcript.clear();
        else { ok = false; why = "unknown command"; }
        printf("%s %d: %s%s%s\n", ok ? "ok   " : "FAIL ", line, l.c_str(), why.empty() ? "" : " -- ", why.c_str());
        if (!ok) bad++;
        fflush(stdout);
    }
    printf("%d failures\n", bad);
    return bad ? 1 : 0;
}

int main(int, char**) {
    const std::vector<std::string> args = pk::arguments();
    App app;
    app.program = pk::program_file();
    fs::path root;
    std::string script;
    for (size_t i = 1; i + 1 < args.size(); i++) {
        if (args[i] == "--root") root = pk::path_of(args[++i]);
        else if (args[i] == "--test") script = args[++i];
    }
    if (root.empty()) root = pk::find_root(app.program);
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");       // the click that brings the window forward also counts
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PK Launcher", SDL_GetError(), nullptr); return 1; }
    SDL_InitSubSystem(SDL_INIT_AUDIO);              // only to list the devices
    const fs::path art = root / "assets/processed/launcher";
    if (!script.empty()) {
        if (!app.ui.c.open(nullptr, art)) return 1;
        app.open(root);
        const int r = run_script(app, script);
        fflush(stdout);
        _Exit(r);
    }
    app.window = SDL_CreateWindow("PK Launcher", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    HWND handle = app.window ? (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app.window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr) : nullptr;
    if (!handle || !app.ui.c.open(handle, art)) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PK Launcher", "The window could not be created.", nullptr); return 1; }
    SDL_SetWindowMinimumSize(app.window, 800, 450);
    int pw, ph;
    SDL_GetWindowSizeInPixels(app.window, &pw, &ph);
    app.ui.c.size(pw, ph);
    app.open(root);

    SDL_Gamepad* pad = nullptr;
    Uint64 last = SDL_GetTicksNS();
    bool shown = false, typing = false, stick = false;
    while (!app.quit) {
        const bool front = SDL_GetWindowFlags(app.window) & SDL_WINDOW_INPUT_FOCUS;
        SDL_Event e;
        // Behind another window (the game) the launcher rests: four pictures per second are enough.
        bool any = shown && !front && !app.busy() ? SDL_WaitEventTimeout(&e, 250) : SDL_PollEvent(&e);
        for (; any; any = SDL_PollEvent(&e)) {
            const float d = SDL_GetWindowPixelDensity(app.window), k = app.ui.c.scale();
            Input& in = app.ui.in;
            switch (e.type) {
                case SDL_EVENT_QUIT: app.ask_quit(); break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: app.ui.c.size(e.window.data1, e.window.data2); break;
                case SDL_EVENT_WINDOW_MOUSE_LEAVE: in.x = in.y = -1; break;
                case SDL_EVENT_MOUSE_MOTION: in.x = e.motion.x * d / k; in.y = e.motion.y * d / k; if (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) > 1) app.ui.by_keys = false; break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.button == SDL_BUTTON_LEFT) { in.x = e.button.x * d / k; in.y = e.button.y * d / k; in.pressed = in.held = true; } break;
                case SDL_EVENT_MOUSE_BUTTON_UP: if (e.button.button == SDL_BUTTON_LEFT) { in.released = true; in.held = false; } break;
                case SDL_EVENT_MOUSE_WHEEL: in.wheel += e.wheel.y; break;
                case SDL_EVENT_TEXT_INPUT: in.typed += e.text.text; break;
                case SDL_EVENT_DROP_FILE: app.dropped(e.drop.data); break;
                case SDL_EVENT_KEY_DOWN:
                    if (app.capturing() && e.key.key != SDLK_ESCAPE) { if (!e.key.repeat) app.captured(SDL_GetScancodeName(e.key.scancode), false); }
                    else if (e.key.key == SDLK_BACKSPACE) in.erase = true;
                    else if (app.typing() && e.key.key == SDLK_V && (e.key.mod & SDL_KMOD_CTRL)) { if (char* t = SDL_GetClipboardText()) { in.typed += t; SDL_free(t); } }
                    else if (e.key.key == SDLK_TAB) press(app, e.key.mod & SDL_KMOD_SHIFT ? Key::Up : Key::Down);
                    else if (e.key.key == SDLK_PAGEDOWN) press(app, Key::Next);
                    else if (e.key.key == SDLK_PAGEUP) press(app, Key::Previous);
                    else if (Key q = key_of(e.key.key); q != Key::None) press(app, q);
                    break;
                case SDL_EVENT_GAMEPAD_ADDED: if (!pad) pad = SDL_OpenGamepad(e.gdevice.which); break;
                case SDL_EVENT_GAMEPAD_REMOVED: if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = nullptr; } break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                    if (!front) break;              // the game is being played
                    if (app.capturing()) app.captured(SDL_GetGamepadStringForButton((SDL_GamepadButton)e.gbutton.button) ? SDL_GetGamepadStringForButton((SDL_GamepadButton)e.gbutton.button) : "", true);
                    else press(app, key_of_button(e.gbutton.button));
                    break;
                case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
                    if (!front) break;
                    const bool trigger = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
                    if (trigger) { if (app.capturing() && e.gaxis.value > 16000) app.captured(SDL_GetGamepadStringForAxis((SDL_GamepadAxis)e.gaxis.axis), true); break; }
                    if (e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) break;
                    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY), most = std::max(std::abs(x), std::abs(y));
                    if (most < 12000) stick = false;
                    else if (most > 20000 && !stick) { stick = true; press(app, std::abs(x) > std::abs(y) ? (x < 0 ? Key::Left : Key::Right) : (y < 0 ? Key::Up : Key::Down)); }
                    break;
                }
            }
        }
        if (app.typing() != typing) { typing = !typing; if (typing) SDL_StartTextInput(app.window); else SDL_StopTextInput(app.window); }
        const Uint64 t = SDL_GetTicksNS();
        app.ui.dt = std::min(0.3f, (float)(t - last) / 1e9f);
        app.ui.time += std::min(0.1f, app.ui.dt);
        last = t;
        app.update();
        if (SDL_GetWindowFlags(app.window) & SDL_WINDOW_MINIMIZED) { SDL_Delay(100); continue; }
        if (app.ui.c.begin()) { app.draw(); app.ui.c.end(); }           // waits for the screen
        if (!shown) { SDL_ShowWindow(app.window); shown = true; }
        if (const Uint64 spent = SDL_GetTicksNS() - t; spent < 7000000) SDL_DelayNS(7000000 - spent);   // when the screen does not wait
    }
    SDL_HideWindow(app.window);
    _Exit(0);
}
