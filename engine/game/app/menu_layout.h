// Where the parts of the menu are on a screen of a given size. In points, from the top left; rows from the top of the
// list, which scrolls.
#pragma once
#include <functional>
#include <vector>

#include "engine/game/app/menu.h"
#include "engine/game/app/touch_layout.h"

namespace rage::app {

struct MenuBox {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
};

struct MenuLayout {
    static constexpr float kTitleSize = 17, kDetailSize = 13, kValueSize = 15, kHeadingSize = 13, kHeadSize = 22;

    float text = 1;  // what the sizes above are multiplied with in the rows
    MenuBox card;
    std::vector<MenuBox> tabs;
    MenuBox back, title, close;  // back has no width on a page without one
    MenuBox list;                // what the rows show through
    float listHeight = 0;        // of all rows
    struct Row {
        MenuBox box;             // all of it, which can be touched
        MenuBox title, detail, value, bar;
    };
    std::vector<Row> rows;
    // Where to scroll so that the row with the focus shows, with a little of its neighbours; `now` if it does.
    float scrollTo(int row, float now) const;
    // One step on in the row with the focus where that is higher than the window; `now` when its end can be seen. Without it a
    // controller would go past what is in between.
    float readOn(int row, float now, bool down) const;
    bool seen(int row, float now) const;  // some of it
    // One press up or down: reads on, or moves the focus, and gives where to scroll. Nothing in between is jumped over.
    float byKey(Menu& menu, bool down, float now) const;
};

// How high a text gets in a width, in a size of letters.
using TextHeight = std::function<float(const std::string& text, float size, bool bold, float width)>;
// `text`: how much larger than usual the rows write, see Settings::textScale.
MenuLayout layMenu(const Menu& menu, const TouchArea& area, const TextHeight& height, float text = 1);

// The part of the map that is seen, moved and enlarged by fingers or a controller. The map is a picture of
// `size` pixels across, the window is in points.
class MapView {
public:
    void show(Vec2 mapSize, Vec2 window, Vec2 middle);  // from the start, around a place
    void resize(Vec2 window);
    void move(Vec2 byPoints);                 // the picture goes along with the finger
    void zoom(float times, Vec2 aroundPoint);
    void nextZoom();                          // all of it, closer, and close
    float scale() const { return scale_; }    // points per pixel
    Vec2 toWindow(Vec2 pixel) const;
    MenuBox picture() const;                  // where all of it is, in the window

private:
    void clamp();
    float least() const;
    Vec2 map_{1, 1}, window_{1, 1}, middle_;
    float scale_ = 1;
};

}  // namespace rage::app
