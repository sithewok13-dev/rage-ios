// How a Bandit gets over things, into a level and, dead, down to the ground.
#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr float kSettleIn = 0.25f;     // seconds to get from where it stands onto the line of the clip
constexpr float kFree = 0.7f;          // seconds until the next one may follow over the same thing
constexpr float kRough = 100, kSlope = 160, kNothingBelow = 400;  // how far up a move along the ground may lead; how deep holes are
constexpr float kThrows = 150;  // units a second; with less the way of dying looks better. Guess
constexpr float kHangs = 0.12f;        // seconds a dead body may be off the ground before it falls
constexpr float kSunk = 90;            // below the floor at the end of a clip
constexpr float kLanding = 96, kLandingAside = 24, kFarDown = 150;  // how far from the floor a way in may end
constexpr float kGoneAfter = 25, kGoneFrom = 500;  // seconds and distance
constexpr float kViewHalf = 0.9f;                  // radians to each side that the player may see

Vec3 turned(Vec3 v, float yaw) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}
float yawOf(Quat q) {
    const Vec3 x = rotate(q, {1, 0, 0});
    return std::atan2(x.y, x.x);
}

bool onSunk(Game& game, Vec3 feet, TraceHit& floor) {
    return game.solids().trace(feet + Vec3{0, 0, kSunk}, feet, kContentsSolid | kContentsMonsterClip, floor) && floor.normal.z > 0.6f;
}

}  // namespace

const NavMesh& Bandit::nav(const Game& game) const {
    const GameAssets& a = game.assets();
    return large_ && !a.largeNav.empty() ? a.largeNav : a.nav;
}

bool Bandit::startWay(Game& game, State as, std::vector<std::string> clips, Vec3 from, float yaw, const Vec3* to) {
    Way way;
    Vec3 end = from;
    float turn = yaw;
    std::shared_ptr<const AnimClip> first;
    for (const std::string& name : clips) {
        const std::shared_ptr<const AnimClip> c = clip(game, name);
        if (!c || c->additive() || c->lastFrame() < 1) break;
        if (!first) first = c;
        way.clips.push_back(name);
        // How far the root goes in all, along its way.
        Vec3 last;
        for (int f = 1; f <= int(c->lastFrame()); ++f) {
            const Vec3 p = c->root(float(f)).translation;
            way.length += length(p - last), last = p;
        }
        end += turned(c->endRoot().translation, turn);
        turn += yawOf(c->endRoot().rotation);
    }
    if (!first) return false;
    TraceHit ground;
    // Let down from a hook it stands on the first floor there is, however much further the clip goes.
    const Entity* const self = game.world().get(entity_);
    const bool hangs = self && self->bindParent != kNoEntity && end.z < from.z;
    if (to) way.miss = *to - end;
    // Nobody said where it ends: on the ground, if that is where the clip seems to go. Under some floors is another, but
    // the path data know which one is meant.
    else if (const NavHit floor = hangs ? NavHit() : nav(game).nearest(end, kLanding); floor.area && std::hypot(floor.position.x - end.x, floor.position.y - end.y) < kLandingAside) {
        way.miss = {0, 0, floor.position.z - end.z};
        // In open country the path data follow the ground only roughly.
        if (!game.assets().roads.empty() && game.solids().trace({end.x, end.y, floor.position.z + kRough}, {end.x, end.y, floor.position.z - kRough}, kShotContents, ground)) way.miss = ground.position - end;
    }
    // One that drops from high up may go well through it.
    else if (game.solids().trace({end.x, end.y, hangs ? std::max(from.z, end.z + 40) : end.z + (from.z - end.z > 150 ? 100 : 40)}, end - Vec3{0, 0, 60}, kShotContents, ground)) way.miss = ground.position - end;
    // Up a slope it would end below the ground, with nothing to stand on. But whoever leaps far down goes down, wherever that is.
    else if (!hangs && from.z - end.z < kFarDown && !game.solids().trace(end, end - Vec3{0, 0, kNothingBelow}, kShotContents, ground) && game.solids().trace({end.x, end.y, std::max(from.z, end.z) + kSlope}, end, kShotContents, ground)) way.miss = ground.position - end;
    // The floor may still be above where that ends: then it comes up to it on the way there, and not all at once at the end.
    if (const Vec3 at = end + way.miss; onSunk(game, at, ground)) way.miss.z += ground.position.z + 0.5f - at.z;
    way.after = fighting() || as == State::Enter ? State::Chase : State::Idle;
    way.off = motion_.feet - from, way.turn = std::remainder(yaw_ - yaw, 2 * kPi);
    way.place = way.from = from, way.yaw = way.fromYaw = yaw, way.to = end + way.miss;
    enter(game, as);
    way_ = std::move(way);
    motion_.velocity = {}, motion_.stepOffset = 0;
    alias_ = way_.clips[0];
    player_.speed = 1;
    player_.play(first, false, as == State::Enter ? 0 : 0.12f);
    return true;
}

