// The part of Bandit that picks whom to fight: the player, or somebody of another side. See allegiance.h.
#include "engine/game/play/bandit.h"

#include <algorithm>
#include <cmath>

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

constexpr float kLookAgain = 0.4f;   // seconds between two looks around
constexpr float kOtherRange = 1800;  // others further away than this are left alone
constexpr float kCall = 1200;        // so far away others of the side hear that there is somebody
constexpr float kCallAgain = 4;
constexpr float kNotTheSpot = 700;   // with the player this close it does not fire at a mere spot. Guess
constexpr size_t kMostNamed = 8;
constexpr float kPersonHeight = 88, kPersonRadius = 18, kPersonEye = 70;  // of somebody who is no fighter
constexpr float kStay = 0.6f;        // somebody new has to be closer than this share of the way to the old one
constexpr float kOnOthers = 0.35f;   // of the damage, between two of the level's own: a fight that the player finds
                                     // going on is still going on when they get there. Guess

}  // namespace

Target* Bandit::machineOf(Game& game) const {
    if (!foe_.machine) return nullptr;
    const std::vector<Target*>& all = game.targets();
    return std::find(all.begin(), all.end(), foe_.machine) != all.end() && foe_.machine->ofPlayer() ? foe_.machine : nullptr;
}

// The levels muffle whole areas until a fight is to begin there, and widen others.
float Bandit::attention(Game& game, Vec3 at) {
    float least = 1, most = 1;
    for (const Entity& e : game.world().entities()) {
        if (e.className != "idPerceptionVolume" || !e.present() || !e.activatable || !e.clip || !e.clipBounds.overlaps({at, at + Vec3{0, 0, 80}})) continue;
        const float s = clampf(float(e.fields.number("distanceScale", 1) * e.fields.number("scale", 1)), 0, 4);
        least = std::min(least, s), most = std::max(most, s);
    }
    return least < 1 ? least : most;
}
float Bandit::lookout(Game& game) const {
    if (!game.stand()) return lookout_;
    return (lookout_ > 0 ? lookout_ : kSightRange) * attention(game, motion_.feet);
}

