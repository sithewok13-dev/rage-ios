// What a save, and a level that the player comes back to, keep about each enemy beside his health and his place, which
// the level itself has. Without it whoever hunted the player stood about, far from his post, where he happened to be, no
// longer after anybody, and with all of his armour again: a fight that has to be won then waits for somebody who
// does not come.
#include <algorithm>

#include "engine/game/play/bandit.h"
#include "engine/game/play/game.h"
#include "engine/game/play/part.h"

namespace rage::game {

void BanditMemory::io(StateIo& io) {
    io.io(home), io.io(homeYaw), io.io(known), io.io(sent), io.io(awake), io.io(hunts), io.io(drawn), io.io(grenades), io.io(limping), io.io(limp), io.io(armour);
    if (!io.reading()) return;
    const auto sane = [](float f) { return std::isfinite(f) && std::fabs(f) < 1e6f; };
    for (const Vec3& v : {home, known})
        if (!sane(v.x) || !sane(v.y) || !sane(v.z)) return io.fail();
    if (!sane(homeYaw) || !sane(limp)) io.fail();
}

BanditMemory Bandit::memory() {
    BanditMemory m;
    m.home = home_, m.homeYaw = homeYaw_, m.known = lastKnown_;
    m.sent = sent_, m.awake = !blind_, m.drawn = !stowed_, m.grenades = grenades_;
    // Those who are after somebody else find him again.
    m.hunts = huntsOn_ || (!friendly_ && !turret_ && !sits_ && foe_.isPlayer && state_ != State::Idle && state_ != State::Enter && state_ != State::Dead && !(state_ == State::Traverse && way_.comes));
    if (limps_) m.limping = limping_, m.limp = limp_;
    StateIo io;
    armour_.state(io);
    m.armour = std::move(io.bytes());
    return m;
}

void Bandit::recall(Game& game, const BanditMemory& m, bool goesOn) {
    if (dead()) return;
    if (!m.armour.empty()) {
        StateIo io(m.armour);
        Armour was = armour_;
        was.state(io);
        if (!io.failed() && !io.left()) armour_ = std::move(was);
    }
    grenades_ = std::clamp(m.grenades, 0, grenades_);
    if (!m.limping.empty() && clip(game, m.limping)) canLimp_ = limps_ = true, limping_ = m.limping, limp_ = clampf(m.limp, 0.4f, 1);
    if (m.awake) blind_ = false;
    if (bound(game) || sits_) return;
    home_ = m.home, homeYaw_ = m.homeYaw;
    sent_ = m.sent && !friendly_ && !turret_;
    // Whoever left has been given up, but for those whom the level sent after him.
    if (!goesOn || !m.hunts || friendly_ || turret_ || !game.playerAlive()) return;
    // Not at once: whoever loads a game looks about first. See think().
    if (m.drawn) stowed_ = false;
    lastKnown_ = m.known, huntsOn_ = true;
}

bool Bandit::bound(Game& game) const {
    const Entity* e = game.world().get(entity_);
    return e && e->bindParent != kNoEntity;  // his place goes with what carries him
}

namespace {

class MemoryPart : public GamePart {
    const char* name() const override { return "fighters"; }

    void begin(Game& game) override {
        game_ = &game;
        for (const auto& b : game.bandits())
            if (const Entity* e = game.world().get(b->entity()))
                if (const auto it = all_.find(e->name); it != all_.end() && e->present()) b->recall(game, it->second, game.world().resumed());
        all_.clear();
    }

    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (version != 1) return io.fail();
        std::map<std::string, BanditMemory> all;
        if (!io.reading() && game_)
            for (const auto& b : game_->bandits())
                if (const Entity* e = b->dead() || b->gone() ? nullptr : game_->world().get(b->entity()); e && e->present() && all.size() < kMost) all.emplace(e->name, b->memory());
        io.map(all, [&](BanditMemory& m) { m.io(io); });
        if (!io.reading()) return;
        if (io.failed() || io.left() || all.size() > kMost) return io.fail();
        all_ = std::move(all);
    }

    static constexpr size_t kMost = 1000;
    Game* game_ = nullptr;
    std::map<std::string, BanditMemory> all_;  // until the level has begun
};

}  // namespace

std::unique_ptr<GamePart> makeMemoryPart() { return std::make_unique<MemoryPart>(); }

}  // namespace rage::game
