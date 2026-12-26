// Native stand-in for the Ubisoft sound modules (FILEMGRD, FLOWD, BOXD).
//
// SILENT FOR NOW: nothing is mixed or sent to an audio device. Everything the
// game can observe is real, though: files are read from the disc, sample data
// is requested from the game at the rate it would be consumed, and voices end
// when their data ends. Message layouts come from the modules on the disc.
#include "runtime.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace {
// --- memory of the sound processor -------------------------------------------
constexpr u32 kBase = 0x20000, kEnd = 0x1e0000;
u8 g_mem[0x200000];
std::map<u32, u32> g_blocks;                    // address -> size

u32 alloc(u32 size) {
    size = (size + 15) & ~15u;
    if (!size || size > kEnd - kBase) return 0;
    u32 at = kBase;
    for (auto& [a, n] : g_blocks) {
        if (a - at >= size) break;
        at = a + n;
    }
    if (kEnd - at < size) { printf("sound: out of module memory for %u bytes\n", size); return 0; }
    g_blocks[at] = size;
    return at;
}
void release(u32 a) { if (a && !g_blocks.erase(a)) printf("sound: free of unknown block 0x%x\n", a); }
bool inside(u32 a, u32 n) { return a <= sizeof g_mem && n <= sizeof g_mem - a; }
struct Buffer {
    u32 at, size;
    explicit Buffer(u32 n) : at(alloc(n)), size(n) { if (!at) rt_stop("sound module memory exhausted", n, 0); }
    ~Buffer() { release(at); }
    Buffer(const Buffer&) = delete;
};

// --- calls back into the game ------------------------------------------------
constexpr u32 kGameServer = 0x204;
enum Notify { CommandDone = 0x60, PullData = 0x61, VoiceEnded = 0x62 };
using Done = std::function<void(u32 result)>;
void voice_ended(u32 token) { rpc_to_game(kGameServer, VoiceEnded, {token}, nullptr); }

struct Format { u32 type, channels, rate; u32 align; };     // align: bytes per unit over all channels
struct Source { u32 box = 0, cookie = 0; };
std::map<u32, u32> g_boxes;                     // handle -> the game's own identifier
u32 g_next = 1;

// Asks the game to fill a buffer. The answer is the number of units and an end marker.
void pull(const Source& s, const Format& f, u32 at, u32 units, std::function<void(u32, bool)> done) {
    auto box = g_boxes.find(s.box);
    if (box == g_boxes.end()) { done(0, true); return; }
    rpc_to_game(kGameServer, PullData,
                {box->second, f.type, f.channels, f.rate, 16, f.align, at, units, 1, s.cookie},
                [=](u32 r) { done(std::min(rd<u32>(r), units), rd<u32>(r + 4) != 0); });
}

// --- short sounds kept in sample memory --------------------------------------
struct Sample {
    Format format{};
    u32 bytes = 0;
    Source source;
    bool loaded = false, loops = false;
    double frames = 0;                          // length up to the end flag in the data
    std::vector<u8> data;                       // kept for the future mixer
};
struct Voice { u32 sample = 0, token = 0; double at = 0, pitch = 1; bool paused = false, ended = false; };
std::map<u32, std::shared_ptr<Sample>> g_samples;
std::map<u32, Voice> g_voices;

void measure(Sample& s) {
    // Channels are interleaved in blocks; the flags of the first one decide.
    s.frames = 0;
    s.loops = false;
    for (size_t o = 0; o + 16 <= s.data.size(); o += s.format.align) {
        s.frames += 28;
        if (u8 flags = s.data[o + 1]; flags & 1) { s.loops = flags & 2; break; }
    }
}
void preload(u32 handle, u32 event, u32 out) {
    auto it = g_samples.find(handle);
    if (it == g_samples.end()) { rpc_to_game(kGameServer, CommandDone, {event, 0, out}, nullptr); return; }
    auto s = it->second;
    auto buf = std::make_shared<Buffer>(s->bytes);
    pull(s->source, s->format, buf->at, s->bytes / s->format.align, [=](u32 units, bool) {
        s->data.assign(g_mem + buf->at, g_mem + buf->at + size_t(units) * s->format.align);
        s->loaded = units != 0;
        measure(*s);
        rpc_to_game(kGameServer, CommandDone, {event, s->loaded, out}, nullptr);
    });
}

// --- continuous streams: compressed (music, speech) and raw (videos) ---------
struct Stream {
    Format format{};
    Source source;
    bool raw = false, playing = false, paused = false, pending = false, last = false;
    u32 token = 0, channel = 0, units = 0, serial = 0, requests = 0;
    double chunk = 0, buffered = 0, clock = 0;  // all in seconds
    std::shared_ptr<Buffer> buf;
};
std::map<u32, std::shared_ptr<Stream>> g_streams;
u32 g_raw_block = 0;                            // samples produced per step of the raw mixer

