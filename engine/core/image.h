// Pictures and sounds from ordinary files (Windows' own decoders, and a small WAV reader).
#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>
namespace pk {
bool load_image(const std::filesystem::path& p, uint32_t& w, uint32_t& h, std::vector<uint32_t>& rgba);     // PNG, JPEG, BMP...
bool save_image(const std::filesystem::path& p, uint32_t w, uint32_t h, const uint32_t* rgba);              // PNG
bool load_wav(const std::filesystem::path& p, uint32_t& rate, std::vector<int16_t>& stereo);                // 8 or 16 bits
bool save_wav(const std::filesystem::path& p, uint32_t rate, const int16_t* stereo, size_t frames);
}