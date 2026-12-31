// What a save, and a level that the player comes back to, keep about each enemy beside his health and his place, which
// the level itself has. Without it whoever hunted the player stood about, far from his post, where he happened to be, no
// longer after anybody, and with all of his armour again: a fight that has to be won then waits for somebody who
// does not come.
#include <algorithm>

#include "engine/game/play/bandit.h"
#include "engine/game/play/game.h"
#include "engine/game/play/part.h"

namespace rage::game {

constexpr size_t kMostClips = 64;
constexpr float kStillThere = 150, kFloorNear = 60;  // guesses

void BanditMemory::io(StateIo& io, int version) {
    io.io(home), io.io(homeYaw), io.io(known), io.io(sent), io.io(awake), io.io(hunts), io.io(drawn), io.io(grenades), io.io(limping), io.io(limp), io.io(armour);
    uint8_t what = uint8_t(on);
    if (version > 1) io.io(what), io.io(clips), io.io(from), io.io(to), io.io(fromYaw);
    if (version > 2) io.io(step);
    if (version > 3) io.io(guards);
    if (!io.reading()) return;
    told = version > 1;
    if (what > uint8_t(On::ToGate) || clips.size() > kMostClips) return io.fail();
    on = On(what);
    const auto sane = [](float f) { return std::isfinite(f) && std::fabs(f) < 1e6f; };
    for (const Vec3& v : {home, known, from, to})
        if (!sane(v.x) || !sane(v.y) || !sane(v.z)) return io.fail();
    if (!sane(homeYaw) || !sane(limp) || !sane(fromYaw)) io.fail();
}

BanditMemory Bandit::memory() {
    BanditMemory m;
    m.home = home_, m.homeYaw = homeYaw_, m.known = lastKnown_;
    m.sent = sent_, m.awake = !blind_, m.drawn = !stowed_, m.guards = guards_, m.grenades = grenades_;
    // Those who are after somebody else find him again.
    m.hunts = huntsOn_ || (!friendly_ && !turret_ && !sits_ && foe_.isPlayer && state_ != State::Idle && state_ != State::Enter && state_ != State::Dead && !(state_ == State::Traverse && way_.comes));
    if (limps_) m.limping = limping_, m.limp = limp_;
    StateIo io;
    armour_.state(io);
    m.armour = std::move(io.bytes());
    if (dropping_) {
        m.on = BanditMemory::On::Drop, m.from = motion_.feet, m.to = {dropAt_.x, dropAt_.y, dropTo_};
    } else if ((state_ == State::Enter || state_ == State::Traverse) && !way_.clips.empty() && way_.clips.size() <= kMostClips) {
        m.on = state_ == State::Enter ? BanditMemory::On::Entrance : told_.on && told_.way ? BanditMemory::On::Order : way_.comes ? BanditMemory::On::Gate : BanditMemory::On::Leap;
        if (m.on == BanditMemory::On::Order) m.step = told_.begun;
        m.clips = way_.clips, m.from = way_.from, m.to = way_.to, m.fromYaw = way_.fromYaw;
    } else if (gate_ != kNoEntity) {
        m.on = BanditMemory::On::ToGate;
    }
    return m;
}

// Begins the way anew that he was on: from the middle of it he gets nowhere. In a shaft or a pipe is no floor of the paths.
bool Bandit::goesOnWay(Game& game, const BanditMemory& m) {
    using On = BanditMemory::On;
    if (m.on == On::Drop) {
        if (!dropFrom(game, m.from, &m.to)) motion_.feet = before_ = home_ = m.to;
        return true;
    }
    if (m.on == On::ToGate) {
        const Entity* const e = game.world().get(entity_);
        if (e) findGate(game, *e);
        if (gate_ == kNoEntity) return false;
        enter(game, State::Chase);
    } else if (m.on != On::Floor) {
        for (const std::string& c : m.clips)
            if (!clip(game, c)) return false;
        const bool leaps = m.on == On::Leap;
        motion_.feet = before_ = m.from, yaw_ = yawBefore_ = m.fromYaw;
        if (!startWay(game, m.on == On::Entrance ? State::Enter : State::Traverse, m.clips, m.from, m.fromYaw, &m.to)) return false;
        way_.comes = m.on == On::Gate;
        way_.after = m.on != On::Order && (!leaps || m.hunts) ? State::Chase : State::Idle;
        if (m.on == On::Order) {
            // His orders go on when he has arrived.
            told_.on = told_.way = true, told_.begun = m.step;
            game.log("goes on his way " + game.world().get(entity_)->name);
            return true;
        }
    } else {
        // Saves of before that was kept: whoever is still about where he came, with no way on foot from there.
        const NavMesh& nav = this->nav(game);
        if (m.told || !alertAtOnce_ || friendly_ || turret_ || nav.empty() || length(motion_.feet - m.home) > kStillThere) return false;
        if (entrance_.empty()) {
            NavScratch scratch;
            NavPath path;
            const Entity* const e = game.world().get(entity_);
            if (!e || (nav.findPath(motion_.feet, game.playerFeet(), {}, scratch, path) && path.complete)) return false;
            findGate(game, *e);
            if (gate_ == kNoEntity) return false;
            enter(game, State::Chase);
            lastKnown_ = game.playerFeet(), sinceSeen_ = 0;
            game.log("goes on his way " + e->name);
            return true;
        }
        if (nav.nearest(m.home, kFloorNear)) return false;
        motion_.feet = before_ = m.home;
        if (!startWay(game, State::Enter, entrance_, m.home, yaw_, nullptr)) return false;
    }
    lastKnown_ = m.hunts ? m.known : game.playerFeet(), sinceSeen_ = 0;
    game.log("goes on his way " + game.world().get(entity_)->name);
    return true;
}

void Bandit::recall(Game& game, const BanditMemory& m, bool goesOn) {
    if (dead()) return;
    if (!m.armour.empty()) {
        StateIo io(m.armour);
        Armour was = armour_;
        was.state(io);
        if (!io.failed() && !io.left()) armour_ = std::move(was);
    }
    // He would seem to hold up what stops nothing any more, and never get it back.
    if (kind_ && kind_->shielded && armour_.carried && armour_.shield() <= 0) kind_->shieldBroke();
    grenades_ = std::clamp(m.grenades, 0, grenades_);
    if (!m.limping.empty() && clip(game, m.limping)) canLimp_ = limps_ = true, limping_ = m.limping, limp_ = clampf(m.limp, 0.4f, 1);
    if (m.awake) blind_ = false;
    if (sits_ || (bound(game) && m.on == BanditMemory::On::Floor)) return;
    home_ = m.home, homeYaw_ = m.homeYaw;
    if (m.guards) guards_ = returns_ = true;
    sent_ = m.sent && !friendly_ && !turret_;
    if (goesOnWay(game, m)) return;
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
        uint8_t version = 4;  // 1: without the ways they were on; 2: without those by order; 3: without who guards his place
        io.io(version);
        if (version < 1 || version > 4) return io.fail();
        std::map<std::string, BanditMemory> all;
        if (!io.reading() && game_)
            for (const auto& b : game_->bandits())
                if (const Entity* e = b->dead() || b->gone() ? nullptr : game_->world().get(b->entity()); e && e->present() && all.size() < kMost) all.emplace(e->name, b->memory());
        io.map(all, [&](BanditMemory& m) { m.io(io, version); });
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