void request(const std::shared_ptr<Stream>& s, u32 units) {
    s->pending = true;
    s->requests++;
    u32 serial = s->serial;
    auto buf = s->buf;                          // keeps the memory alive until the answer
    pull(s->source, s->format, buf->at, units, [=](u32 got, bool last) {
        if (serial != s->serial) return;        // stopped or restarted meanwhile
        s->pending = false;
        s->last = last || (!s->raw && got < units);
        s->buffered += s->chunk * got / s->units;
    });
}
u32 play(u32 token, u32 handle) {
    auto it = g_streams.find(handle);
    if (it == g_streams.end()) return 0;
    auto s = it->second;
    if (s->raw) {
        s->units = g_raw_block;
        s->chunk = g_raw_block / 48000.0;
    } else {
        // Buffer sizes follow the module: 8 KB scaled by the playback ratio.
        u32 pitch = std::max(1u, s->format.rate * 4096 / 48000), ratio = std::max(1u, 0xeb4 / pitch);
        s->units = 8192 / ratio / 16;
        s->chunk = s->units * 28.0 / s->format.rate;
    }
    s->serial++;
    s->token = token;
    s->channel = g_next++;
    s->playing = true;
    s->paused = s->pending = s->last = false;
    s->buffered = s->clock = 0;
    s->buf = std::make_shared<Buffer>(s->units * s->format.align * 2);
    request(s, s->raw ? s->units : s->units * 2);
    return s->channel;
}
void stop(u32 handle) {
    auto it = g_streams.find(handle);
    if (it == g_streams.end()) return;
    it->second->serial++;
    it->second->playing = false;
    it->second->buf.reset();
}
void step_stream(const std::shared_ptr<Stream>& s, double dt) {
    if (!s->playing || s->paused) return;
    s->clock += dt;
    double used = std::min(dt, s->buffered);
    s->buffered -= used;
    if (s->pending) return;
    if (s->last) {
        if (s->buffered > 0) return;
        s->playing = false;
        voice_ended(s->token);
    } else if (s->buffered < s->chunk) {        // keep one chunk ready, as the module does
        request(s, s->units);
    }
}

// --- files -------------------------------------------------------------------
struct File { u32 lba, size; };
std::map<u32, File> g_files;

u32 file_command(u32 fno, u32 m) {
    switch (fno) {
    case 1: return 0;
    case 2: {
        std::string name = rt_guest_string(m, 64);
        File f{};
        bool ok = services_find_file(name, f.lba, f.size);
        printf("sound: open '%s' -> %s\n", name.c_str(), ok ? "ok" : "MISSING");
        if (!ok) return 0;
        g_files[g_next] = f;
        return g_next++;
    }
    case 3: g_files.erase(rd<u32>(m)); return 0;
    case 4: {
        auto it = g_files.find(rd<u32>(m));
        u32 pos = rd<u32>(m + 4), to = rd<u32>(m + 8), n = rd<u32>(m + 12);
        if (it == g_files.end()) rt_stop("sound file read on an unknown handle", rd<u32>(m), 0);
        n = pos >= it->second.size ? 0 : std::min(n, it->second.size - pos);
        if (!inside(to, n)) rt_stop("sound file read outside module memory", to, n);
        if (n && !services_read_bytes(it->second.lba, pos, g_mem + to, n)) rt_stop("sound file read failed", pos, n);
        return n;
    }
    case 6: { auto it = g_files.find(rd<u32>(m)); return it == g_files.end() ? 0 : it->second.size; }
    }
    return ~0u;
}

Stream* stream(u32 handle) {
    auto it = g_streams.find(handle);
    return it == g_streams.end() ? nullptr : it->second.get();
}

