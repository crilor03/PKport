// Native replacements for the console's system services: threads (Windows
// fibers), semaphores, interrupt callbacks and vertical-blank timing.
#include "frontend.h"
#include "runtime.h"
#include "scene.h"
#include "skip.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <timeapi.h>

namespace {
enum State { Free, Dormant, Ready, SleepWait, SemaWait };
struct Thread {
    State state = Free;
    bool suspended = false;
    void* fiber = nullptr;
    Ctx ctx{};
    u32 entry = 0, stack = 0, stack_size = 0, gp = 0, arg = 0, sema = 0;
    s32 init_prio = 0, prio = 0, wakeups = 0;
    u64 order = 0;
};
struct Sema { bool used = false; s32 count = 0, max = 0, init = 0, waiting = 0; u32 attr = 0, option = 0; };
struct Handler { u32 cause, fn, arg, gp; bool dmac; };

Thread g_threads[64];
Sema g_semas[256];
std::vector<Handler> g_handlers;
u32 g_dma_pending, g_alarm_id;
void (*g_on_vblank)(u64);
u32 g_cur = 1, g_heap_end, g_intc_mask, g_dmac_mask, g_vsync_flag, g_vsync_csr, g_sif_reg[32];
u64 g_order, g_vblanks;
bool g_waiting;                                 // every thread waits: the game has finished its picture
std::chrono::steady_clock::duration g_idle{0};     // spent waiting for the next picture
bool g_in_irq;
void* g_main_fiber;
std::chrono::nanoseconds g_skipped{0};          // time jumped over while loading
bool g_virtual;                                 // tests: time passes only when the game waits
std::chrono::nanoseconds g_virtual_time{0};
int g_hurry = 0;                                // a skipped scene: fields for each picture, without waiting
double g_speed = 1;                             // tests can run the console clock faster than real time
struct Clock {
    using duration = std::chrono::nanoseconds;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<Clock>;
    static constexpr bool is_steady = true;
    static time_point now() {
        if (g_virtual) return time_point(g_virtual_time);
        static const auto start = std::chrono::steady_clock::now();
        return time_point(duration((rep)(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() * g_speed)) + g_skipped);
    }
};
struct Alarm { Clock::time_point due; u32 id, fn, time, arg, gp; };
std::vector<Alarm> g_alarms;
Clock::time_point g_next_vblank, g_next_tick, g_last_service;
constexpr auto kField = std::chrono::nanoseconds(16683350);     // 59.94 Hz

void run_irq(u32 cause, bool dmac = false) {
    if (!((dmac ? g_dmac_mask : g_intc_mask) & (1u << cause))) return;
    g_in_irq = true;
    static Ctx irq[2];
    for (auto h : std::vector<Handler>(g_handlers)) {
        if (h.dmac != dmac || h.cause != cause) continue;
        Ctx& c = irq[0];
        c = Ctx{};
        c.vf[0].f[3] = 1.0f;
        c.budget = 1 << 30;
        c.r[4].sd[0] = (s32)cause;
        c.r[5].sd[0] = (s32)h.arg;
        c.r[28].sd[0] = (s32)h.gp;
        c.r[29].sd[0] = 0x81ff0;                                // below the game image, unused by it
        rt_dispatch(c, h.fn);
    }
    g_in_irq = false;
}

void jump(std::chrono::nanoseconds by) { if (by.count() > 0) (g_virtual ? g_virtual_time : g_skipped) += by; }
void service_time() {
    if (g_in_irq) return;
    for (size_t i = 0; i < g_alarms.size();) {
        if (g_alarms[i].due > Clock::now()) { i++; continue; }
        Alarm a = g_alarms[i];
        g_alarms.erase(g_alarms.begin() + (long long)i);
        g_in_irq = true;
        static Ctx c;
        c = Ctx{};
        c.vf[0].f[3] = 1.0f;
        c.budget = 1 << 30;
        c.r[4].sd[0] = (s32)a.id; c.r[5].sd[0] = (s32)a.time; c.r[6].sd[0] = (s32)a.arg;
        c.r[28].sd[0] = (s32)a.gp; c.r[29].sd[0] = 0x81ff0;
        rt_dispatch(c, a.fn);
        g_in_irq = false;
    }
    gfx_poll();
    while (g_dma_pending) {
        u32 i = (u32)__builtin_ctz(g_dma_pending);
        g_dma_pending &= ~(1u << i);
        run_irq(i, true);
    }
    auto now = Clock::now();
    sound_advance(std::chrono::duration<double>(now - g_last_service).count());
    g_last_service = now;
    // Timer 0 drives the sound engine: 147.456 MHz divided by its compare value.
    if (u32 compare = rt_timer0_period()) {
        auto period = std::chrono::nanoseconds(u64(compare) * 1000000000 / 147456000);
        if (now - g_next_tick > std::chrono::milliseconds(100)) g_next_tick = now;
        for (; g_next_tick <= now; g_next_tick += period) run_irq(9);
    }
    if (now < g_next_vblank) return;
    rt_check_time();
    g_next_vblank += kField;
    if (g_next_vblank < now) g_next_vblank = now + kField;
    g_vblanks++;
    pad_vblank();
    skip_vblank();
    scene_vblank();
    if (g_on_vblank) g_on_vblank(g_vblanks);
    if (g_vsync_flag) wr<u32>(g_vsync_flag, 1);
    if (g_vsync_csr) wr<u64>(g_vsync_csr, (g_vblanks & 1) << 13);
    g_vsync_flag = g_vsync_csr = 0;
    run_irq(2);
    run_irq(3);
}

int best_ready() {
    int best = -1;
    for (int i = 1; i < 64; i++) {
        Thread& t = g_threads[i];
        if (t.state != Ready || t.suspended) continue;
        if (best < 0 || t.prio < g_threads[best].prio ||
            (t.prio == g_threads[best].prio && t.order < g_threads[best].order)) best = i;
    }
    return best;
}

// Switch to the most important runnable thread, idling on the field clock if none is.
void reschedule() {
    if (g_in_irq) return;
    int n = best_ready();
    auto idle_since = Clock::now();
    const u64 before = g_vblanks;
    while (n < 0) {
        auto now = Clock::now();
        auto from = std::chrono::steady_clock::now();
        if (now - idle_since > std::chrono::seconds(30)) rt_stop("deadlock: every thread is waiting", g_cur, g_threads[g_cur].sema);
        if (g_hurry) jump(g_next_vblank - now);
        else if (g_virtual) g_virtual_time += std::chrono::milliseconds(1);
        // The game reads the disc in small steps, one per picture. When everything is waiting for
        // that and nothing is audible, go straight to the next step.
        else if (now < g_next_vblank && services_loading(g_vblanks) && sound_quiet()) g_skipped += g_next_vblank - now;
        else if (now < g_next_vblank) { gfx_wait(1); g_idle += std::chrono::steady_clock::now() - from; }          // or until the drawing thread has news
        g_waiting = true;
        service_time();
        g_waiting = false;
        n = best_ready();
        // Skipping: time goes on while the game is at its next picture, as on a console that cannot keep up. Its clocks
        // then make longer steps, so that a scene needs fewer pictures.
        if (n >= 0 && g_vblanks != before) for (int i = 1; i < g_hurry; i++) { jump(g_next_vblank - Clock::now()); service_time(); }
    }
    if ((u32)n == g_cur) return;
    g_cur = (u32)n;
    SwitchToFiber(g_threads[n].fiber);
}
void make_ready(Thread& t) { t.state = Ready; t.order = ++g_order; }

void CALLBACK thread_main(void* p) {
    Thread& t = *(Thread*)p;
    for (;;) {
        t.ctx = Ctx{};
        t.ctx.vf[0].f[3] = 1.0f;
        t.ctx.budget = 1 << 16;
        t.ctx.r[4].sd[0] = (s32)t.arg;
        t.ctx.r[28].sd[0] = (s32)t.gp;
        t.ctx.r[29].sd[0] = (s32)(t.stack + t.stack_size - 0x20);
        rt_dispatch(t.ctx, t.entry);
        t.state = Dormant;
        reschedule();
    }
}

bool signal(u32 id) {
    if (id >= 256 || !g_semas[id].used) return false;
    Sema& s = g_semas[id];
    int w = -1;
    for (int i = 1; i < 64; i++)
        if (g_threads[i].state == SemaWait && g_threads[i].sema == id && (w < 0 || g_threads[i].order < g_threads[w].order)) w = i;
    if (w >= 0) { s.waiting--; make_ready(g_threads[w]); }
    else if (s.count < s.max || s.max == 0) s.count++;
    return true;
}
} // namespace

