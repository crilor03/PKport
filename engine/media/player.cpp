// Plays the game's .PSS videos with the native decoder.
#include "frontend.h"
#include "mpeg2.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace {
bool g_enabled = true;

class Demuxer {
public:
    Demuxer(u32 lba, u32 size, u32 track) : lba_(lba), size_(size), track_(track), chunk_(256 << 10) {}
    bool more(Mpeg2& v) {
        if (at_ >= size_) return false;
        u32 n = std::min<u32>((u32)chunk_.size(), size_ - at_);
        if (!services_read_bytes(lba_, at_, chunk_.data(), n)) { at_ = size_; v.finish(); return false; }
        at_ += n;
        rest_.insert(rest_.end(), chunk_.begin(), chunk_.begin() + n);
        size_t i = 0;
        while (i + 14 < rest_.size()) {
            const u8* q = &rest_[i];
            u32 id = q[3];
            if (q[0] || q[1] || q[2] != 1 || id == 0xb9) { at_ = size_; break; }
            if (id == 0xba) { i += 14 + (q[13] & 7); continue; }
            u32 len = q[4] << 8 | q[5];
            if (i + 6 + len > rest_.size()) break;
            u32 head = 3 + q[8];
            if (id == 0xe0 && len > head) v.feed(q + 6 + head, len - head);
            // Sound packets carry FF 90 00 <track>, then interleaved stereo ADPCM at 22050 Hz.
            if (id == 0xbd && len > head + 4 && q[6 + head] == 0xff && q[7 + head] == 0x90 && q[9 + head] == track_)
                audio_.insert(audio_.end(), q + 10 + head, q + 6 + len);
            i += 6 + len;
        }
        rest_.erase(rest_.begin(), rest_.begin() + (long long)std::min(i, rest_.size()));
        size_t whole = audio_.size() / 32 * 32;
        if (whole) { sound_video(audio_.data(), whole); audio_.erase(audio_.begin(), audio_.begin() + (long long)whole); }
        if (at_ >= size_) v.finish();
        return true;
    }
private:
    u32 lba_, size_, track_, at_ = 0;
    std::vector<u8> chunk_, rest_, audio_;
};
} // namespace

void video_enable(bool on) { g_enabled = on; }

// Original: plays the video chosen before, or the one named by the first argument.
void hle_play_video(Ctx& c) {
    u32 name = c.r[4].uw[0];
    if (!name) name = rd<u32>(rd<u32>(0x7ac16c) + rd<u8>(0x7ac174) * 8 + 4);
    std::string file = "\\" + rt_guest_string(name);
    // The game's own function turns the chosen language into a sound track number.
    rt_dispatch(c, 0x1da8a0);
    u32 track = c.r[2].uw[0], lba = 0, size = 0;
    c.r[2].sd[0] = 0;
    if (!g_enabled) { printf("video: '%s' skipped on request\n", file.c_str()); return; }
    if (!services_find_file(file, lba, size)) { printf("video: '%s' not found\n", file.c_str()); return; }
    Demuxer demux(lba, size, track);
    Mpeg2 v;
    std::vector<u32> rgba;
    double start = kernel_seconds();
    u32 shown = 0, late = 0;
    bool released = false, skipped = false;
    scene_hold(true);
    gfx_finish();
    while (!skipped) {
        const Mpeg2::Picture* p = v.next();
        if (!p) { if (!demux.more(v)) break; continue; }
        double due = start + shown++ / 30.0;
        while (kernel_seconds() < due) {
            kernel_poll();
            kernel_pause();
            PadState s;
            pad_read(s);
            bool press = s.buttons & (PadStart | PadCross | PadCircle | PadSquare | PadTriangle);
            if (!press) released = true;
            else if (released) { skipped = true; break; }
        }
        if (kernel_seconds() > due + 0.1) { late++; if (shown % 8) continue; }
        rgba.resize(v.shown_width * v.shown_height);
        Mpeg2::to_rgba(*p, v.width, v.shown_width, v.shown_height, rgba.data());
        gfx_finish();
        Frame f;
        f.image = std::move(rgba); f.image_w = v.shown_width; f.image_h = v.shown_height;
        f.time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        render_submit(std::move(f));
    }
    sound_video(nullptr, 0);
    scene_hold(false);
    printf("video: '%s' track %u, %u pictures, %u late, %u errors%s\n", file.c_str(), track, shown, late, v.errors, skipped ? ", stopped by the player" : "");
}
