// The end of the game. The last level says "game complete" when the last switch is pushed and, once its films are over,
// "leave": then the picture stays black with a few words, until the player goes back to the menu. The game's own closing
// film is not shown, because nothing here can read its format; it would go where `over_` begins.
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kLongest = 60;  // seconds the films may take; if they cannot be shown nobody says that they are over
constexpr float kRead = 1.5f;   // before a button counts, which may still be meant for the film

class EndingPart : public GamePart {
    const char* name() const override { return "ending"; }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        if (e.text == "game complete" && !complete_) complete_ = true, game.log("game complete");
        else if (e.text == "leave" && complete_) end(game);
        else if (e.text == "leave") game.log("the level wants to leave before the game is complete");
    }

    void step(Game& game, const GameInput& in) override {
        if (!complete_) return;
        since_ += kStep;
        if (!over_) {
            if (since_ > kLongest) end(game);
            return;
        }
        const bool pressed = in.use || in.jump || in.fire;
        if (since_ > kRead && pressed && released_) finished_ = true;
        released_ = !pressed;
    }

    // Whoever goes on from a save has to be able to end the game again.
    bool failing() const override { return complete_; }
    bool finished() const override { return finished_; }

    const GameView* view(float) override { return over_ ? &black_ : nullptr; }
    const char* prompt() override { return since_ > kRead ? "Back to the menu" : nullptr; }

    void hud(const Game&, HudState& h) override {
        if (over_) h.title = "The End", h.text = "You have finished the game.", h.subtitle.clear(), h.speaker.clear();
    }

    void end(Game& game) {
        if (over_) return;
        black_ = game.view(), black_.fade = 1;
        over_ = true, released_ = false, since_ = 0;
        game.log("the end");
    }

    bool complete_ = false, over_ = false, released_ = false, finished_ = false;
    float since_ = 0;  // seconds in complete_, or in over_
    GameView black_;
};

}  // namespace

std::unique_ptr<GamePart> makeEndingPart() { return std::make_unique<EndingPart>(); }

}  // namespace rage::game
