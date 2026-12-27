// Plays a ScreenFile: its timelines, and the little that their scripts do. What there is to see comes out as triangles,
// which screen_painter.h turns into a picture.
//
//     ScreenPlayer p(file, resources);
//     p.call("triggered");     // somebody has switched it on
//     p.step(dt);              // true if there is something new to see
//     ScreenDrawing d; p.draw(d);
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "engine/swf/screen_file.h"
#include "engine/swf/screen_font.h"

namespace rage {

// What a screen takes from elsewhere. Both may be missing: then there are no letters, or the text as it is.
struct ScreenResources {
    std::function<std::shared_ptr<const ScreenFont>(const std::string& name)> font;
    std::function<std::string(const std::string& text)> text;  // "#str_..." to what it stands for
};

struct ScreenRun {
    enum class Source : uint8_t { Color, Bitmap, Letters } source = Source::Color;
    uint32_t first = 0, count = 0;           // of ScreenDrawing::vertices, three to a triangle
    ScreenMatrix toTexel;                    // from the screen to the picture
    uint32_t x = 0, y = 0, width = 0, height = 0;  // the part of the picture that belongs to it
    bool repeats = false;
    Vec4 color{1, 1, 1, 1};                  // times what the picture shows, before `colors`
    ScreenColors colors;
    uint8_t blend = 0;
    int mask = -1;                           // of ScreenDrawing::masks
    std::shared_ptr<const ScreenFont> font;  // Letters
};

struct ScreenDrawing {
    struct Mask { uint32_t first = 0, count = 0; int outer = -1; };
    float width = 0, height = 0;
    std::vector<Vec2> vertices;
    std::vector<ScreenRun> runs;
    std::vector<Mask> masks;
    void clear() { vertices.clear(), runs.clear(), masks.clear(); }
};

class ScreenPlayer {
public:
    explicit ScreenPlayer(std::shared_ptr<const ScreenFile> file, ScreenResources resources = {}, uint32_t seed = 1);
    ~ScreenPlayer();
    ScreenPlayer(const ScreenPlayer&) = delete;
    ScreenPlayer& operator=(const ScreenPlayer&) = delete;

    bool step(float seconds);  // at most a quarter of a second
    // A function of the main timeline: "triggered", "setState", "changeState". False if there is none.
    bool call(const std::string& function, const std::vector<double>& arguments = {});
    void draw(ScreenDrawing& out) const;

    const ScreenFile& file() const { return *file_; }
    uint32_t frame() const;                  // of the main timeline
    bool finished() const { return done_; }  // it has switched itself off
    uint64_t version() const { return version_; }  // changes with what there is to see
    std::vector<std::string> takeSounds();   // "gui/menu/...": what it wants to be heard since the last call
    std::vector<std::string> takeRequests(); // "ReactivateUse", "triggerTarget"

private:
    struct Object;
    struct Value;
    struct Function;
    struct Node;
    struct Slot;
    class Machine;
    using NodePtr = std::shared_ptr<Node>;

    NodePtr make(uint16_t character, Node* parent);
    void apply(Node& node, uint32_t frame);
    void reconcile(Node& node);
    void seek(Node& node, uint32_t frame);
    void advance(const NodePtr& node);
    void runScripts(const NodePtr& node, uint32_t frame);
    void drawNode(ScreenDrawing& out, const Node& node, const ScreenMatrix& m, const ScreenColors& c, uint8_t blend, int mask, bool asMask) const;
    void drawShape(ScreenDrawing& out, const ScreenShape& s, const ScreenMatrix& m, const ScreenColors& c, uint8_t blend, int mask, bool asMask) const;
    void drawText(ScreenDrawing& out, const ScreenText& t, const std::string& text, const ScreenMatrix& m, const ScreenColors& c, uint8_t blend, int mask) const;

    std::shared_ptr<const ScreenFile> file_;
    ScreenResources resources_;
    std::minstd_rand random_;
    std::shared_ptr<Object> global_;
    NodePtr root_;
    float time_ = 0;
    uint64_t version_ = 1;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);  // sprites and shapes
    int spent_ = 0;  // by scripts, since step() or call()
    int seeks_ = 0;  // within one another: a script may lead from frame to frame for ever
    bool done_ = false;
    std::vector<std::string> sounds_, requests_;
};

}  // namespace rage