// Over what the path data have there. False: it has to find another way.
bool Bandit::traverse(Game& game, size_t traversal, Vec3 from) {
    const std::vector<AasTraversal>& all = nav(game).traversals();
    if (!moves_ || traversal >= all.size() || traversal >= moveOf_.size() || moveOf_[traversal] < 0) return false;
    const AasTraversal& t = all[traversal];
    for (const std::unique_ptr<Bandit>& b : game.bandits())
        if (b.get() != this && b->state_ == State::Traverse && b->large_ == large_ && b->way_.traversal == int(traversal) && b->way_.time < kFree) {
            // One after the other.
            wish_ = {}, stuck_ = 0;
            turnTo(std::atan2(t.heading[1], t.heading[0]), 1 / 60.0f);
            return true;
        }
    if (!startWay(game, State::Traverse, moves_->chain(moveOf_[traversal], game.rng()), from, std::atan2(t.heading[1], t.heading[0]), &t.end)) {
        moveOf_[traversal] = -1;
        return false;
    }
    way_.traversal = int(traversal);
    if (const Entity* e = game.world().get(entity_)) game.log("traverse " + e->name + " " + t.animation.substr(t.animation.rfind('/') + 1));
    return true;
}

// By one that stands in the level as an entity. It leads to its target.
bool Bandit::traverseTo(Game& game, const Entity& t) {
    const std::string name = t.fields.text("traversalAnim");
    const int move = moves_ ? moves_->find(name, weapon_.animPrefix, true) : -1;
    if (move < 0) return false;
    const Entity* end = t.targets.empty() ? nullptr : game.world().find(t.targets[0]);
    if (!startWay(game, State::Traverse, moves_->chain(move, game.rng()), t.origin, std::atan2(t.axis.x.y, t.axis.x.x), end ? &end->origin : nullptr)) return false;
    if (const Entity* e = game.world().get(entity_)) game.log("traverse " + e->name + " " + name.substr(name.rfind('/') + 1) + " of " + t.name);
    return true;
}

// Some are told to come in by such an entity: by name, or by any that is meant for their class.
void Bandit::findGate(Game& game, const Entity& self) {
    gate_ = kNoEntity, gateFor_ = 0;
    if (const Entity* named = game.world().find(self.fields.text("aiEditable.spawnSettings.initialTarget")); named && named->className == "idInfoTraversal") {
        gate_ = named->id;
        return;
    }
    if (self.fields.text("aiEditable.spawnSettings.initialState") != "AIOVERRIDE_FORCE_MOVE_TO_TRAVERSAL") return;
    float nearest = 1e9f;
    std::vector<std::pair<float, EntityId>> can;
    for (const Entity& e : game.world().entities()) {
        if (e.className != "idInfoTraversal" || !e.fields.boolean("enabled", true) || !moves_ || moves_->find(e.fields.text("traversalAnim"), weapon_.animPrefix, true) < 0) continue;
        bool meant = false;
        for (const char c : {'A', 'B', 'C', 'D', 'E'}) meant |= e.fields.boolean(std::string("class") + c) && self.fields.boolean(std::string("aiEditable.movement.useTraversalClass") + c);
        if (!meant) continue;
        const float d = length(e.origin - motion_.feet);
        can.push_back({d, e.id}), nearest = std::min(nearest, d);
    }
    can.erase(std::remove_if(can.begin(), can.end(), [&](const auto& c) { return c.first > 1.3f * nearest + 60; }), can.end());
    if (!can.empty()) gate_ = can[game.rng()() % can.size()].second;
}

