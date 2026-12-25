// How Game runs its parts; see part.h.
#include "engine/game/play/part.h"
#include "engine/game/story/action_script.h"

namespace rage::game {

Mat4 viewMatrix(const GameView& v) { return Mat4::rotationZ(v.roll) * viewFromAngles(v.eye, v.yaw, v.pitch); }

void Game::makeParts() {
    director_ = nullptr;
    parts_.clear();
    for (auto* make : {makeFilmPart, makeTurretPart, makeScenePart})
        if (std::unique_ptr<GamePart> p = make()) parts_.push_back(std::move(p));
    if (options_.part) parts_.push_back(options_.part());
    registerSceneClasses(*world_);
    for (const auto& p : parts_) p->classes(*world_);
}

std::string Game::partKey(const GamePart& p) const { return std::string("part ") + p.name() + " " + assets_.map; }

void Game::beginParts() {
    for (const auto& p : parts_) {
        if (options_.story)
            if (const auto it = options_.story->extras().find(partKey(*p)); it != options_.story->extras().end()) {
                StateIo io(it->second);
                p->state(io);
            }
        p->begin(*this);
    }
}

void Game::storeParts() {
    for (const auto& p : parts_) {
        StateIo io;
        p->state(io);
        options_.story->extras()[partKey(*p)] = std::move(io.bytes());
    }
}

// True while one of them has the picture.
bool Game::stepParts(const GameInput& in) {
    for (const auto& p : parts_) p->step(*this, in);
    GamePart* const before = director_;
    director_ = nullptr;
    for (const auto& p : parts_)
        if (!director_ && p->view(1)) director_ = p.get();
    if (director_ && phase_ == Phase::Playing) phase_ = Phase::Cinematic;
    if (before && !director_) backFromFilm();
    return director_ != nullptr;
}

// The level goes on without the player.
void Game::stepDirected() {
    useTarget_ = kNoEntity, prompt_.clear();
    before_ = motion_.feet, eyeBefore_ = eyeHeight_;
    motion_.velocity = {};
    if (people_) {
        Listener who;
        who.feet = motion_.feet, who.eye = playerEye(), who.yaw = yaw_;
        people_->step(*world_, who);
        passSpeech();
    }
    world_->step();
    digest();
    if (options_.story) options_.story->step(*world_);
    solids_->follow(*world_);
}

}  // namespace rage::game
