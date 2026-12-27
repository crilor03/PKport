// The mouse, for the one thing it suits in this game: aiming, while R1 is held (the free camera has its own way).
// It turns at four fixed speeds, whatever the stick says in between (measured: 0.1, 0.5, 1.5 and 2.6 degrees
// per picture). The movement of the hand is paid out in those coins, so that the view turns as far as it asked.
#pragma once
#include "guest.h"
#include <algorithm>
#include <cmath>

class MouseAim {
public:
    void moved(float right, float down) { x += right; y += down; }
    void forget() { x = y = 0; }
    // degrees still to turn become positions of the stick for this picture
    void pay(u8& rx, u8& ry) { rx = coin(x); ry = coin(y); }
    static float turned(u8 stick) {                 // what a position of the stick does in one picture
        const int d = std::abs((int)stick - 128);
        return (stick < 128 ? -1.0f : 1.0f) * (d >= 125 ? 2.6f : d >= 108 ? 1.5f : d >= 84 ? 0.5f : d >= 64 ? 0.1f : 0.0f);
    }
private:
    float x = 0, y = 0;
    static u8 coin(float& left) {
        left = std::clamp(left, -20.0f, 20.0f);     // a jerk does not go on turning for long
        const float a = std::fabs(left);
        const u8 d = a >= 2.6f ? 127 : a >= 1.5f ? 116 : a >= 0.5f ? 96 : a >= 0.1f ? 72 : 0;
        const u8 stick = d == 0 ? 128 : left > 0 ? (u8)(128 + d) : (u8)(d == 127 ? 0 : 128 - d);
        left -= turned(stick);
        return stick;
    }
};
