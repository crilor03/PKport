#pragma once
#include <filesystem>
#include <map>
#include <string>
// Pictures of the player's own buttons, in place of the PlayStation ones in the game's lettering.
struct PromptNames {
    std::map<std::string, std::string> keys;        // console button or direction -> name of the key
    std::map<std::string, std::string> pad;         // console button -> name of the controller's button (SDL's names)
    std::map<std::string, int> mouse;               // console button -> 0 left, 1 middle, 2 right
};
enum class Prompts { Console, Xbox, Keyboard, Mouse };      // Mouse: the keyboard, with the mouse where it has the button
void prompts_make(const std::filesystem::path& art, const PromptNames& names, bool italian, const std::string& test_folder);
void prompts_skip_sign(Prompts set);            // often: "hold to skip" with its ring, while there is something to skip; and the dark over a scene that is hurried on