double kernel_idle_ms() { return std::chrono::duration<double, std::milli>(g_idle).count(); }
u64 kernel_vblanks() { return g_vblanks; }
void kernel_set_speed(double factor) { if (factor <= 0) g_virtual = true; else g_speed = factor; }
void kernel_busy() { if (g_virtual) g_virtual_time += std::chrono::microseconds(300); }
void kernel_hurry(int fields) { g_hurry = fields; }
bool kernel_hurried() { return g_hurry > 0; }
bool kernel_waiting() { return g_waiting; }
void kernel_pause() { if (g_virtual) g_virtual_time += std::chrono::milliseconds(1); else Sleep(1); }
double kernel_seconds() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
void kernel_on_vblank(void (*fn)(u64)) { g_on_vblank = fn; }
u32 kernel_current_thread() { return g_cur; }
// Transfers finish at once; their completion callbacks run when the program next allows interrupts.
void kernel_dma_done(u32 base) {
    static const u32 order[] = {0x10008000, 0x10009000, 0x1000a000, 0, 0, 0, 0, 0, 0x1000d000, 0x1000d400};
    for (u32 i = 0; i < 10; i++) if (order[i] == base && (g_dmac_mask >> i & 1)) g_dma_pending |= 1u << i;
}
void kernel_wake(u32 id) { if (g_threads[id].state == SleepWait) make_ready(g_threads[id]); else g_threads[id].wakeups++; }
void kernel_sleep() {
    Thread& t = g_threads[g_cur];
    if (t.wakeups > 0) { t.wakeups--; return; }
    t.state = SleepWait;
    reschedule();
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS* e) {
    printf("\nCRASH: code 0x%lx at module offset 0x%llx, data address 0x%llx\n", e->ExceptionRecord->ExceptionCode,
           (unsigned long long)((u8*)e->ExceptionRecord->ExceptionAddress - (u8*)GetModuleHandleW(nullptr)),
           (unsigned long long)(e->ExceptionRecord->NumberParameters > 1 ? e->ExceptionRecord->ExceptionInformation[1] : 0));
    void* frames[40];
    u64 base = (u64)GetModuleHandleW(nullptr);
    CONTEXT c = *e->ContextRecord;
    printf("stack:");
    for (int i = 0; i < 40 && c.Rip; i++) {
        printf(" %llx", (unsigned long long)(c.Rip - base));
        DWORD64 image; void* data; DWORD64 frame;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
        if (!f) break;
        RtlVirtualUnwind(0, image, c.Rip, f, &c, &data, &frame, nullptr);
    }
    (void)frames;
    rt_stop("the program crashed", g_cur, 0);
}

