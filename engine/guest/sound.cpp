// Native stand-in for the Ubisoft sound modules (FILEMGRD, FLOWD, BOXD).
//
// Files are read from the disc, sample data is requested from the game at the
// rate it is consumed, and voices end when their data ends. Everything is mixed
// to 48 kHz stereo, with the sound chip's own decoding and interpolation (voice.h).
// The game never uses the chip's reverb: no place in its program sends commands 7 and 8.
// Message layouts come from the modules on the disc.
#include "mod_layer.h"
#include "runtime.h"
#include "voice.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace {
// --- memory of the sound processor -------------------------------------------
// Larger than the console's 2 MB, so that long sessions cannot run out through fragmentation.
constexpr u32 kBase = 0x400000, kEnd = 0xc00000;
u8 g_mem[0xc00000];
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

// --- sound data --------------------------------------------------------------
float g_core[2] = {1, 1}, g_user_master = 1, g_user_music = 1, g_user_effects = 1;
bool g_mono;
u32 g_stream_core;
void (*g_sink)(const s16*, u32);
struct Gain { float l = 1, r = 1; };
Gain gain(u32 at) { return {rd<s16>(at) / 16384.0f, rd<s16>(at + 2) / 16384.0f}; }

// In mono the module gives both sides the mean of the two volumes; a stereo sound is two voices, so its halves add up.
void add_sound(std::vector<float>& out, size_t i, s32 l, s32 r, Gain g, u32 channels) {
    if (g_mono) {
        const float both = (float)(channels == 2 ? l + r : l) * (g.l + g.r) / 2;
        out[i * 2] += both; out[i * 2 + 1] += both;
    } else { out[i * 2] += (float)l * g.l; out[i * 2 + 1] += (float)r * g.r; }
}

struct Queue {                                              // stereo sound waiting to be heard
    std::vector<s16> pcm;
    double at = 0;
    void add(s16 l, s16 r) { pcm.push_back(l); pcm.push_back(r); }
    // voice: played by a voice of the chip; otherwise already at 48 kHz.
    void mix(std::vector<float>& out, double step, Gain g, bool voice, u32 channels) {
        size_t have = pcm.size() / 2;
        for (size_t i = 0; i < out.size() / 2; i++, at += step) {
            size_t k = (size_t)at;
            if (k + (voice ? 3 : 0) >= have) break;
            const s16* p = &pcm[k * 2];
            if (voice) add_sound(out, i, voice_between(p[0], p[2], p[4], p[6], at - (double)k), voice_between(p[1], p[3], p[5], p[7], at - (double)k), g, channels);
            else add_sound(out, i, p[0], p[1], g, channels);
        }
        size_t used = std::min((size_t)at, have ? have - 1 : 0);
        if (used > 8192) { pcm.erase(pcm.begin(), pcm.begin() + (long long)used * 2); at -= (double)used; }
    }
};
void decode(const u8* p, size_t bytes, u32 channels, History* h, Queue& q) {
    s16 a[28], b[28];
    for (size_t o = 0; o + 16 * channels <= bytes; o += 16 * channels) {
        decode_block(p + o, h[0], a);
        if (channels == 2) decode_block(p + o + 16, h[1], b);
        for (int i = 0; i < 28; i++) q.add(a[i], channels == 2 ? b[i] : a[i]);
    }
}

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
    double frames = 0, loop_start = 0;          // length up to the end flag in the data
    std::vector<u8> data;
    std::vector<s16> pcm;                       // stereo
};
struct Voice { u32 sample = 0, token = 0; double at = 0; u32 pitch = 0x1000; bool paused = false, ended = false, again = false; Gain gain; u32 core = 0; };
std::map<u32, std::shared_ptr<Sample>> g_samples;
std::map<u32, Voice> g_voices;
u32 g_most_voices, g_refused;