// Where the one it fights is now. Costs nothing for those who only know the player.
void Bandit::watchFoe(Game& game, float dt) {
    World& world = game.world();
    if (foe_.machine && !(foe_.machine = machineOf(game))) foeWait_ = 0;  // broken, or taken back
    if ((foeWait_ -= dt) <= 0) {
        foeWait_ = kLookAgain;
        // Levels turn a friend, or somebody who minds nobody, into an enemy, and the other way round.
        if (const uint32_t v = game.sides().version(); v != sidesSeen_) sidesSeen_ = v, friendly_ = !game.hostile(entity_, world.player()), quarry_ = quarryOf(game);
        const Entity* now = world.get(foe_.id);
        const bool usable = now && now->present() && now->actor && !now->actor->dead && game.hostile(entity_, foe_.id);
        const Vec3 from = eye();
        float best = foe_.machine ? length(foe_.machine->middle() - motion_.feet) * kStay : usable ? length(now->origin - motion_.feet) * kStay : 1e9f;
        EntityId pick = usable ? foe_.id : kNoEntity;
        Target* machine = foe_.machine;
        const float reach = std::max(kOtherRange, game.stand() ? lookout(game) : 0);
        const auto offer = [&](EntityId id, Vec3 feet, Vec3 at) {
            const float d = length(feet - motion_.feet);
            if (id == foe_.id || d >= best || d > reach || !game.solids().sees(from, at)) return;
            best = d, pick = id, machine = nullptr;
        };
        if (!friendly_ && game.playerAlive() && foe_.id != world.player()) offer(world.player(), game.playerFeet(), game.playerEye());
        if (game.mixed())
            for (const std::unique_ptr<Bandit>& b : game.bandits()) {
                const Entity* e = b.get() == this || b->dead() ? nullptr : world.get(b->entity());
                if (e && e->present() && game.hostile(entity_, b->entity())) offer(b->entity(), b->feet(), b->eye());
            }
        // The player's machines, which is what they are for: they draw the fire.
        if (!friendly_)
            for (Target* t : game.targets()) {
                const float d = t == machine || !t->ofPlayer() ? 1e9f : length(t->middle() - motion_.feet);
                if (d < best && d < kOtherRange && game.solids().sees(from, t->middle())) best = d, machine = t, pick = kNoEntity;
            }
        // Whom it was sent for, wherever that one is. It finds the way without seeing him.
        for (const EntityId id : named_)
            if (const Entity* e = pick == kNoEntity && !machine && !game.banditAt(id) ? world.get(id) : nullptr; e && e->present() && e->actor && !e->actor->dead && !e->actor->unhurt && game.hostile(entity_, id)) {
                pick = id;
                if (!fighting() && !(told_.on && !mayEnd() && !heeds(game, State::Notice))) foe_.id = id, lastKnown_ = e->origin, enter(game, State::Notice);
                sinceSeen_ = 0;
            }
        // The player is who everybody else waits for.
        if (pick == kNoEntity && !machine && !friendly_) pick = world.player();
        // Its orders may have it fire at a mere spot, where he may be: it has to look for him again meanwhile.
        const Entity* other = (game.stand() || foe_.spot) && pick != kNoEntity && pick != world.player() ? world.get(pick) : nullptr;
        foeShows_ = other && length(other->origin - motion_.feet) < reach && game.solids().sees(from, other->origin + Vec3{0, 0, 60});
        if (pick != foe_.id || machine != foe_.machine) {
            foe_.id = pick, foe_.machine = machine, sees_ = false;
            if (fighting()) sinceSeen_ = 0;
        }
    }
    foe_.isPlayer = !foe_.machine && foe_.id == world.player();
    // Its orders name a spot to fire at. Whoever comes near or has been seen is more important.
    const bool real = fighting() && !foe_.spot && (sees_ || sinceSeen_ < 3);
    const float near = foe_.isPlayer && game.playerAlive() ? length(game.playerFeet() - motion_.feet) : 1e9f;
    const std::optional<Vec3> spot = !ranged() || real || foeShows_ || near < kNotTheSpot ? std::nullopt : fakeEnemy(game);
    if (foe_.spot && !spot) sees_ = false, sinceSeen_ = std::max(sinceSeen_, 2.0f);
    foe_.spot = spot.has_value();
    if (spot) {
        foe_.isPlayer = false, foe_.alive = true, foe_.low = false, foe_.velocity = {};
        foe_.eye = *spot, foe_.feet = *spot - Vec3{0, 0, eyeHeight_};
        world.setEnemy(entity_, kNoEntity);
        // Those who are to stay in the fight are told where it is; others have to see the spot.
        if (!fighting() && !sits_ && !dropping_ && state_ != State::Enter && !(told_.on && !mayEnd() && !heeds(game, State::Notice)) && (stays_ || game.solids().sees(eye(), *spot))) {
            lastKnown_ = foe_.feet, sinceSeen_ = 0;
            enter(game, State::Notice);
        }
        return;
    }
    if (foe_.isPlayer) {
        foe_.feet = game.playerFeet(), foe_.eye = game.playerEye(), foe_.velocity = game.playerVelocity();
        foe_.alive = game.playerAlive(), foe_.low = game.playerCrouching();
    } else if (foe_.machine) {
        const Vec3 middle = foe_.machine->middle(), feet = middle - Vec3{0, 0, 0.8f * foe_.machine->radius()};
        foe_.velocity = foe_.alive && lengthSq(feet - foe_.feet) < 40 * 40 ? (feet - foe_.feet) * (1 / std::max(dt, 1e-3f)) : Vec3{};
        foe_.feet = feet, foe_.eye = middle + Vec3{0, 0, 0.3f * foe_.machine->radius()};
        foe_.alive = true, foe_.low = false;
    } else if (Bandit* b = game.banditAt(foe_.id)) {
        foe_.feet = b->feet(), foe_.eye = b->eye(), foe_.velocity = b->velocity();
        foe_.alive = !b->dead(), foe_.low = false;
    } else if (const Entity* e = namedFoe(game)) {
        foe_.feet = e->origin, foe_.eye = e->origin + Vec3{0, 0, kPersonEye}, foe_.velocity = {};
        foe_.alive = true, foe_.low = false;
        lastKnown_ = e->origin, sinceSeen_ = 0;
    } else {
        foe_.alive = false;
    }
    world.setEnemy(entity_, fighting() ? foe_.id : kNoEntity);
    // The player's fights are heard anyway, see Game::noise.
    if (foe_.isPlayer || foe_.machine || !foe_.alive || !fighting()) {
        callWait_ = 0;
    } else if ((callWait_ -= dt) <= 0) {
        callWait_ = kCallAgain;
        for (const std::unique_ptr<Bandit>& b : game.bandits())
            if (b.get() != this && length(b->feet() - motion_.feet) < kCall && !game.hostile(entity_, b->entity())) b->turnOn(game, foe_.id);
    }
}