// One step along the clips, with nothing in the way.
void Bandit::moveOn(Game& game, const RigidTransform& moved) {
    Way& w = way_;
    w.place += turned(moved.translation, w.yaw);
    w.yaw += yawOf(moved.rotation);
    w.gone += length(moved.translation);
    const float along = w.length > 1 ? clampf(w.gone / w.length, 0, 1) : 1;
    const float settled = clampf(w.time / kSettleIn, 0, 1), left = 1 - settled * settled * (3 - 2 * settled);
    motion_.feet = w.place + w.off * left + w.miss * along;
    yaw_ = std::remainder(w.yaw + w.turn * left, 2 * kPi);
    motion_.velocity = {}, motion_.grounded = false;
    (void)game;
}

void Bandit::stepWay(Game& game, float dt) {
    way_.time += dt;
    animate(game, dt);
    if (!player_.finished()) return;
    if (++way_.at < way_.clips.size()) {
        if (std::shared_ptr<const AnimClip> next = clip(game, way_.clips[way_.at])) {
            alias_ = way_.clips[way_.at];
            player_.play(std::move(next), false, 0.08f);
            return;
        }
    }
    motion_.velocity = {}, motion_.grounded = false;
    // The clip may go further down than the floor here is.
    TraceHit floor;
    if (onSunk(game, motion_.feet, floor)) motion_.feet.z = floor.position.z + 0.5f;
    if (state_ == State::Enter || way_.comes) home_ = motion_.feet, homeYaw_ = yaw_;  // there may be no way out of where it came from; see calm()
    enter(game, way_.after);
}

// ---- The dead.

bool Bandit::startFalling(Game& game) {
    if (stiff_ || !model_ || !Ragdoll::fits(model_->model.skeleton)) return false;
    pose();
    const Skeleton& skeleton = model_->model.skeleton;
    const JointMatrix place = toMatrix(RigidTransform{axisAngle({0, 0, 1}, yaw_), motion_.feet + Vec3{0, 0, hop_ + motion_.stepOffset}});
    std::vector<JointMatrix> joints(joints_.size());
    for (size_t i = 0; i < joints.size(); ++i) joints[i] = place * joints_[i];
    // Each part goes on as the animation had it move.
    std::vector<JointMatrix> now, then;
    float seconds = 0;
    if (const AnimClip* c = player_.clip(); c && !player_.finished() && player_.frame() > 1) {
        Pose p;
        c->sample(player_.frame(), skeleton, p), modelMatrices(skeleton, p, now);
        c->sample(player_.frame() - 1, skeleton, p), modelMatrices(skeleton, p, then);
        seconds = 1 / float(std::max(1, c->framesPerSecond()));
    }
    const Vec3 falls = motion_.grounded ? Vec3{} : motion_.velocity;
    const auto speed = [&](int j) {
        if (seconds <= 0) return falls;
        return falls + turned((transformPoint(now[size_t(j)], {}) - transformPoint(then[size_t(j)], {})) * (1 / seconds), yaw_);
    };
    if (!doll_.start(skeleton, joints, speed, motion_.feet + Vec3{0, 0, tuning_.capsule.radius + 12}, game.solids())) return false;
    if (lengthSq(thrownBy_) > 0) doll_.push(thrownBy_), thrownBy_ = {};
    if (const Entity* e = game.world().get(entity_)) game.log("falls " + e->name);
    posed_ = false;
    return true;
}

