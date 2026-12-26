// Interfaces shared by the native runtime sources.
#pragma once
#include "guest.h"

#include <string>

[[noreturn]] void rt_stop(const char* why, u32 a, u32 b);
void rt_count_syscall(s32 n);
bool rt_load_game(const char* executable, int seconds); // maps the game image and starts the clock
std::string rt_guest_string(u32 a, size_t limit = 512);

void kernel_boot(void (*body)(Ctx&));
void kernel_poll();
u64 kernel_vblanks();
u32 kernel_current_thread();

bool services_open_disc(const char* path);

bool memcard_open_folder(const char* path);
bool memcard_serve(u32 fno, u32 msg, u32 recv, u32 rsize);

enum PadButton : u16 {
    PadSelect = 1, PadL3 = 2, PadR3 = 4, PadStart = 8, PadUp = 16, PadRight = 32, PadDown = 64, PadLeft = 128,
    PadL2 = 256, PadR2 = 512, PadL1 = 1024, PadR1 = 2048, PadTriangle = 4096, PadCircle = 8192, PadCross = 16384,
    PadSquare = 32768
};
struct PadState { u16 buttons = 0; u8 lx = 128, ly = 128, rx = 128, ry = 128; };
using PadSource = void (*)(PadState&);
using PadRumble = void (*)(u8 small_motor, u8 large_motor);
void pad_set_source(PadSource source, PadRumble rumble);
void pad_vblank();
bool pad_dma(u32 dest, u32 src, u32 size);
bool pad_serve(u32 msg, u32 recv, u32 rsize);
