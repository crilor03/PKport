// Decodes the drawing data that the game's own graphics library produces and
// hands it to the native renderer as ordinary primitives and textures.
#pragma once
#include "guest.h"

struct VuState {                    // registers and memory of one vector unit
    V128 vf[32]{};
    V128 acc{};
    u32 vi[16]{};
    float q = 0, p = 0, i = 0;
    float next_q = 0, next_p = 0;
    u32 q_at = 0, p_at = 0;
    u32 mac = 0, status = 0, clip = 0;
    u32 cycle = 0;
    u32 top = 0, itop = 0;
    u32 ready[32][4]{};
    struct Flags { u32 at, mac, status, clip; bool sets_clip; } pipe[8]{};
    u32 pipe_head = 0, pipe_tail = 0;
    u32 vi_old = 0, vi_old_reg = 0, vi_old_at = 0;
    u32 resume = 0;
    bool waiting = false;           // paused inside a loop that waits for a register to change
    u8* mem = nullptr;
    u32 mask = 0;                   // size of memory in quadwords, minus one
};
using VuProgram = void (*)(VuState&, u32 entry);
struct VuEntry { u64 hash; u32 first, count; VuProgram run; };
extern const VuEntry g_vu_programs[];
extern const u32 g_vu_program_count;
void vu_xgkick(VuState& s, u32 qword);

void gfx_dma_write(u32 addr, u32 value);
u32 gfx_dma_read(u32 addr);
void gfx_report();
void gfx_dump_programs(const char* folder); // writes program images the build does not know yet
void gfx_run_vu0(Ctx& c, u32 addr);
void gfx_signal_vu0(Ctx& c);        // a register changed: lets a waiting VU0 program continue
u8* gfx_vu0_memory();
u8* gfx_vu1_memory();