void Bandit::throwBody(Vec3 velocity) {
    if (gone_ || (sits_ && !stands_) || length(velocity) < kThrows) return;
    if (doll_.active()) doll_.wake(), doll_.push(velocity);
    else thrownBy_ = velocity;
}

void Bandit::fall(Game& game, float dt) {
    dead_ += dt;
    if (doll_.active() || player_.finished()) hushClip(game);
    if (gone_) return;
    // Those the data have fade away do so when nobody is near, nor looks at them.
    const Vec3 off = motion_.feet + Vec3{0, 0, 20} - game.playerEye();
    if (fades_ > 0 && dead_ > kGoneAfter && length(off) > kGoneFrom) {
        const bool turned = std::fabs(std::remainder(std::atan2(off.y, off.x) - game.yaw(), 2 * kPi)) > kViewHalf;
        if (!turned && game.solids().sees(game.playerEye(), game.playerEye() + off)) dead_ = kGoneAfter - 0.5f;  // looks again a little later
    }
    if (fades_ > 0 && dead_ > kGoneAfter && length(off) > kGoneFrom) {
        gone_ = searched = true;
        doll_ = Ragdoll();
        return;
    }
    if (doll_.active()) {
        if (doll_.resting()) {
            if (--fallWait_ > 0) return;
            fallWait_ = 40 + int(game.rng()() % 20);
            if (!doll_.supported(game.solids())) doll_.wake();
            return;
        }
        doll_.step(dt, game.solids());
        const Vec3 m = doll_.middle();
        if (m.z < home_.z - 2000) gone_ = searched = true, doll_ = Ragdoll();  // no ground there at all
        else motion_.feet = {m.x, m.y, doll_.lowest()};
        yawBefore_ = yaw_, motion_.stepOffset = 0, hop_ = 0;
        posed_ = false;
        return;
    }
    checkFloor(game);
    if (stiff_ && player_.finished() && motion_.grounded && inState_ > 1) return;
    tuning_.capsule.height = 2 * tuning_.capsule.radius;
    motion_.step(dt, {}, 0, tuning_, LevelSolids::Query(game.solids(), mover_, entity_));
    if (motion_.feet.z < home_.z - 2000) motion_.feet = home_, motion_.velocity = {};
    animate(game, dt);
    hop_ *= std::exp(-10 * dt);
    airborne_ = motion_.grounded ? 0 : airborne_ + dt;
    // The clip says when the body is to fall by itself. It also does when the clip is over, when it hangs in the
    // air, and when the clip would put it into a wall.
    bool now = player_.finished() || airborne_ > kHangs || lengthSq(thrownBy_) > 0;
    if (const AnimEvents* list = !now && player_.clip() && model_ ? model_->model.def.eventsOf(player_.clip()->name()) : nullptr)
        for (const AnimEvent& e : list->events) now |= e.type == "ae_startRagdoll" && player_.frame() >= float(e.frame);
    if (!now && model_ && --fallWait_ <= 0) {
        fallWait_ = 5;
        pose();
        const Vec3 inside = motion_.feet + Vec3{0, 0, tuning_.capsule.radius + 12};
        for (const char* part : {"head", "lefthand", "righthand", "leftfoot", "rightfoot", "hips"}) {
            const int j = model_->model.skeleton.find(part);
            if (j < 0) continue;
            const Vec3 p = motion_.feet + turned(transformPoint(joints_[size_t(j)], {}), yaw_);
            TraceHit hit;
            now |= p.z > motion_.feet.z + 6 && game.solids().trace(inside, p, kContentsSolid, hit) && hit.normal.z < 0.5f;
        }
    }
    if (now && !startFalling(game) && !stiff_ && player_.finished() && motion_.grounded) stiff_ = true;  // there is nothing to fall with
}

}  // namespace rage::game
