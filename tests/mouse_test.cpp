// The mouse's arithmetic: whatever the hand asks for is paid out in the few speeds the game knows.
#include "mouse.h"
#include <cstdio>

int main() {
    int checks = 0, bad = 0;
    auto check = [&](bool ok, const char* what) { checks++; bad += !ok; printf("%s %s\n", ok ? "ok   " : "FAIL ", what); };
    for (float wanted : {0.4f, 3.0f, -7.3f, 15.0f}) {
        MouseAim m;
        m.moved(wanted, -wanted);
        float x = 0, y = 0;
        int last = 0;
        for (int i = 0; i < 60; i++) { u8 a, b; m.pay(a, b); x += MouseAim::turned(a); y += MouseAim::turned(b); if (a != 128) last = i; }
        char t[80];
        snprintf(t, sizeof t, "%.1f degrees asked, %.1f turned in %d pictures", wanted, x, last + 1);
        check(std::fabs(x - wanted) < 0.11f && std::fabs(y + wanted) < 0.11f && last < 16, t);
    }
    MouseAim m;
    u8 a, b;
    m.pay(a, b);
    check(a == 128 && b == 128, "a hand at rest leaves the stick in the middle");
    m.moved(5, 5); m.forget(); m.pay(a, b);
    check(a == 128 && b == 128, "movements before aiming are forgotten");
    auto pushes = [&](float right, float down, int pictures) {      // how often the stick is pushed, and the first way
        MouseAim f;
        int n = 0, way = 0;
        bool before = false;
        f.moved(right, down);
        for (int i = 0; i < pictures; i++) { f.flick(a, b); const bool on = a != 128 || b != 128; if (on && !before) { n++; if (!way) way = a > 128 ? 1 : a < 128 ? 2 : b > 128 ? 3 : 4; } before = on; }
        return n * 10 + way;
    };
    check(pushes(12, 3, 60) == 11, "a flick to the right pushes the stick once, to the right");
    check(pushes(-12, 3, 60) == 12, "a flick to the left pushes it once, to the left");
    check(pushes(1.5f, 1, 60) == 0, "a small movement does not change the target");
    printf("%d checks, %d failures\n", checks, bad);
    return bad;
}
