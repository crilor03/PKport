// Decodes a whole video from the disc and reports pictures, errors and speed.
// Usage: video_test <disc image> <video path> <expected pictures> [picture number] [out.png]
#include "mpeg2.h"
#include "render.h"
#include "runtime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 4 || !services_open_disc(argv[1])) return 1;
    u32 lba, size;
    if (!services_find_file(argv[2], lba, size)) { puts("video not found"); return 1; }
    Mpeg2 v;
    u32 shown = 0, at = 0, want = argc > 5 ? (u32)atoi(argv[4]) : ~0u;
    std::vector<u8> chunk(1 << 20), rest;
    auto start = std::chrono::steady_clock::now();
    for (;;) {
        const Mpeg2::Picture* p = v.next();
        if (!p) {
            if (at >= size) break;
            u32 n = std::min<u32>((u32)chunk.size(), size - at);
            if (!services_read_bytes(lba, at, chunk.data(), n)) return 1;
            at += n;
            rest.insert(rest.end(), chunk.begin(), chunk.begin() + n);
            size_t i = 0;
            while (i + 14 < rest.size()) {
                const u8* q = &rest[i];
                u32 id = q[3];
                if (q[0] || q[1] || q[2] != 1) { puts("stream damaged"); return 1; }
                if (id == 0xb9) { i = rest.size(); break; }
                if (id == 0xba) { i += 14 + (q[13] & 7); continue; }
                u32 len = q[4] << 8 | q[5];
                if (i + 6 + len > rest.size()) break;
                if (id == 0xe0) v.feed(q + 9 + q[8], len - 3 - q[8]);
                i += 6 + len;
            }
            rest.erase(rest.begin(), rest.begin() + (long long)i);
            if (at >= size) v.finish();
            continue;
        }
        if (shown == want) {
            std::vector<u32> rgba(v.shown_width * v.shown_height);
            Mpeg2::to_rgba(*p, v.width, v.shown_width, v.shown_height, rgba.data());
            render_write_png(argv[5], v.shown_width, v.shown_height, rgba.data());
        }
        shown++;
    }
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    bool ok = shown == (u32)atoi(argv[3]) && !v.errors;
    printf("%s %s: %u pictures decoded, %u shown, %u errors, %.0f per second\n", ok ? "ok  " : "FAIL", argv[2], v.pictures, shown, v.errors, shown / s);
    return !ok;
}
