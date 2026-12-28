// The player's own camera ("camera = free" in the settings). The game's camera follows angles written into the levels.
// Here the game goes on working out its own place for the camera, and just before that place is handed to the engine's
// movement code it is replaced by one round the hero, at angles the player chooses. Walls are found with the ray test
// the levels use themselves. In scenes, in first person (R1) and while aiming at a target (R2), the game has the camera
// and the right stick as before.
#include "camera.h"

#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace {
constexpr u32 HERO = 0xCA4A98, HERO_OBJECT = 0xCA4A18, CAMERA = 0xB437D0;      // the actor and its object in the scene; the camera's actor
constexpr u32 kRay = 0x2140e0, kRayFrom = 0x6093f0, kRayAlong = 0x6093e0, kRayHit = 0x6093d0;
constexpr float kPi = 3.14159265f, kDistance = 8.6f, kNearest = 1.1f, kFromWall = 0.45f, kLow = -0.35f, kHigh = 1.2f, kStart = 0.33f, kEyes = 2.2f;

std::atomic<bool> g_on{false};
std::atomic<float> g_turn{0}, g_tilt{0};        // asked for by the player and not yet carried out
bool g_steering = false, g_stick_used = false;  // the player has the camera; and is moving the left stick
float g_stick;                                  // where it points: 0 forward, clockwise
u64 g_heard, g_moved, g_drawn;                  // when anybody last did, when a camera was last at work, and when the world was drawn
u32 g_deaf = 99;                                // pictures since the hero last listened to the stick
float g_yaw, g_pitch = kStart, g_far = kDistance, g_share;  // g_share: 0 the game's place, 1 the player's
bool g_ready, g_invert;
float g_speed = 1;
struct V { float x, y, z; };
V get(u32 a) { return {rd<float>(a), rd<float>(a + 4), rd<float>(a + 8)}; }
void put(u32 a, V v) { wr<float>(a, v.x); wr<float>(a + 4, v.y); wr<float>(a + 8, v.z); }
V g_look;                              // what is looked at; where the game's own camera would be from there
float wrap(float a) { return std::remainder(a, 2 * kPi); }

// How far one can go from there in that direction, at most `far`.
float clear_way(Ctx& c, V from, V along, float far) {
    const u32 gp = c.r[28].uw[0];
    const u32 save[] = {gp - 0x7ddc, gp - 0x7dd8, gp - 0x71cc, gp - 0x71d0, gp - 0x7b0c, gp - 0x71ec};
    u32 old[6];
    for (int i = 0; i < 6; i++) old[i] = rd<u32>(save[i]);
    const V f = get(kRayFrom), a = get(kRayAlong), h = get(kRayHit), n = get(kRayHit - 16);
    put(kRayFrom, from); put(kRayAlong, {along.x * far, along.y * far, along.z * far});
    wr<u32>(save[0], 0); wr<u32>(save[1], 0x40);            // walls only, the usual kinds
    Ctx keep = c;
    c.r[29].uw[0] -= 0x400;
    c.r[4].sd[0] = (s32)HERO_OBJECT;
    rt_dispatch(c, kRay);
    c = keep;
    const V hit = get(kRayHit);
    put(kRayFrom, f); put(kRayAlong, a); put(kRayHit, h); put(kRayHit - 16, n);
    for (int i = 0; i < 6; i++) wr<u32>(save[i], old[i]);
    if (hit.x == 0 && hit.y == 0 && hit.z == 0) return far;
    const float dx = hit.x - from.x, dy = hit.y - from.y, dz = hit.z - from.z;
    return std::min(far, std::sqrt(dx * dx + dy * dy + dz * dz));
}
}

void camera_enable(bool on) { g_on = on; }
bool camera_enabled() { return g_on; }
void camera_turn(float right, float up) { g_turn = g_turn + right; g_tilt = g_tilt + up; }
void camera_sticks(PadState& s) {
    if (!g_on || !g_steering) return;
    const auto part = [](u8 v) { return std::clamp((v - 127.5f) / 127.5f, -1.0f, 1.0f); };
    g_stick_used = s.lx != 128 || s.ly != 128;
    if (g_stick_used) g_stick = std::atan2(part(s.lx), -part(s.ly));
    if (!(s.buttons & (PadR1 | PadR2)) && (s.rx != 128 || s.ry != 128)) {           // finer near the middle; up to 170 degrees a second
        const float x = part(s.rx), y = part(s.ry), n = std::min(1.0f, std::hypot(x, y)) * 0.0495f * g_speed;
        camera_turn(x * n, g_invert ? y * n * 0.7f : -y * n * 0.7f);
        s.rx = s.ry = 128;
    }
}
void camera_options(float speed, bool invert) { g_speed = speed; g_invert = invert; }

