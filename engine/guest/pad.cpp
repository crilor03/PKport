// Native controller service (RPC 0x80000100). Port 1 always behaves as a
// connected DualShock 2, because a PC player may use a keyboard. Its state comes
// from an input source: XInput by default, replaceable by the game window.
#include "camera.h"
#include "runtime.h"
#include "skip.h"

#include <atomic>
#include <cstdio>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>

namespace {
struct Port {
    bool open = false, analog = false, pressure = false;
    u32 buffer = 0, frame = 0;
    u8 align[6] = {255, 255, 255, 255, 255, 255};
};
Port g_port;
constexpr u32 kActuators = 0x1f0000;            // address handed to the library for rumble messages

u8 axis(int v) { v = (v + 32768) >> 8; return (u8)v; }
void xinput_source(PadState& s) {
    using Get = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static Get get = [] {
        HMODULE m = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return m ? (Get)(void*)GetProcAddress(m, "XInputGetState") : nullptr;
    }();
    static DWORD index = 0, retry = 0;
    if (!get || (retry && --retry)) return;     // probing empty slots is slow, so do it once a second
    XINPUT_STATE x{};
    if (get(index, &x)) { index = (index + 1) & 3; retry = 15; return; }
    static const struct { WORD from; u16 to; } map[] = {
        {XINPUT_GAMEPAD_BACK, PadSelect}, {XINPUT_GAMEPAD_LEFT_THUMB, PadL3}, {XINPUT_GAMEPAD_RIGHT_THUMB, PadR3},
        {XINPUT_GAMEPAD_START, PadStart}, {XINPUT_GAMEPAD_DPAD_UP, PadUp}, {XINPUT_GAMEPAD_DPAD_RIGHT, PadRight},
        {XINPUT_GAMEPAD_DPAD_DOWN, PadDown}, {XINPUT_GAMEPAD_DPAD_LEFT, PadLeft},
        {XINPUT_GAMEPAD_LEFT_SHOULDER, PadL1}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, PadR1},
        {XINPUT_GAMEPAD_Y, PadTriangle}, {XINPUT_GAMEPAD_B, PadCircle}, {XINPUT_GAMEPAD_A, PadCross},
        {XINPUT_GAMEPAD_X, PadSquare}};
    const XINPUT_GAMEPAD& g = x.Gamepad;
    for (auto& m : map) if (g.wButtons & m.from) s.buttons |= m.to;
    if (g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) s.buttons |= PadL2;
    if (g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) s.buttons |= PadR2;
    s.lx = axis(g.sThumbLX); s.ly = (u8)(255 - axis(g.sThumbLY));
    s.rx = axis(g.sThumbRX); s.ry = (u8)(255 - axis(g.sThumbRY));
}
void xinput_rumble(u8 small_motor, u8 large_motor) {
    using Set = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
    static Set set = [] {
        HMODULE m = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return m ? (Set)(void*)GetProcAddress(m, "XInputSetState") : nullptr;
    }();
    static int last = 0;
    int now = small_motor << 8 | large_motor;
    if (!set || now == last) return;
    last = now;
    XINPUT_VIBRATION v{(WORD)(large_motor * 257), (WORD)(small_motor ? 65535 : 0)};
    for (DWORD i = 0; i < 4; i++) set(i, &v);
}
std::atomic<u16> g_held{0};
PadSource g_source = xinput_source;
PadRumble g_rumble = xinput_rumble;

