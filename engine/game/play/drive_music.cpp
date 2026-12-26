// The music of the player's vehicle: a calm piece while he drives and another while others are after him. The vehicle's
// decl names them. It gives way to whatever else has music: races, cinematics, jobs against the clock.
#include "engine/game/play/car_combat.h"
#include "engine/game/play/part.h"
#include "engine/game/race/race_part.h"

namespace rage::game {
namespace {

// Not in the data: how long somebody drives before it begins, and how long nobody has to be after him for it to calm down.
constexpr float kBegins = 1.5f, kCalms = 10;

class DriveMusicPart : public GamePart {
public:
    const char* name() const override { return "drive music"; }

    void step(Game& g, const GameInput&) override {
        const std::string& now = g.music();
        const bool mine = !on_.empty() && now == on_;
        if (!g.driving() || !g.playerAlive() || g.otherMusic() || Race::of(g)) {
            if (mine) g.music("", true);
            on_.clear(), drove_ = 0, sinceFight_ = kCalms;
            return;
        }
        drove_ += 1.0f / kTicksPerSecond, sinceFight_ += 1.0f / kTicksPerSecond;
        CarCombat* const cars = CarCombat::of(g);
        if (cars && cars->fighting()) sinceFight_ = 0;
        if (drove_ < kBegins || (!mine && !now.empty())) return;
        const VehicleSpec::Sounds& s = g.car()->vehicle.spec().sounds;
        const bool second = g.world().map().find("wasteland2/") != std::string::npos;
        const std::string& fight = second && !s.fightMusic2.empty() ? s.fightMusic2 : s.fightMusic;
        const std::string& wanted = sinceFight_ < kCalms && !fight.empty() ? fight : s.music;
        if (wanted == now) return;
        g.music(wanted, true);
        g.log("driving to " + (wanted.empty() ? std::string("no music") : wanted));
        on_ = wanted;
    }

    // What was playing when the game was saved is still to be known as this part's.
    void state(StateIo& io) override { io.io(on_); }

private:
    std::string on_;
    float drove_ = 0, sinceFight_ = kCalms;
};

}  // namespace

std::unique_ptr<GamePart> makeDriveMusicPart() { return std::make_unique<DriveMusicPart>(); }

}  // namespace rage::game
