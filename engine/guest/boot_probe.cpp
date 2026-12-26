// Runs the original program from its entry point until a missing service stops it.
#include "runtime.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 4) { puts("usage: boot_probe <game executable> <disc image> <memory card folder> [seconds]"); return 1; }
    if (!services_open_disc(argv[2])) { puts("cannot open disc image"); return 1; }
    if (!memcard_open_folder(argv[3])) { puts("cannot open memory card folder"); return 1; }
    if (!rt_load_game(argv[1], argc > 4 ? atoi(argv[4]) : 10)) return 1;
    printf("translated entry points: %u, starting at 0x%x\n", g_dispatch_count, g_entry);
    fflush(stdout);
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        rt_stop("entry point returned", c.r[2].uw[0], 0);
    });
}
