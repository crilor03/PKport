// Interfaces shared by the native runtime sources.
#pragma once
#include "guest.h"

[[noreturn]] void rt_stop(const char* why, u32 a, u32 b);
void rt_count_syscall(s32 n);

void kernel_boot(void (*body)(Ctx&));
void kernel_poll();
u64 kernel_vblanks();
u32 kernel_current_thread();
bool services_open_disc(const char* path);
