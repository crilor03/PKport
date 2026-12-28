// Interfaces shared by the native runtime sources.
#pragma once
#include "guest.h"

#include <filesystem>
#include <functional>
#include <initializer_list>
#include <string>

[[noreturn]] void rt_stop(const char* why, u32 a, u32 b);
double kernel_idle_ms();
bool kernel_waiting();                        // asked at a vertical blank: is the game between two pictures?
void kernel_pause();                          // about a millisecond of game time
void rt_float_mode();                         // the console's rounding rules, for the calling thread
void rt_count_syscall(s32 n);
u32 rt_timer0_period();                          // compare value, or 0 while the timer is off
void rt_check_time();
void rt_on_stop(void (*fn)(const char* why));
bool rt_load_game(const std::filesystem::path& executable, int seconds); // maps the game image and starts the clock
bool rt_first_map(const std::string& name);      // development aid: start in this map instead of the menu
std::string rt_guest_string(u32 a, size_t limit = 512);

void kernel_boot(void (*body)(Ctx&));
void kernel_poll();
u64 kernel_vblanks();
u32 kernel_current_thread();

void kernel_on_vblank(void (*fn)(u64 count));
void kernel_set_speed(double factor);            // zero: as fast as possible, without losing pictures
void kernel_busy();                              // a long computation without waiting
double kernel_seconds();
void kernel_wake(u32 thread);
void kernel_dma_done(u32 channel);
void kernel_sleep();

bool services_open_disc(const std::filesystem::path& path);
void services_on_text(void (*fn)(const std::string&)); // the game's own log messages
void world_distance(float times);                // how far away things keep moving: times the console's distance, 0 for no limit
bool services_in_menu();                         // the map with the menus is the one loaded, or none yet
bool services_loading(u64 now);                  // the disc was read during the last few pictures
bool services_find_file(const std::string& path, u32& lba, u32& size);
bool services_read_bytes(u32 lba, u32 offset, u8* out, u32 size);
// Queues a call to a service the game registered. It runs on the game's own
// service thread; done receives the address of the answer.
void rpc_to_game(u32 service, u32 fno, std::initializer_list<u32> args, std::function<void(u32)> done);

bool sound_serve(u32 sid, u32 fno, u32 msg, u32 recv, u32 rsize);
bool sound_dma(u32 dest, u32 src, u32 size);
void sound_advance(double seconds);
bool sound_quiet();
void kernel_hurry(int fields);               // 0: normal. Otherwise runs ahead without waiting, with so many fields for each picture
bool kernel_hurried();
void sound_report();
u32 sound_memory_used();
void sound_set_output(void (*sink)(const s16* stereo, u32 frames)); // 48 kHz
void sound_set_volume(float master, float music, float effects);
void sound_video(const u8* adpcm, size_t bytes);  // stereo at 22050 Hz; null ends the video's sound
void video_enable(bool on);

bool memcard_writing();                         // a save is on its way to the disk
bool memcard_open_folder(const std::filesystem::path& path);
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
void pad_read(PadState& s);                     // what the player is pressing right now
u16 pad_held();                          // the buttons the game has been told of last
void pad_vblank();
bool pad_dma(u32 dest, u32 src, u32 size);
bool pad_serve(u32 msg, u32 recv, u32 rsize);