void measure(Sample& s) {
    // Channels are interleaved in blocks; the flags of the first one decide.
    s.frames = 0;
    s.loops = false;
    for (size_t o = 0; o + 16 <= s.data.size(); o += s.format.align) {
        u8 flags = s.data[o + 1];
        if (flags & 4) s.loop_start = s.frames;
        s.frames += 28;
        if (flags & 1) { s.loops = flags & 2; break; }
    }
    Queue q;
    History h[2];
    decode(s.data.data(), s.data.size(), s.format.channels, h, q);
    s.pcm = std::move(q.pcm);
    if (!s.data.empty()) {                      // another recording from a mod, or a copy for people who make them
        const u64 key = mods_key(s.data.data(), s.data.size());
        if (mods_dumping()) mods_dump_sound("sounds", key, s.format.rate, s.pcm);
        if (mods_sound("sounds", key, s.format.rate, s.pcm)) { s.frames = (double)(s.pcm.size() / 2); s.loop_start = 0; }
    }
    s.pcm.resize((size_t)s.frames * 2 + 2);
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
    double step = 1;                            // samples per sample of the output
    std::shared_ptr<Buffer> buf;
    Queue queue;
    History history[2];
    Gain gain;
    bool known = false;                         // looked up among the mods
    std::vector<s16> other;                     // stereo sound of a mod, at the rate of the stream
    size_t other_at = 0;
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
        const u8* p = g_mem + buf->at;
        if (!s->raw && !s->known && got * s->format.align >= 2048) {    // music is known by its first 2 KB
            s->known = true;
            const u64 key = mods_key(p, 2048);
            u32 rate = 0;
            std::vector<s16> in;
            if (mods_dumping()) printf("music: %016llx, %u channels, %u Hz\n", (unsigned long long)key, s->format.channels, s->format.rate);
            if (mods_sound("music", key, rate, in)) {
                const double step = (double)rate / s->format.rate;
                for (double t = 0; (size_t)t + 1 < in.size() / 2; t += step) {
                    const size_t n = (size_t)t;
                    const float f = (float)(t - (double)n);
                    for (size_t c = 0; c < 2; c++) s->other.push_back((s16)(in[n * 2 + c] * (1 - f) + in[n * 2 + 2 + c] * f));
                }
            }
        }
        if (!s->raw && !s->other.empty()) {     // lasts as long as the original; starts again if it is shorter
            for (u32 i = 0; i < got * 28; i++, s->other_at = (s->other_at + 1) % (s->other.size() / 2)) s->queue.add(s->other[s->other_at * 2], s->other[s->other_at * 2 + 1]);
        }
        else if (!s->raw) decode(p, size_t(got) * s->format.align, s->format.channels, s->history, s->queue);
        else for (u32 i = 0; i < got; i++) {
            s16 v[2];
            memcpy(v, p + i * s->format.align, s->format.align);
            s->queue.add(v[0], s->format.channels == 2 ? v[1] : v[0]);
        }
    });
}
u32 play(u32 token, u32 handle) {
    auto it = g_streams.find(handle);
    if (it == g_streams.end()) return 0;
    auto s = it->second;
    if (s->raw) {
        s->units = g_raw_block;
        s->chunk = g_raw_block / 48000.0;
        s->step = 1;
    } else {
        // Buffer sizes follow the module: 8 KB scaled by the playback ratio.
        u32 pitch = std::max(1u, s->format.rate * 4096 / 48000), ratio = std::max(1u, 0xeb4 / pitch);
        s->units = 8192 / ratio / 16;
        s->step = 0xeb4 / ratio / 4096.0;           // the chip's steps are 1/4096
        s->chunk = s->units * 28.0 / (s->step * 48000);
    }
    s->serial++;
    s->token = token;
    s->channel = g_next++;
    s->playing = true;
    s->paused = s->pending = s->last = false;
    s->buffered = s->clock = 0;
    s->queue = {};
    s->known = false;
    s->other.clear();
    s->other_at = 0;
    s->history[0] = s->history[1] = {};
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
    case 0x01: case 0x07: case 0x08: return true; // set-up and reverb
    case 0x06: { Gain g = gain(m + 4); g_core[a & 1] = (g.l + g.r) / 2; return true; }
    case 0x09: g_mono = a; return true;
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
        if (it == g_samples.end()) { out = 0; return true; }
        // Of the 24 voices of a core the module keeps one for itself on the first, and six for streams on the second.
        u32 busy = it->second->format.channels;
        for (auto& [id, v] : g_voices) if (!v.ended && v.core == (d & 1)) if (auto k = g_samples.find(v.sample); k != g_samples.end()) busy += k->second->format.channels;
        g_most_voices = std::max(g_most_voices, busy);
        if (busy > (d & 1 ? 18u : 23u)) { g_refused++; out = 0; return true; }
        g_voices[g_next] = {a, b, 0, rd<u16>(m + 16), false, false, false, gain(m + 12), d & 1};
        out = g_next++;
        return true;
    }
    case 0x31: g_voices.erase(a); return true;
    case 0x32: case 0x33: if (auto it = g_voices.find(a); it != g_voices.end()) it->second.paused = fno == 0x32; return true;
    case 0x35: case 0x37:
        if (auto it = g_voices.find(b); it != g_voices.end()) {
            it->second.pitch = rd<u16>(m + (fno == 0x35 ? 12 : 8));
            if (fno == 0x35) it->second.gain = gain(m + 8);
        }
        return true;
    case 0x36: if (auto it = g_voices.find(a); it != g_voices.end()) it->second.gain = gain(m + 4); return true;

    case 0x40: out = 1; g_stream_core = rd<u32>(m + 12) & 1; return true;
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
    case 0x44: case 0x54:
        out = play(a, b);
        if (Stream* s = stream(b)) { s->gain = gain(m + 8); if (s->raw) { s->gain.l /= 2; s->gain.r /= 2; } }
        return true;
    case 0x45: case 0x55: stop(a); return true;
    case 0x46: case 0x47: case 0x56: case 0x57: if (Stream* s = stream(a)) s->paused = (fno & 15) == 6; return true;
    case 0x48: case 0x58:
        if (Stream* s = stream(a)) { s->gain = gain(m + 4); if (s->raw) { s->gain.l /= 2; s->gain.r /= 2; } }
        return true;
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