// PK_PROFILE=from,to samples what the program is doing between those seconds.
static void profile() {
    const char* e = getenv("PK_PROFILE");
    if (!e) return;
    static HANDLE target;
    static double from, to;
    sscanf(e, "%lf,%lf", &from, &to);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target, THREAD_ALL_ACCESS, FALSE, 0);
    CreateThread(nullptr, 0, [](void*) -> DWORD {
        std::map<u64, u32> hits;
        u64 base = (u64)GetModuleHandleW(nullptr);
        Sleep((DWORD)(from * 1000));
        for (u32 i = 0; i < (to - from) * 400; i++) {
            Sleep(1);
            CONTEXT c{};
            c.ContextFlags = CONTEXT_CONTROL;
            SuspendThread(target);
            GetThreadContext(target, &c);
            ResumeThread(target);
            hits[c.Rip - base]++;
        }
        if (FILE* f = fopen("temp/profile.txt", "w")) { for (auto& [a, n] : hits) {
                HMODULE lib = nullptr;
                char name[MAX_PATH] = "?";
                GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(a + base), &lib);
                if (lib && (u64)lib != base) { GetModuleFileNameA(lib, name, MAX_PATH); fprintf(f, "%s+%llx %u\n", strrchr(name, '\\') + 1, (unsigned long long)(a + base - (u64)lib), n); }
                else fprintf(f, "%llx %u\n", (unsigned long long)a, n);
            }
            fclose(f);
        }
        return 0;
    }, nullptr, 0, nullptr);
}

