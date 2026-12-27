// "--picture <map> <picture number> <folder>": runs the game unseen, as fast as it can, saves one view of that map and
// the textures it met, and ends. The launcher makes its pictures this way from the player's own disc.
#pragma once
#include <filesystem>
#include <string>

int make_picture(const std::filesystem::path& root, const std::string& map, unsigned long long number, const std::filesystem::path& folder);
