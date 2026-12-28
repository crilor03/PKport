// The mouse's arithmetic: whatever the hand asks for is paid out in the few speeds the game knows.
#include "mouse.h"
#include <cstdio>
#include <initializer_list>
#include <string>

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
    struct Hand { float right, down; int pictures; };
    auto pushes = [&](std::initializer_list<Hand> hand) {          // how the stick is pushed while a target is held: R and L
        MouseAim f;
        std::string said;
        bool before = false, first = true;
        for (auto& h : hand) for (int i = 0; i < h.pictures; i++) { f.moved(h.right, h.down); f.flick(a, b, first); first = false; const bool on = a != 128; if (on && !before) said += a > 128 ? 'R' : 'L'; if (b != 128) said += '?'; before = on; }
        return said;
    };
    const Hand rest{0, 0, 10};
    check(pushes({rest, {1.5f, 0.3f, 6}, rest}) == "R", "a swipe to the right: one target further to the right");
    check(pushes({rest, {-1.5f, 0.3f, 6}, rest}) == "L", "to the left: one to the left");
    check(pushes({rest, {0.8f, 0.2f, 90}, rest}) == "R", "a long swipe is still one target");
    check(pushes({rest, {1.5f, 0, 10}, rest, {1.5f, 0, 10}, rest}) == "RR", "two swipes with a rest between them: two targets");
    check(pushes({rest, {1.5f, 0, 12}, {-1.5f, 0, 12}, rest}) == "RL", "there and back at once: there and back");
    check(pushes({rest, {0.2f, 0.2f, 60}, rest}).empty(), "a slow drift changes nothing");
    check(pushes({rest, {0.1f, 3, 20}, rest}).empty(), "neither does up and down");
    check(pushes({{1.5f, 0, 20}, rest}).empty(), "nor what the hand was doing when the target was taken");
    printf("%d checks, %d failures\n", checks, bad);
    return bad;
}