bool sound_command(u32 fno, u32 m, u32& out) {
    u32 a = rd<u32>(m), b = rd<u32>(m + 4), d = rd<u32>(m + 8);
    switch (fno) {
    case 0x01: case 0x06: case 0x07: case 0x08: case 0x09: return true; // set-up, volume, reverb, mono
    case 0x02: out = alloc(a); return true;
    case 0x03: release(a); return true;
    case 0x14: g_boxes[g_next] = a; out = g_next++; return true;
    case 0x15: g_boxes.erase(a); return true;

    case 0x20: return true;
    case 0x21: {
        if (b < 1 || b > 2 || a % (b * 16)) rt_stop("unexpected sample format", a, b);
        auto s = std::make_shared<Sample>();
        s->bytes = a;
        s->format = {3, b, d, b * 16};
        g_samples[g_next] = s;
        out = g_next++;
        return true;
    }
    case 0x22:
        std::erase_if(g_voices, [&](auto& v) { return v.second.sample == a; });
        g_samples.erase(a);
        return true;
    case 0x23: if (auto it = g_samples.find(a); it != g_samples.end()) it->second->source = {b, d}; return true;
    case 0x24: preload(a, b, d); return true;
    case 0x26: return true;                     // the loop is also marked in the data
    case 0x30: {
        auto it = g_samples.find(a);
        if (it == g_samples.end() || g_voices.size() >= 48) { out = 0; return true; }
        g_voices[g_next] = {a, b, 0, rd<u16>(m + 16) / 4096.0, false, false};
        out = g_next++;
        return true;
    }
    case 0x31: g_voices.erase(a); return true;
    case 0x32: case 0x33: if (auto it = g_voices.find(a); it != g_voices.end()) it->second.paused = fno == 0x32; return true;
    case 0x35: case 0x37:
        if (auto it = g_voices.find(b); it != g_voices.end()) it->second.pitch = rd<u16>(m + (fno == 0x35 ? 12 : 8)) / 4096.0;
        return true;
    case 0x36: return true;

    case 0x40: out = 1; return true;
    case 0x50: out = 1; g_raw_block = d / 2; return true;
    case 0x41: case 0x51: {
        if (a < 1 || a > 2) rt_stop("unexpected stream format", a, b);
        auto s = std::make_shared<Stream>();
        s->raw = fno == 0x51;
        s->format = s->raw ? Format{1, a, 48000, a * 2} : Format{3, a, b, a * 16};
        g_streams[g_next] = s;
        out = g_next++;
        return true;
    }
    case 0x42: case 0x52: stop(a); g_streams.erase(a); return true;
    case 0x43: case 0x53: if (Stream* s = stream(a)) s->source = {b, d}; return true;
    case 0x44: case 0x54: out = play(a, b); return true;
    case 0x45: case 0x55: stop(a); return true;
    case 0x46: case 0x47: case 0x56: case 0x57: if (Stream* s = stream(a)) s->paused = (fno & 15) == 6; return true;
    case 0x48: case 0x58: return true;
    }
    return false;
}
} // namespace

bool sound_serve(u32 sid, u32 fno, u32 m, u32 recv, u32 rsize) {
    u32 out = 0;
    if (sid == 0x205) {
        if ((out = file_command(fno, m)) == ~0u) return false;
    } else if (sid == 0x207) {
        u32 a = rd<u32>(m);
        if (fno == 1) {}
        else if (fno == 2) out = alloc(a);
        else if (fno == 3) release(a);
        else if (fno == 4) {
            u32 from = rd<u32>(m + 4), n = rd<u32>(m + 8);
            if (!inside(a, n) || !inside(from, n)) rt_stop("sound copy outside module memory", a, n);
            memmove(g_mem + a, g_mem + from, n);
        } else return false;
    } else if (sid != 0x203 || !sound_command(fno, m, out)) return false;
    if (rsize >= 4) wr<u32>(recv, out);
    return true;
}

bool sound_dma(u32 dest, u32 src, u32 size) {
    if (dest < kBase || !inside(dest, size) || dest + size > kEnd) return false;
    for (u32 i = 0; i < size; i++) g_mem[dest + i] = rd<u8>(src + i);
    return true;
}

void sound_advance(double dt) {
    for (auto& [id, v] : g_voices) {
        if (v.paused || v.ended) continue;
        const Sample& s = *g_samples.at(v.sample);
        v.at += dt * s.format.rate * v.pitch;
        if (!s.loops && v.at >= s.frames) { v.ended = true; voice_ended(v.token); }
    }
    auto now = g_streams;                       // callbacks may add or remove streams
    for (auto& [id, s] : now) step_stream(s, dt);
}

void sound_report() {
    size_t loaded = 0, bytes = 0;
    for (auto& [id, s] : g_samples) { loaded += s->loaded; bytes += s->data.size(); }
    printf("sound (silent): %zu samples, %zu loaded, %zu bytes, %zu voices\n", g_samples.size(), loaded, bytes, g_voices.size());
    for (auto& [id, s] : g_streams)
        printf("  stream %u: %s %u ch %u Hz, %s, %.2f s, %u requests\n", id, s->raw ? "raw" : "compressed",
               s->format.channels, s->format.rate, s->playing ? "playing" : "idle", s->clock, s->requests);
}
