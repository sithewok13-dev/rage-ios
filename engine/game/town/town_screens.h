// The screens a town has: see screen.h for how they are shown.
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <random>
#include <string>

#include "engine/game/town/crafting.h"
#include "engine/game/town/dice.h"
#include "engine/game/town/fillet.h"
#include "engine/game/town/screen.h"
#include "engine/game/town/shop.h"
#include "engine/game/town/strum.h"

namespace rage::game {

using TextSource = std::function<std::string(const std::string& key)>;

// A list at the left of which one line is chosen, and what there is to say and do about it at the right.
class ListScreen : public Screen {
public:
    Page page(const ScreenSize& size) override;

protected:
    struct Line {
        std::string id, group, picture, title, detail, side;
        Widget::Tone sideTone = Widget::Tone::Plain;
        bool dim = false;
    };
    struct Action {
        std::string id, text;
        const char* hint = "";
        bool enabled = true;
    };
    struct About {
        std::string picture, title, text;
        struct Fact {
            std::string name, value;
            Widget::Tone tone = Widget::Tone::Plain;
            std::string picture;
        };
        std::vector<Fact> facts;
        std::vector<Action> actions;  // two at most; the first is what A does on the line
        std::string note;             // why it cannot be done
    };
    struct Tab {
        std::string id, text;
    };
    virtual std::string title() const = 0;
    virtual std::string money() const = 0;
    virtual std::vector<Tab> tabs() const = 0;
    virtual std::vector<Line> lines(const std::string& tab) = 0;
    virtual About about(const std::string& tab, const std::string& line) = 0;
    virtual void act(const std::string& tab, const std::string& line, const std::string& action) = 0;
    virtual std::string nothing(const std::string& tab) const = 0;

    void pressed(const std::string& id) override;
    void focused(const std::string& id) override;
    bool shortcut(PadKey key) override;
    std::string tab_;

private:
    std::string line_;          // chosen
    std::vector<Line> lines_;   // as shown last
    std::vector<Action> actions_;
    size_t at_ = 0;             // where line_ was, for when it is gone
};

std::unique_ptr<Screen> makeShopScreen(DeclLibrary& decls, const JobLog& jobs, const Merchant& merchant, const Purse& purse, TextSource text, const std::string& name);

// Making things, and using those that are for using. `usable` tells what the use of a thing is called; empty: none now.
struct Uses {
    std::function<std::string(const std::string& item)> usable;
    std::function<bool(const std::string& item)> use;  // the screen closes if that worked
};
std::unique_ptr<Screen> makeWorkScreen(DeclLibrary& decls, const Purse& purse, TextSource text, Uses uses);

struct TableRules {
    int limit = 50, step = 5;
    float shake = 0, roll = 1.1f;  // Tombstones: seconds with the dice in the hand, and until they lie still
    std::string shakeSound = {};
    std::string count = {}, go = {}, cry = {}, lost = "games/dicegame/lose";  // Five Finger Fillet: sounds
};
TableRules readTable(const Field& entity);
std::unique_ptr<Screen> makeDiceScreen(const Purse& purse, TableRules rules, uint32_t seed);
std::unique_ptr<Screen> makeFilletScreen(const Purse& purse, TableRules rules, uint32_t seed);
struct StrumSounds {
    std::array<std::string, Strum::kNotes> notes;
    std::string miss, round;
};
StrumSounds readStrum(const Field& entity);
std::unique_ptr<Screen> makeStrumScreen(const Purse& purse, TableRules rules, StrumSounds sounds, uint32_t seed);

}  // namespace rage::game
