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
    // While a target is held (R2) the game takes a push of the right stick for "the next one", as often as it is pushed.
    // A swipe of the mouse to the left or right becomes one push, however long it is: the next needs a short rest of the
    // hand, or a swipe back. What the hand was doing when the target was taken does not count.
    void flick(u8& rx, u8& ry, bool first) {
        rx = ry = 128;
        const float d = x;
        forget();
        if (first) { push = 0; since = 100; quiet = 0; sum = back = 0; ready = false; way = 0; }
        since++;
        quiet = std::fabs(d) < 0.15f ? quiet + 1 : 0;
        if (quiet >= 5 && since > 10) { ready = true; sum = back = 0; }
        if (!ready && way && since > 10) {              // turned round
            back = std::max(0.0f, back * 0.9f - d * (float)way);
            if (back >= 3) { ready = true; sum = -back * (float)way; }
        }
        if (ready) {
            sum = sum * 0.9f + d;
            if (std::fabs(sum) >= 3) { way = sum > 0 ? 1 : -1; push = 6; since = 0; ready = false; sum = back = 0; }
        }
        if (push > 0) { push--; rx = way > 0 ? 255 : 0; }
    }
    static float turned(u8 stick) {                 // what a position of the stick does in one picture
        const int d = std::abs((int)stick - 128);
        return (stick < 128 ? -1.0f : 1.0f) * (d >= 125 ? 2.6f : d >= 108 ? 1.5f : d >= 84 ? 0.5f : d >= 64 ? 0.1f : 0.0f);
    }
private:
    float x = 0, y = 0, sum = 0, back = 0;
    int push = 0, since = 100, quiet = 0, way = 0;      // way: of the last push, 1 right, -1 left
    bool ready = false;
    static u8 coin(float& left) {
        left = std::clamp(left, -20.0f, 20.0f);     // a jerk does not go on turning for long
        const float a = std::fabs(left);
        const u8 d = a >= 2.6f ? 127 : a >= 1.5f ? 116 : a >= 0.5f ? 96 : a >= 0.1f ? 72 : 0;
        const u8 stick = d == 0 ? 128 : left > 0 ? (u8)(128 + d) : (u8)(d == 127 ? 0 : 128 - d);
        left -= turned(stick);
        return stick;
    }
};
