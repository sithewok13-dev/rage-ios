// What scenes of settlers need from the game; the scenes themselves are in story/action_script.h.
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

class ScenePart : public GamePart {
public:
    const char* name() const override { return "scenes"; }
    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        // Loudspeakers and radios: heard from there, with the text on the screen. Or somebody who is told to say it.
        if (e.text == "voice" && game.people()) game.people()->announce(game.world(), e.entity, e.other);
        if (e.text == "scene step left out") game.log(e.text + ": " + e.text2);
    }
};

}  // namespace

std::unique_ptr<GamePart> makeScenePart() { return std::make_unique<ScenePart>(); }

}  // namespace rage::game
