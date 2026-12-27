// Notifications over the running game: drawn like the launcher, one after the other, on a thread of their own.
#pragma once
#include "ra.h"

void popups_open(const std::filesystem::path& root, bool italian);
void popups_add(const pk::ra::Popup& p);    // from any thread; returns at once
