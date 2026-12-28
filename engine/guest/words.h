// The game's helper names some buttons in words: "R2 button", "right analog stick". For a player with other buttons
// those words give way to the pictures of the player's own ones.
#pragma once
#include <string>
void words_use(bool pictures, const std::string& start_key);    // start_key: the key that is Start, or nothing to leave that word
void words_vblank();                            // once a field: puts the words in place as soon as the game has loaded its texts
