// Small drawn pictures (signs, letters, panels) made larger, with clean edges instead of a blur.
#pragma once
#include "guest.h"
#include <vector>
std::vector<u32> sharpen(const u32* rgba, u32 w, u32 h, u32 times);     // alpha: 128 is opaque, as on the console
