// The part of Bandit that comes down from the sky on a jet pack: soldiers whose fields say startInDropState, and
// whoever a drop ship lets go (see Bandit::dropFrom).
#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }

constexpr float kHighest = 6000;   // looks no further down for the ground
constexpr float kFastest = 700;    // units a second in free fall. Guess
constexpr float kJets = 280;       // so far above the ground they set in: as far as the clip comes down

}  // namespace

bool Bandit::dropFrom(Game& game, Vec3 from, const Vec3* land) {
    fallClip_ = named(game, "combat/drop_cycle"), landClip_ = named(game, "combat/drop_toground");
    TraceHit ground;
    if (landClip_.empty() || dead()) return false;
    if (land) ground.position = *land - Vec3{0, 0, 1};
    else if (!game.solids().trace(from, from - Vec3{0, 0, kHighest}, kShotContents, ground)) return false;
    if (from.z - ground.position.z < 120) return false;
    dropAt_ = land ? *land : from;
    dropTo_ = ground.position.z + 1, dropSpeed_ = 0, landing_ = false;
    motion_ = CharacterMotion();
    motion_.feet = before_ = from, motion_.grounded = false;
    home_ = {dropAt_.x, dropAt_.y, dropTo_};
    enter(game, State::Enter);
    dropping_ = pack_ = true;
    alias_ = fallClip_, player_.speed = 1, player_.play(clip(game, fallClip_), true, 0);
    if (!friendly_) lastKnown_ = game.playerFeet(), sinceSeen_ = 0;
    game.log("drops " + game.world().get(entity_)->name);
    return true;
}

void Bandit::fallOn(Game& game, Vec3 land) {
    if (!dropping_) return;
    dropAt_ = land, dropTo_ = land.z, home_ = land;
    if (!std::exchange(landing_, false)) return;
    alias_ = fallClip_, player_.speed = 1, player_.play(clip(game, fallClip_), true, 0.1f);
}

void Bandit::drop(Game& game, float dt) {
    if (foe_.alive) turnTo(yawTo(motion_.feet, foe_.feet), dt * 0.5f);
    const float height = motion_.feet.z - dropTo_;
    if (!landing_) {
        dropSpeed_ = std::min(kFastest, dropSpeed_ + 1066 * dt);
        // To the side as much as is left of the way down.
        const float share = clampf(dropSpeed_ * dt / std::max(1.0f, height - 0.5f * kJets), 0, 1);
        motion_.feet.x += (dropAt_.x - motion_.feet.x) * share, motion_.feet.y += (dropAt_.y - motion_.feet.y) * share;
        motion_.feet.z = std::max(dropTo_, motion_.feet.z - dropSpeed_ * dt);
        player_.update(dt);
        if (height > kJets) return;
        landing_ = true, landed_ = 0;
        alias_ = landClip_, player_.play(clip(game, landClip_), false, 0.1f);
        const AnimClip* c = player_.clip();
        const float down = c ? -c->endRoot().translation.z : 0;
        landScale_ = down > 1 ? std::max(0.0f, motion_.feet.z - dropTo_) / down : 0;
        return;
    }
    const RigidTransform moved = player_.update(dt);
    const Vec3 along = transformVector(Mat4::rotationZ(yaw_), {moved.translation.x, moved.translation.y, 0});
    const LevelSolids::Query solid(game.solids(), mover_, entity_);
    const float z = std::max(dropTo_, motion_.feet.z + moved.translation.z * landScale_);
    motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, {along.x, along.y, 0}, true, tuning_.minGroundZ, nullptr);
    motion_.feet.z = z;
    events(game);
    landed_ += dt;
    if (pack_ && jets_) {
        posed_ = false;
        pose();
        for (const char* nozzle : {"fx_jetpack_left", "fx_jetpack_right"})
            if (const JointTag* tag = model_->model.def.tag("_info", nozzle)) game.flash(transformPoint(placement(1), tagTransform(*tag, model_->model.skeleton, joints_).translation), 24);
    }
    if (player_.clip() ? player_.finished() : height <= 2) {
        dropping_ = pack_ = jets_ = false;
        motion_.velocity = {}, motion_.grounded = false;
        enter(game, State::Chase);
    }
}

}  // namespace rage::game