// Somebody hurt this one, or a friend points at them.
void Bandit::turnOn(Game& game, EntityId who) {
    const Entity* self = game.world().get(entity_);
    const Entity* other = game.world().get(who);
    if (dead() || fighting() || sits_ || dropping_ || state_ == State::Enter || who == game.world().player()) return;
    if (!self || !self->present() || !other || !other->present() || !game.hostile(entity_, who)) return;
    foe_.id = who, foe_.machine = nullptr, foeWait_ = kLookAgain;
    lastKnown_ = other->origin, sinceSeen_ = 0;
    enter(game, State::Notice);
}

// Somebody at peace with whoever hurts him: some bear it, others have an enemy from then on. Only he himself, and any
// drop at all is enough, since nothing lies between being at peace and not.
void Bandit::resent(Game& game, EntityId who) {
    const Entity* other = game.world().get(who);
    if (traits_.resents <= 0 || dead() || who == entity_ || !other || !other->actor || game.sides().attitude(game.world(), entity_, who) != Attitude::Neutral) return;
    Side now = game.sides().side(game.world(), entity_);
    now.own.insert(now.own.begin(), {game.sides().side(game.world(), who).faction, Attitude::Despise});
    game.sides().swap(entity_, now);
    game.log("resents " + game.world().get(entity_)->name);
    foeWait_ = 0;
}

// Whether something along this way meets the one it fights.
bool Bandit::meets(Game& game, Vec3 from, Vec3 to, float width, float* along, const HitBox** box) {
    if (foe_.spot) return false;
    if (foe_.isPlayer) return game.playerOn(from, to, width, along);
    if (foe_.machine) {
        const Target* t = machineOf(game);
        float fraction = 1;
        Vec3 normal;
        if (!t || !t->hitBy(from, to, fraction, normal)) return false;
        if (along) *along = fraction * length(to - from);
        return true;
    }
    Bandit* b = game.banditAt(foe_.id);
    if (const Entity* e = b ? nullptr : namedFoe(game)) {
        // Past his axis at the closest.
        const Vec3 d = to - from, at = e->origin - from;
        const float flatSq = d.x * d.x + d.y * d.y, t = flatSq > 1e-6f ? clampf((at.x * d.x + at.y * d.y) / flatSq, 0, 1) : 0;
        const Vec3 p = from + d * t - e->origin;
        if (std::hypot(p.x, p.y) > kPersonRadius + width || p.z < -width || p.z > kPersonHeight + width) return false;
        if (along) *along = t * length(d);
        if (box) *box = nullptr;
        return true;
    }
    BodyHit hit;
    if (!b || b->dead() || !b->hitBy(from, to, hit)) return false;
    if (along) *along = hit.fraction * length(to - from);
    if (box) *box = hit.box;
    return true;
}

void Bandit::wound(Game& game, float damage, Vec3 from, const HitBox* box, const std::string& how) {
    if (foe_.spot) return;
    if (foe_.isPlayer) {
        game.hurtPlayer(damage, from, entity_, how);
        foe_.alive = game.playerAlive();
    } else if (foe_.machine) {
        if (Target* t = machineOf(game)) game.strikeTarget(*t, {damage, kHarmHealth}, t->middle(), normalize(t->middle() - from), entity_);
        foe_.alive = machineOf(game) != nullptr;
    } else if (Bandit* b = game.banditAt(foe_.id); b && !b->dead()) {
        game.strikeBody(*b, box, damage * kOnOthers, b->chest(), normalize(b->chest() - from), entity_);
        foe_.alive = !b->dead();
    } else if (namedFoe(game)) {
        game.world().damage(foe_.id, damage, entity_);
        foe_.alive = namedFoe(game) != nullptr;
    }
}

void Bandit::goesFor(EntityId who) {
    if (who != kNoEntity && named_.size() < kMostNamed && std::find(named_.begin(), named_.end(), who) == named_.end()) named_.push_back(who);
}

// Whether the player is right to shoot, though it may do nothing to him.
bool Bandit::quarryOf(Game& game) const {
    const EntityId player = game.world().player();
    const Entity* self = game.world().get(entity_);
    return self && (game.hostile(player, entity_) || lowerName(self->fields.text("factionType")) == "factiontype_mutant");
}

const Entity* Bandit::namedFoe(Game& game) const {
    if (foe_.isPlayer || std::find(named_.begin(), named_.end(), foe_.id) == named_.end() || game.banditAt(foe_.id)) return nullptr;
    const Entity* e = game.world().get(foe_.id);
    return e && e->present() && e->actor && !e->actor->dead && !e->actor->unhurt ? e : nullptr;
}

}  // namespace rage::game
