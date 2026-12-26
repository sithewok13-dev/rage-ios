// Who made the game: the list of the data (decl credits), as it rolls by after the end, and for the menu.
#pragma once
#include <string>
#include <vector>

#include "engine/game/town/screen.h"

namespace rage::game {
class DeclLibrary;
class StringTable;

struct CreditLine {
    enum class Kind : uint8_t { Heading, Role, Name, Pair } kind = Kind::Name;
    std::string text, second;  // second: of a pair
    int before = 0;            // empty lines above it
};
// Empty if there is none. Pictures are left out.
std::vector<CreditLine> readCredits(DeclLibrary& decls, const StringTable& strings);

// They come up from below and the screen closes itself after the last. Up and down on the controller, or the two
// buttons, go back and faster.
class CreditsScreen : public Screen {
public:
    explicit CreditsScreen(std::vector<CreditLine> lines);
    Page page(const ScreenSize& size) override;
    void step(float dt) override;
    bool moving() const override { return true; }
    float seconds() const;  // how long all of it takes by itself

protected:
    void pressed(const std::string& id) override;
    bool shortcut(PadKey key) override;

private:
    std::vector<CreditLine> lines_;
    std::vector<float> at_;  // of each, from the top of the roll
    float length_ = 0, rolled_ = 0, height_ = 400;
};

}  // namespace rage::game
