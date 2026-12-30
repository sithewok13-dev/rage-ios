// The screens of a town - shop, workbench and games - without a word about how they are drawn. A Screen makes a Page of
// widgets with places in points; the app shows each as a native control and hands back what was pressed. Everything can
// also be reached with the buttons of a controller.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace rage::game {

struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
};

struct Widget {
    enum class Kind : uint8_t {
        Card,     // a surface that others lie on
        Text,
        Button,
        Tab,      // of a group of which one is chosen
        Row,      // of the list: picture, text over detail, side at the right
        Picture,  // `picture` is a material of the game
        Symbol,   // `picture` is the name of a system symbol; `text` is only said, to those who cannot see it
        Bar,      // filled to `value`
        Tile,     // for pressing: nothing but `picture`; `text` and `side` are said to those who cannot see it
    };
    enum class Tone : uint8_t { Plain, Dim, Accent, Good, Bad };  // of a tile: its edge
    Kind kind = Kind::Text;
    Tone tone = Tone::Plain;
    std::string id;  // the same as long as it is the same thing
    Box at;          // of one that scrolls: from the top left of the whole list
    bool scrolls = false;
    std::string text, detail, side, picture;
    float size = 15;     // of the text
    int weight = 0;      // 0 regular, 1 semibold, 2 bold
    int align = -1;      // -1 left, 0 middle, 1 right
    int lines = 1;
    bool enabled = true, chosen = false;
    bool quick = false;  // counts as soon as the finger comes down
    bool edged = false;  // a text on a picture: with a dark line around its letters
    float value = 0;
    std::string hint;    // the controller's button for it: "A"
};

struct Page {
    std::vector<Widget> widgets;
    Box list;               // where the widgets that scroll show through; no height: there are none
    float listHeight = 0;   // of all of them
    std::string focus;      // the widget that the controller is on
    const Widget* find(const std::string& id) const;
};

struct ScreenSize {
    float width = 0, height = 0;
    float left = 0, top = 0, right = 0, bottom = 0;  // to keep clear of
};

enum class PadKey : uint8_t { Up, Down, Left, Right, A, B, X, Y, L, R };

class Screen {
public:
    virtual ~Screen() = default;
    virtual Page page(const ScreenSize& size) = 0;
    void press(const std::string& id);  // a touch, or A on the focus
    void key(PadKey key);
    virtual void step(float /*dt*/) {}
    virtual bool pauses() const { return false; }   // the game stands still behind it
    virtual bool moving() const { return false; }   // the page changes by itself
    virtual bool closable() const { return true; }  // not while a bet is on the table
    virtual int64_t onTable() const { return 0; }   // dollars of the player's that are neither his now nor lost
    void close() { closed_ |= closable(); }
    bool closed() const { return closed_; }
    // What was done in it that counts for the achievements; see play/deeds.h.
    std::vector<std::string> takeDeeds() { return std::exchange(deeds_, {}); }
    std::vector<std::string> takeSounds() { return std::exchange(sounds_, {}); }
    const std::string& focus() const { return focus_; }

protected:
    virtual void pressed(const std::string& id) = 0;
    virtual void focused(const std::string& /*id*/) {}
    virtual bool shortcut(PadKey) { return false; }  // before anything else happens with it
    void sound(const std::string& name) { sounds_.push_back(name); }
    void deed(const std::string& name) { deeds_.push_back(name); }
    // Every page goes through here, which keeps the focus on something that is there: `first` if it is gone.
    Page finish(Page page, const std::string& first);
    std::string focus_;
    bool closed_ = false;

private:
    void move(PadKey way);
    std::vector<std::string> sounds_, deeds_;
    Page last_;
};

// ---- What several screens look alike in.

// Head line with the name, the money and the way out. `body` gets what is left below it.
Page beginPage(const ScreenSize& size, const std::string& title, const std::string& money, Box& body);
Widget textAt(const std::string& id, Box at, const std::string& text, float size, int weight = 0, Widget::Tone tone = Widget::Tone::Plain, int align = -1, int lines = 1);
Widget buttonAt(const std::string& id, Box at, const std::string& text, const char* hint = "", bool enabled = true, Widget::Tone tone = Widget::Tone::Accent);
std::string dollars(int64_t n);

// What of the page a controller cannot press: its focus does not get there with the direction keys, and no other key of
// the controller is named on it. For checks; the focus is somewhere else afterwards.
std::vector<std::string> outOfReach(Screen& screen, const ScreenSize& size);

}  // namespace rage::game