// PAD2_ReadAnalogJoystickMarioMode has just turned the stick into a direction in the world, by the game's own camera
// and with habits of its own. The hero's turning, his speed and what the scripts are told all come from that vector.
// Forward is away from this camera instead.
void hle_camera_steer(Ctx& c) {                 // (matrix of the hero, his front)
    constexpr u32 kFromStick = 0x23d7d4, kDirection = 0x150, kWho = 0x350;     // the caller, and two of its variables
    if (!g_steering || !g_stick_used || c.r[31].uw[0] != kFromStick) return;
    const u32 sp = c.r[29].uw[0];
    if (rd<u32>(sp + kWho) != HERO_OBJECT) return;
    const float way = g_yaw + kPi - g_stick;
    put(sp + kDirection, {std::cos(way), std::sin(way), 0});
}
// The hero's script asks for the stick in every picture, now and then missing one; in scenes it does not ask at all.
void hle_camera_reads(Ctx& c) {
    g_heard = kernel_vblanks();
    if (c.r[4].uw[0] == HERO_OBJECT) g_deaf = 0;
}
// Nobody the player could move listens, while the world goes on: a scene.
// The great scenes (an enemy's entrance, the end of a fight) are films made of the engine's own figures. They bring their
// own camera, so the usual one rests meanwhile; but the engine keeps a list of them, each with its actors (next at +180,
// one that plays has +128 set).
static bool cinema() {
    const auto good = [](u32 a) { return a >= 0x100000 && a < RAM_SIZE - 0x200 && !(a & 3); };
    u32 seen = 0;
    for (u32 film = rd<u32>(0x5b0ef0); good(film) && seen < 500; film = rd<u32>(film + 12), seen++)
        for (u32 actor = rd<u32>(film); good(actor) && seen < 500; actor = rd<u32>(actor + 0x180), seen++) if (rd<u8>(actor + 0x128)) return true;
    return false;
}
void camera_picture() { g_drawn = kernel_vblanks(); }
bool camera_film() { return cinema(); }
bool camera_scene() {
    const u64 now = kernel_vblanks();
    return now - g_heard > 12 && (now - g_moved < 12 || (now - g_drawn < 12 && cinema()));
}
void hle_camera_move(Ctx& c) {                  // (camera): place at +20, wanted move at +ac, point looked at at +a0
    const u32 s = c.r[4].uw[0], record = rd<u32>(s + 12);
    const u32 matrix = rd<u32>(HERO_OBJECT + 0x20);         // side, front, top and place of the hero
    const V at = get(s + 0x20), told = get(s + 0xa0), move = get(s + 0xac), hero = get(matrix + 0x40), side = get(matrix + 0x10);
    const float behind = std::atan2(-side.x, side.y) + kPi;
    const float turn = g_turn.exchange(0), tilt = g_tilt.exchange(0);
    static const bool log = getenv("PK_CAMERA_LOG");
    const u16 held = pad_held();
    g_deaf++;
    g_moved = kernel_vblanks();
    static const bool path = getenv("PK_CAMERA_PATH");      // tests: where it is in every picture, and what it is told to look at
    if (path) printf("path %llu: %.3f %.3f %.3f looks at %.3f %.3f %.3f hero %.3f %.3f %.3f share %.2f held %x flags %x front %.3f %.3f %.3f\n", (unsigned long long)g_moved, at.x, at.y, at.z, told.x, told.y, told.z, hero.x, hero.y, hero.z, g_share, held & (PadR1 | PadR2), rd<u16>(record + 0x70), rd<float>(rd<u32>(rd<u32>(rd<u32>(CAMERA + 4) + 12) + 0x24) + 0x20), rd<float>(rd<u32>(rd<u32>(rd<u32>(CAMERA + 4) + 12) + 0x24) + 0x24), rd<float>(rd<u32>(rd<u32>(rd<u32>(CAMERA + 4) + 12) + 0x24) + 0x28));
    const bool mine = g_on && rd<u32>(record + 0x68) == HERO_OBJECT && !(held & (PadR1 | PadR2)) && g_deaf <= 4 && scene_playing();
    const V eyes{hero.x, hero.y, hero.z + kEyes}, to{at.x + move.x, at.y + move.y, at.z + move.z};
    const auto apart = [](V a, V b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); };
    const auto mix = [](V a, V b, float k) { return V{a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k}; };
    const auto ease = [](float k) { return k * k * (3 - 2 * k); };
    static V seen, before, off;                  // looked at in the last picture; where the game wanted to be then; still between this camera and its usual place
    static float off_far, off_pitch, settled = 1;
    const V last_look = seen, last_to = before;
    before = to;
    seen = told;
    bool fresh = false;
    if (mine && !g_ready) {
        // Back from aiming, from first person or from a scene. The view stays as it is and from there moves behind the hero.
        // After a cut to somewhere else there is nothing to move from.
        g_look = eyes;
        g_far = kDistance;
        const V back = get(rd<u32>(rd<u32>(rd<u32>(CAMERA + 4) + 12) + 0x24) + 0x20), front{-back.x, -back.y, -back.z};    // where it really looks
        const bool near_ = apart(at, eyes) < 20 && apart(front, {}) > 0.9f && apart(front, {}) < 1.1f;
        const V from = near_ ? at : to;
        const float ahead = std::max(1.0f, apart(at, eyes));
        const V look = near_ ? V{at.x + front.x * ahead, at.y + front.y * ahead, at.z + front.z * ahead} : told;
        const float flat = std::hypot(from.x - look.x, from.y - look.y), pitch = std::atan2(from.z - look.z, std::max(flat, 0.01f));
        g_yaw = flat <= 0.1f ? behind : std::atan2(from.y - look.y, from.x - look.x);
        g_pitch = std::clamp(pitch, near_ ? kLow : 0.0f, 0.8f);
        settled = near_ ? 0.0f : 1.0f;
        off = {look.x - eyes.x, look.y - eyes.y, look.z - eyes.z};
        off_far = apart(from, look);
        off_pitch = pitch - g_pitch;
        g_share = 1;
        fresh = true;
    }
    // A scene begins with a cut, and the game measures from the camera's new place where to put what it shows (the green
    // picture of an enemy). So the camera is there at once.
    const bool scene = !mine && (g_deaf > 4 || !scene_playing()), cut = scene && (apart(to, last_to) > 1 || apart(told, hero) > 6);
    g_ready = g_steering = mine;
    if (!mine) {
        // The game's camera for aiming first goes up behind the hero and then down: followed softly, more closely every picture.
        g_share = !g_on || cut ? 0 : std::max(0.0f, g_share - 0.025f);
        if (g_share <= 0) return;
        const float near_ = 0.04f + 0.96f * (1 - g_share);
        const V place = mix(at, to, near_);
        seen = mix(last_look, told, near_);
        put(s + 0xa0, seen);
        put(s + 0xac, {place.x - at.x, place.y - at.y, place.z - at.z});
        wr<u16>(record + 0x70, rd<u16>(record + 0x70) | 0x0f);
        return;
    }
    // The game follows the hero slowly. Here quickly on the ground, less so up and down, so that jumps stay calm.
    const float jump = std::fabs(hero.x - g_look.x) + std::fabs(hero.y - g_look.y) + std::fabs(hero.z - g_look.z);
    const float near_ = jump > 15 ? 1.0f : 0.4f, up = jump > 15 ? 1.0f : std::fabs(eyes.z - g_look.z) > 1.5f ? 0.35f : 0.16f;   // 15: carried to another place
    g_look.x += (hero.x - g_look.x) * near_; g_look.y += (hero.y - g_look.y) * near_; g_look.z += (eyes.z - g_look.z) * up;
    if (jump > 15) settled = 1;
    g_yaw = wrap(g_yaw - turn);
    g_pitch = std::clamp(g_pitch - tilt, kLow, kHigh);
    settled = std::min(1.0f, settled + 1 / 45.0f);
    const float rest = 1 - ease(settled), pitch = g_pitch + off_pitch * rest;
    const V out{std::cos(g_yaw) * std::cos(pitch), std::sin(g_yaw) * std::cos(pitch), std::sin(pitch)};
    const float room = std::max(kNearest, clear_way(c, g_look, out, kDistance + kFromWall) - kFromWall);
    g_far = room < g_far || fresh ? room : std::min(room, g_far + 0.12f);        // at once in front of a wall, gently back
    if (fresh) off_far -= g_far;
    const V look{g_look.x + off.x * rest, g_look.y + off.y * rest, g_look.z + off.z * rest};
    const float far = g_far + off_far * rest;
    const V want{look.x + out.x * far, look.y + out.y * far, look.z + out.z * far};
    // Close to a wall the camera looks lower, or the hero would leave the picture at the bottom.
    const float low = (1 - std::min(1.0f, g_far / kDistance)) * 1.1f * (1 - rest);
    seen = {look.x, look.y, look.z - low};
    put(s + 0xa0, seen);
    put(s + 0xac, {want.x - at.x, want.y - at.y, want.z - at.z});
    wr<u16>(record + 0x70, rd<u16>(record + 0x70) | 0x0f);  // straight to that place and direction: no limit, no inertia
    static u32 n = 0;
    if (log && n++ % 15 == 0) printf("camera: mine %.1f %.1f far %.2f, theirs %.1f; hero faces %.1f at %.2f %.2f\n", g_yaw * 57.3f, g_pitch * 57.3f, g_far, std::atan2(to.y - told.y, to.x - told.x) * 57.3f, (behind - kPi) * 57.3f, hero.x, hero.y);
}
void camera_ages(u64& moved, u64& heard, u64& drawn) { const u64 now = kernel_vblanks(); moved = now - g_moved; heard = now - g_heard; drawn = now - g_drawn; }