static Queue g_video;
static History g_video_history[2];
void sound_video(const u8* p, size_t bytes) {
    if (!p) { g_video = {}; g_video_history[0] = g_video_history[1] = {}; return; }
    decode(p, bytes, 2, g_video_history, g_video);
}
void sound_set_output(void (*sink)(const s16*, u32)) { g_sink = sink; }
void sound_set_volume(float master, float music, float effects) { g_user_master = master; g_user_music = music; g_user_effects = effects; }

static void mix(Voice& v, const Sample& s, std::vector<float>& out) {
    const double step = std::min(s.format.rate * v.pitch / 48000, 0x3fffu) / 4096.0;
    const float k = g_core[v.core] * g_user_effects;
    const Gain g{v.gain.l * k, v.gain.r * k};
    const s64 end = (s64)s.frames, start = (s64)s.loop_start;
    const bool loops = s.loops && end > start;
    auto sample = [&](s64 n, int c) -> s32 {                // before the beginning and after the end there is silence, or the other end of the loop
        if (loops && v.again && n < start) n += end - start;
        if (n >= end) { if (!loops) return 0; n = start + (n - start) % (end - start); }
        return n < 0 ? 0 : s.pcm[(size_t)n * 2 + (size_t)c];
    };
    for (size_t i = 0; i < out.size() / 2; i++, v.at += step) {
        if (v.at >= s.frames) {
            if (!loops) { v.ended = true; return; }
            v.at = s.loop_start + std::fmod(v.at - s.loop_start, s.frames - s.loop_start);
            v.again = true;
        }
        const s64 n = (s64)v.at;
        const double where = v.at - (double)n;
        s32 x[2];
        if (n > start && n + 2 < end) {
            const s16* p = &s.pcm[(size_t)(n - 1) * 2];
            for (int c = 0; c < 2; c++) x[c] = voice_between(p[c], p[2 + c], p[4 + c], p[6 + c], where);
        } else for (int c = 0; c < 2; c++) x[c] = voice_between(sample(n - 1, c), sample(n, c), sample(n + 1, c), sample(n + 2, c), where);
        add_sound(out, i, x[0], x[1], g, s.format.channels);
    }
}
void sound_advance(double dt) {
    static double owed = 0;
    owed += std::min(dt, 0.1) * 48000;
    u32 frames = (u32)owed;
    if (frames < 192) return;                   // work in steps of at least four milliseconds
    owed -= frames;
    static std::vector<float> out;
    static std::vector<s16> pcm;
    out.assign(frames * 2, 0.0f);
    for (auto& [id, v] : g_voices) {
        if (v.paused || v.ended) continue;
        const Sample& s = *g_samples.at(v.sample);
        if (s.pcm.size() < 4) v.ended = true; else mix(v, s, out);
        if (v.ended) voice_ended(v.token);
    }
    static std::vector<std::shared_ptr<Stream>> now; // callbacks may add or remove streams
    now.clear();
    for (auto& [id, s] : g_streams) now.push_back(s);
    for (auto& s : now) {
        if (s->playing && !s->paused) {
            float k = g_core[g_stream_core] * g_user_music;
            s->queue.mix(out, s->step, {s->gain.l * k, s->gain.r * k}, !s->raw, s->format.channels);
        }
        step_stream(s, frames / 48000.0);
    }
    g_video.mix(out, 22050 / 48000.0, {g_user_music, g_user_music}, true, 2);
    pcm.resize(out.size());
    for (u32 i = 0; i < frames; i++) {
        float l = out[i * 2] * g_user_master, r = out[i * 2 + 1] * g_user_master;
        pcm[i * 2] = (s16)std::clamp(l, -32768.0f, 32767.0f);
        pcm[i * 2 + 1] = (s16)std::clamp(r, -32768.0f, 32767.0f);
    }
    if (g_sink && !kernel_hurried()) g_sink(pcm.data(), frames);
}
bool sound_quiet() {
    for (auto& [id, v] : g_voices) if (!v.ended && !v.paused) return false;
    for (auto& [id, s] : g_streams) if (s->playing && !s->paused) return false;
    return true;
}
u32 sound_memory_used() { u32 n = 0; for (auto& [a, size] : g_blocks) n += size; return n; }
void sound_report() {
    size_t loaded = 0, bytes = 0, used = 0;
    for (auto& [a, n] : g_blocks) used += n;
    printf("sound memory: %zu bytes in %zu blocks\n", used, g_blocks.size());
    for (auto& [id, s] : g_samples) { loaded += s->loaded; bytes += s->data.size(); }
    printf("sound: %zu samples, %zu loaded, %zu bytes, %zu voices\n", g_samples.size(), loaded, bytes, g_voices.size());
    printf("sound: at most %u voices at once, %u refused\n", g_most_voices, g_refused);
    for (auto& [id, s] : g_streams)
        printf("  stream %u: %s %u ch %u Hz, %s, %.2f s, %u requests\n", id, s->raw ? "raw" : "compressed",
               s->format.channels, s->format.rate, s->playing ? "playing" : "idle", s->clock, s->requests);
}