void kernel_boot(void (*body)(Ctx&)) {
    profile();
    SetUnhandledExceptionFilter(on_crash);
    timeBeginPeriod(1);                         // short waits would otherwise last about 15 ms
    g_main_fiber = ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    Thread& t = g_threads[1];
    t.state = Ready;
    t.fiber = g_main_fiber;
    t.ctx.vf[0].f[3] = 1.0f;
    t.ctx.budget = 1 << 16;
    g_last_service = Clock::now();
    g_next_vblank = g_last_service + kField;
    if (!g_virtual && !getenv("PK_ONE_THREAD")) gfx_start_threads();     // tests in virtual time stay repeatable
    body(t.ctx);
}

void kernel_poll() {
    service_time();
    int n = best_ready();
    if (!g_in_irq && n > 0 && g_threads[n].prio < g_threads[g_cur].prio) reschedule();
}

void rt_syscall(Ctx& c) {
    s32 n = c.r[3].sw[0];
    rt_count_syscall(n);
    u32 a0 = c.r[4].uw[0], a1 = c.r[5].uw[0], a2 = c.r[6].uw[0], a3 = c.r[7].uw[0], t0 = c.r[8].uw[0];
    auto ret = [&](s64 v) { c.r[2].sd[0] = v; };
    bool valid = a0 > 0 && a0 < 64 && g_threads[a0].state != Free;
    s32 k = n < 0 ? -n : n;                     // negative numbers are the interrupt-safe variants
    switch (k) {
    case 2: ret(0); break;                      // display mode: the native window decides this
    case 4: rt_stop("the game asked to exit", a0, 0);
    case 252: {                                 // call back after a number of picture lines
        g_alarms.push_back({Clock::now() + std::chrono::nanoseconds(u64(a0 & 0xffff) * 63556), ++g_alarm_id, a1, a0 & 0xffff, a2, c.r[28].uw[0]});
        ret(g_alarm_id);
        break;
    }
    case 253: { size_t n0 = g_alarms.size(); std::erase_if(g_alarms, [&](auto& a) { return a.id == a0; }); ret(n0 == g_alarms.size() ? -1 : 0); break; }
    case 16: case 18: g_handlers.push_back({a0, a1, a3, c.r[28].uw[0], k == 18}); ret((s64)g_handlers.size()); break;
    case 17: case 19:
        if (a1 && a1 <= g_handlers.size()) g_handlers[a1 - 1].cause = ~0u;
        ret(0); break;
    case 20: case 26: { bool was = g_intc_mask >> a0 & 1; g_intc_mask |= 1u << a0; ret(!was); break; }
    case 21: case 27: { bool was = g_intc_mask >> a0 & 1; g_intc_mask &= ~(1u << a0); ret(was); break; }
    case 22: case 28: { bool was = g_dmac_mask >> a0 & 1; g_dmac_mask |= 1u << a0; ret(!was); break; }
    case 23: case 29: { bool was = g_dmac_mask >> a0 & 1; g_dmac_mask &= ~(1u << a0); ret(was); break; }
    case 32: {
        int id = -1;
        for (int i = 2; i < 64 && id < 0; i++) if (g_threads[i].state == Free) id = i;
        if (id < 0) { ret(-1); break; }
        Thread& t = g_threads[id];
        void* old = t.fiber;
        t = Thread{};
        t.fiber = old;
        t.state = Dormant;
        t.entry = rd<u32>(a0 + 4); t.stack = rd<u32>(a0 + 8); t.stack_size = rd<u32>(a0 + 12);
        t.gp = rd<u32>(a0 + 16); t.init_prio = t.prio = rd<s32>(a0 + 20);
        printf("thread %d created: entry 0x%x priority %d\n", id, t.entry, t.prio);
        ret(id);
        break;
    }
    case 33: if (valid && a0 != g_cur) g_threads[a0].state = Free; ret(valid ? a0 : -1); break;
    case 34: {
        if (!valid || g_threads[a0].state != Dormant) { ret(-1); break; }
        Thread& t = g_threads[a0];
        t.arg = a1; t.prio = t.init_prio; t.wakeups = 0;
        if (t.fiber) DeleteFiber(t.fiber);
        t.fiber = CreateFiberEx(1 << 20, 64 << 20, FIBER_FLAG_FLOAT_SWITCH, thread_main, &t);
        make_ready(t);
        ret(a0);
        kernel_poll();
        break;
    }
    case 35: g_threads[g_cur].state = Dormant; reschedule(); break;
    case 36: g_threads[g_cur].state = Free; reschedule(); break;
    case 37: if (valid && a0 != g_cur) g_threads[a0].state = Dormant; ret(valid ? a0 : -1); break;
    case 41: case 42:
        if (!valid && a0) { ret(-1); break; }
        { Thread& t = g_threads[a0 ? a0 : g_cur]; ret(t.prio); t.prio = (s32)a1; t.order = ++g_order; }
        if (n > 0) reschedule();
        break;
    case 43: case 44: g_threads[g_cur].order = ++g_order; ret(a0); if (n > 0) reschedule(); break;
    case 47: ret(g_cur); break;
    case 48: case 49: {
        Thread& t = g_threads[a0 < 64 && a0 ? a0 : g_cur];
        static const u32 st[] = {0, 16, 2, 4, 4};
        u32 s = &t == &g_threads[g_cur] ? 1 : st[t.state];
        if (a1) {
            wr<u32>(a1, s); wr<u32>(a1 + 4, t.entry); wr<u32>(a1 + 8, t.stack); wr<u32>(a1 + 12, t.stack_size);
            wr<u32>(a1 + 16, t.gp); wr<s32>(a1 + 20, t.init_prio); wr<s32>(a1 + 24, t.prio);
        }
        ret(s);
        break;
    }
    case 50: {
        Thread& t = g_threads[g_cur];
        ret(g_cur);
        if (t.wakeups > 0) t.wakeups--; else { t.state = SleepWait; reschedule(); }
        break;
    }
    case 51: case 52:
        if (!valid) { ret(-1); break; }
        if (g_threads[a0].state == SleepWait) make_ready(g_threads[a0]); else g_threads[a0].wakeups++;
        ret(a0);
        if (n > 0) kernel_poll();
        break;
    case 53: case 54: ret(valid ? g_threads[a0].wakeups : -1); if (valid) g_threads[a0].wakeups = 0; break;
    case 55: case 56: if (valid) g_threads[a0].suspended = true; ret(valid ? a0 : -1); if (n > 0) reschedule(); break;
    case 57: case 58: if (valid) g_threads[a0].suspended = false; ret(valid ? a0 : -1); if (n > 0) kernel_poll(); break;
    case 60: {
        Thread& t = g_threads[1];
        t.gp = a0; t.stack_size = a2;
        t.stack = a1 == 0xffffffffu ? RAM_SIZE - a2 : a1;
        // The command line: how many words, where they are, the words. RetroAchievements tells the disc by it.
        if (a3) { wr<u32>(a3, 1); wr<u32>(a3 + 4, a3 + 0x44); u32 at = a3 + 0x44; for (const char* s = "cdrom0:\\SLUS_204.78;1"; ; s++) { wr<u8>(at++, (u8)*s); if (!*s) break; } }
        ret((s32)(t.stack + a2 - 0x2a0));
        break;
    }
    case 61: g_heap_end = a1 == 0xffffffffu ? g_threads[1].stack : a0 + a1; ret((s32)g_heap_end); break;
    case 62: ret((s32)g_heap_end); break;
    case 64: {
        int id = -1;
        for (int i = 1; i < 256 && id < 0; i++) if (!g_semas[i].used) id = i;
        if (id >= 0) g_semas[id] = {true, rd<s32>(a0 + 8), rd<s32>(a0 + 4), rd<s32>(a0 + 8), 0, rd<u32>(a0 + 16), rd<u32>(a0 + 20)};
        ret(id);
        break;
    }
    case 65: if (a0 < 256) g_semas[a0].used = false; ret(a0); break;
    case 66: case 67: ret(signal(a0) ? (s64)a0 : -1); if (n > 0) kernel_poll(); break;
    case 68: {
        if (a0 >= 256 || !g_semas[a0].used) { ret(-1); break; }
        ret(a0);
        if (g_semas[a0].count > 0) { g_semas[a0].count--; break; }
        Thread& t = g_threads[g_cur];
        g_semas[a0].waiting++;
        t.sema = a0; t.state = SemaWait; t.order = ++g_order;
        reschedule();
        break;
    }
    case 69: case 70:
        if (a0 < 256 && g_semas[a0].used && g_semas[a0].count > 0) { g_semas[a0].count--; ret(a0); } else ret(-1);
        break;
    case 71: case 72: {
        if (a0 >= 256 || !g_semas[a0].used) { ret(-1); break; }
        Sema& s = g_semas[a0];
        wr<s32>(a1, s.count); wr<s32>(a1 + 4, s.max); wr<s32>(a1 + 8, s.init); wr<s32>(a1 + 12, s.waiting);
        ret(a0);
        break;
    }
    case 74: case 110: ret(0); break;           // the console settings are not changed
    case 75: wr<u32>(a0, 1u << 16 | 1u << 13); ret(0); break; // console settings: English, 4:3, no time offset
    case 111: for (u32 i = 0; i < a1 && i < 64; i++) wr<u8>(a0 + i, 0); ret(0); break; // date and time format
    case 100: case 104: case 106: ret(0); break; // cache maintenance has no native equivalent
    case 112: ret(0); break;
    case 113: ret(0); break;
    case 115: g_vsync_flag = a0; g_vsync_csr = a1; ret(0); break;
    case 118: ret(-1); break;                   // transfers finish at once
    case 119:                                   // message to a device module
        for (u32 i = 0; i < a1; i++) {
            u32 d = a0 + i * 16;
            if (!pad_dma(rd<u32>(d + 4), rd<u32>(d), rd<u32>(d + 8)) && !sound_dma(rd<u32>(d + 4), rd<u32>(d), rd<u32>(d + 8)))
                rt_stop("message to an unknown device module", rd<u32>(d + 4), rd<u32>(d + 8));
        }
        ret(1);
        break;
    case 121: g_sif_reg[a0 & 31] = a1; ret(0); break;
    case 124: ret(-1); break;                   // debugger link: not present on retail consoles
    case 127: ret(RAM_SIZE); break;
    default:
        (void)t0;
        rt_stop("system service not implemented", (u32)n, c.r[31].uw[0]);
    }
}
