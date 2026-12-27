// What the enabled mods put in place of the disc's contents while the game runs.
#pragma once
#include "guest.h"
#include <filesystem>
#include <string>
#include <vector>

void mods_open(const std::filesystem::path& root, bool dump);   // dump: write originals to cache/dump
const std::filesystem::path* mods_file(const std::string& path);                // "GAMEBIN/FIX.LVL", in capitals
std::vector<std::string> mods_files();                          // every disc file that is replaced
u64 mods_key(const void* data, size_t bytes);
// Colours as the renderer wants them: alpha 128 is solid. True when w, h and rgba were replaced.
bool mods_texture(u64 key, u32& w, u32& h, std::vector<u32>& rgba);
bool mods_sound(const char* kind, u64 key, u32& rate, std::vector<s16>& stereo);  // kind: "sounds" or "music"
void mods_dump_sound(const char* kind, u64 key, u32 rate, const std::vector<s16>& stereo);
bool mods_dumping();
void mods_report();