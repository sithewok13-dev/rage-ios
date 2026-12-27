// The names of everybody who made the game, as its own files list them, rolling up over a black picture.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/town/screen.h"
#include "engine/game/world/fields.h"

namespace rage::game {

struct CreditLine {
    enum class Kind : uint8_t { Heading, Subheading, Name };
    Kind kind = Kind::Name;
    int row = 0;             // rows that are left out stay empty
    std::string left, right;  // the second one if there are two beside each other
};

// The lines of the decl "credits/credits" by row; `text` turns "#str_..." into words, or into nothing if there are none.
std::vector<CreditLine> readCredits(const Field& decl, const std::function<std::string(const std::string&)>& text);

class CreditsScreen : public Screen {
public:
    explicit CreditsScreen(std::vector<CreditLine> lines) : lines_(std::move(lines)) {}
    Page page(const ScreenSize& size) override;
    void step(float dt) override;
    bool pauses() const override { return true; }
    bool moving() const override { return true; }
    float seconds() const;  // from the first to the last

private:
    void pressed(const std::string& id) override;
    std::vector<CreditLine> lines_;
    float since_ = 0, height_ = 400;
};

}  // namespace rage::game
