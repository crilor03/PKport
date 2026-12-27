// Buttons, lists and the like. Everything is drawn and asked for anew in every picture; the only things kept
// are what the player is doing (focus, dragging, scrolling) and running animations, by name.
#pragma once
#include "canvas.h"

#include <map>
#include <string>
#include <vector>

namespace look {                                    // colours of the game's own menu
inline constexpr Color night{0.018f, 0.0f, 0.15f}, deep{0.01f, 0.0f, 0.075f}, panel{0.0f, 0.25f, 0.13f, 0.42f}, edge{0.0f, 0.72f, 0.33f}, bright{0.16f, 1.0f, 0.5f},
    yellow{1.0f, 0.93f, 0.0f}, olive{0.53f, 0.68f, 0.05f}, blue{0.33f, 0.62f, 1.0f}, white{0.94f, 0.97f, 1.0f}, soft{0.68f, 0.76f, 0.88f}, red{1.0f, 0.33f, 0.4f}, pink{1.0f, 0.1f, 0.58f};
}
enum class Key { None, Up, Down, Left, Right, Ok, Back, Next, Previous };

struct Input {
    float x = -1, y = -1, wheel = 0;
    bool pressed = false, released = false, held = false;
    Key key = Key::None;
    std::string typed;                              // text entered since the last picture
    bool erase = false;
};

class Ui {
public:
    Canvas c;
    Input in;
    float dt = 0, time = 0;
    int layer = 0;                                  // 1 while a dialog is being drawn
    bool dialog = false;                            // only the dialog answers
    bool by_keys = false;                           // show which thing is chosen
    std::string focus;
    std::string force;                              // tests: press this one

    void begin();
    void end();
    bool active(const std::string& id, Rect r, bool enabled = true);        // pressed? Also makes it reachable by keys
    bool hovered(const std::string& id) const { return id == hot || (by_keys && id == focus); }
    float ease(const std::string& id, float to, float speed = 12);          // moves smoothly, by name

    bool button(const std::string& id, Rect r, const std::string& text, bool enabled = true, Color tint = look::edge);
    bool small(const std::string& id, Rect r, Icon icon, bool enabled = true, Color tint = look::edge);
    bool toggle(const std::string& id, Rect r, bool on, bool enabled = true);
    int stepper(const std::string& id, Rect r, const std::string& value, bool enabled = true);     // -1, 0 or 1
    bool slider(const std::string& id, Rect r, float& value, int steps = 20);
    bool field(const std::string& id, Rect r, std::string& text, const std::string& hint, bool secret = false);     // true: Enter
    void panel(Rect r, float strength = 1);
    Rect scroll(const std::string& id, Rect view, float content);           // the content's place; call unscroll after
    void unscroll(const std::string& id);
    float scrolled(const std::string& id) { return offsets[id]; }

    struct Widget { std::string id; Rect r; bool enabled; int layer; };
    std::vector<Widget> widgets;                    // of the last whole picture
    std::string said;                               // every text drawn by the pages, for tests
private:
    std::vector<Widget> now;
    std::map<std::string, float> moves, offsets;
    std::map<std::string, Rect> views;
    std::vector<Rect> clips;
    std::string hot, down, drag;
    void go(Key k);
};