// One 128-byte report. Two alternate, and the library picks the newer one.
void publish() {
    if (!g_port.open) return;
    PadState s;
    g_source(s);
    g_held = s.buttons;
    camera_sticks(s);
    // In the game's own list of actions L2 is "change target", but no script asks for it; only the right stick does that.
    static bool before = false;
    static int push = 0;
    const bool next = (s.buttons & PadL2) && (s.buttons & PadR2);
    if (next && !before) push = 6;
    before = next;
    if (push > 0) { push--; s.rx = 255; s.ry = 128; }
    if (skip_takes_cross()) s.buttons &= (u16)~PadCross;
    u32 a = g_port.buffer + (++g_port.frame & 1) * 128;
    u8 b[128] = {};
    u16 released = (u16)~s.buttons;
    b[1] = !g_port.analog ? 0x41 : g_port.pressure ? 0x79 : 0x73;
    memcpy(b + 2, &released, 2);
    b[4] = s.rx; b[5] = s.ry; b[6] = s.lx; b[7] = s.ly;
    if (g_port.pressure && g_port.analog) {
        static const u16 order[12] = {PadRight, PadLeft, PadUp, PadDown, PadTriangle, PadCircle, PadCross, PadSquare,
                                      PadL1, PadR1, PadL2, PadR2};
        for (int i = 0; i < 12; i++) b[8 + i] = s.buttons & order[i] ? 255 : 0;
    }
    static const u8 actuators[8] = {1, 2, 0, 10, 1, 1, 1, 20}, combination[4] = {2, 0, 1, 0};
    memcpy(b + 0x30, actuators, 8);
    memcpy(b + 0x40, combination, 4);
    b[0x50] = 4; b[0x52] = 7;                   // selectable modes: digital, DualShock
    memcpy(b + 0x58, &g_port.frame, 4);
    b[0x60] = 32;                               // report length
    b[0x64] = 2;                                // mode can be changed
    b[0x65] = b[1];
    b[0x66] = 3;                                // DualShock 2
    b[0x68] = 2;
    b[0x69] = g_port.analog;
    b[0x6a] = 2; b[0x6b] = 1;
    b[0x70] = 6;                                // stable
    b[0x71] = 0;                                // last request finished
    b[0x72] = 1;                                // information fields valid
    b[0x79] = 0xff; b[0x7a] = 0xff; b[0x7b] = 3; // every button has pressure
    for (u32 i = 0; i < 128; i += 4) { u32 v; memcpy(&v, b + i, 4); wr<u32>(a + i, v); }
}
} // namespace

void pad_set_source(PadSource source, PadRumble rumble) { g_source = source; g_rumble = rumble; }
void pad_read(PadState& s) { g_source(s); }
u16 pad_held() { return g_held; }
void pad_vblank() { publish(); }

bool pad_dma(u32 dest, u32 src, u32 size) {
    if ((dest & ~0x20u) != kActuators || size != 32) return false;
    u8 motor[2] = {0, 0};
    if (rd<u32>(src + 4) == 1)
        for (u32 i = 0; i < 6; i++) if (g_port.align[i] < 2) motor[g_port.align[i]] = rd<u8>(src + 12 + i);
    g_rumble(motor[0], motor[1]);
    return true;
}

bool pad_serve(u32 msg, u32 recv, u32 rsize) {
    if (rsize < 32) return false;
    u32 cmd = rd<u32>(msg), port = rd<u32>(msg + 4), slot = rd<u32>(msg + 8);
    bool ok = port == 0 && slot == 0 && g_port.open;
    switch (cmd) {
    case 0x10: g_port = {}; wr<u32>(recv + 12, 1); break;
    case 0x12: wr<u32>(recv + 12, 0x400); break; // module version 4.0
    case 0x01:
        if (port > 1 || slot) { wr<u32>(recv + 12, 0); break; }
        if (port == 0) { g_port = {}; g_port.open = true; g_port.buffer = rd<u32>(msg + 16); }
        else for (u32 i = 0; i < 2; i++) wr<u8>(rd<u32>(msg + 16) + i * 128 + 0x70, 0); // nothing plugged in
        wr<u32>(recv + 20, port == 0 ? kActuators : kActuators + 0x100);
        wr<u32>(recv + 12, 1);
        break;
    case 0x06:                                  // main mode: digital or analog
        if (ok) g_port.analog = rd<u32>(msg + 12) == 1;
        wr<u32>(recv + 20, ok);
        break;
    case 0x08:                                  // which message byte drives which motor
        if (ok) for (u32 i = 0; i < 6; i++) g_port.align[i] = rd<u8>(msg + 12 + i);
        wr<u32>(recv + 20, ok);
        break;
    case 0x0a:                                  // pressure-sensitive buttons on or off
        if (ok) g_port.pressure = rd<u32>(msg + 12) != 0;
        wr<u32>(recv + 16, ok);
        break;
    case 0x0c: wr<u32>(recv + 12, 2); break;
    case 0x0d: wr<u32>(recv + 12, 1); break;
    case 0x0e: if (ok) g_port.open = false; wr<u32>(recv + 12, 1); break;
    case 0x0f: g_port = {}; g_rumble(0, 0); wr<u32>(recv + 12, 1); break;
    default:
        printf("pad: command 0x%x is not implemented\n", cmd);
        return false;
    }
    return true;
}
