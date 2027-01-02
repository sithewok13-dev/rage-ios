// How Game runs its parts; see part.h.
#include "engine/game/play/part.h"
#include "engine/game/story/action_script.h"

namespace rage::game {

Mat4 viewMatrix(const GameView& v) { return Mat4::rotationZ(v.roll) * viewFromAngles(v.eye, v.yaw, v.pitch); }

void Game::makeParts() {
    director_ = seat_ = nullptr;
    targets_.clear(), hums_.clear();
    pace_ = 1, means_.clear(), killsWith_.clear();
    parts_.clear();
    for (auto* make : {makeOpeningPart, makeEndingPart, makeFilmPart, makeTurretPart, makeLevelPart, makeRidePart, makeDrivenPart, makeScriptPart, makeLastingPart, makeScenePart, makeMemoryPart, makeOrderPart, makeWingstickPart, makeDropShipPart, makeDronePart, makeEnemyTurretPart, makeMountedGunPart, makeControlPart, makeCarGadgetPart, makeCarCombatPart, makeTowerPart, makeTownPart, makeCardPart, makeGadgetPart, makeRcBasePart, makeStanleyPart, makeMeteorPart, makeRacePart, makePaddockPart, makeContestPart, makeLegendPart, makeDefibPart, makeGiantPart, makeFirePart, makeEffectsPart, makeAnnouncementPart, makeFlarePart, makeCrowdPart, makeClothPart, makeZiplinePart, makeJointedPart, makeBalloonPart, makeStagedPart, makeCasingPart, makeThrownPart, makeWaterPart, makeGorePart, makeJumpPart, makeHumPart, makeDeedsPart, makeHintPart, makeVideoPart, makeScreenPart, makeDriveMusicPart})
        if (std::unique_ptr<GamePart> p = make()) parts_.push_back(std::move(p));
    if (options_.part) parts_.push_back(options_.part());
    registerSceneClasses(*world_);
    for (const auto& p : parts_) p->classes(*world_);
}

std::string Game::usable(const std::string& item) {
    for (const auto& p : parts_)
        if (std::string what = p->usable(*this, item); !what.empty()) return what;
    return {};
}
bool Game::useItem(const std::string& item) {
    return std::any_of(parts_.begin(), parts_.end(), [&](const auto& p) { return p->useItem(*this, item); });
}
void Game::openWorkbench() {
    for (const auto& p : parts_) p->openWorkbench(*this);
}
Screen* Game::screen() {
    for (const auto& p : parts_)
        if (Screen* s = p->screen()) return s;
    return nullptr;
}

std::string Game::partKey(const GamePart& p) const { return std::string("part ") + p.name() + " " + assets_.map; }

GamePart* Game::part(const std::string& name) {
    for (const auto& p : parts_)
        if (name == p->name()) return p.get();
    return nullptr;
}

GamePart* Game::partOn(Vec3 a, Vec3 b, float& along) {
    GamePart* first = nullptr;
    for (const auto& p : parts_)
        if (const float f = p->onWay(a, b); f <= 1 && (!first || f < along)) first = p.get(), along = f;
    return first;
}

bool Game::handsDown() const {
    return std::any_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->handsDown(); });
}

const Vehicle* Game::steered(std::vector<VehicleEvent>& happened) {
    for (const auto& p : parts_)
        if (const Vehicle* v = p->steered(happened)) return v;
    return nullptr;
}

std::vector<Game::Car*> Game::otherCars() {
    std::vector<Car*> out;
    for (const auto& p : parts_) p->vehicles(out);
    return out;
}

std::vector<Game::Mark> Game::marks() {
    std::vector<Mark> out;
    for (const auto& p : parts_) p->marks(*this, out);
    return out;
}

std::vector<Game::Mark> Game::prey(bool all) {
    std::vector<Mark> out;
    for (const Target* t : targets_)
        if (all || t->hostile()) out.push_back({t->entity(), t->middle(), {}, false, t->radius()});
    for (const Mark& m : marks())
        if (m.vehicle) out.push_back(m);
    return out;
}

void Game::markHit(bool killed) { hitMark_ = 1, killMark_ = killed; }

void Game::beginParts() {
    for (const auto& p : parts_) {
        if (options_.story && !options_.story->visiting())
            if (const auto it = options_.story->extras().find(partKey(*p)); it != options_.story->extras().end()) {
                StateIo io(it->second);
                p->state(io);
            }
        p->begin(*this);
    }
}

bool Game::failed() const {
    return std::any_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->failed(); });
}

bool Game::finished() const {
    return std::any_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->finished(); });
}

void Game::noteSounds() {
    for (; noted_ < sounds_.size(); ++noted_) {
        const SoundCue c = sounds_[noted_];
        for (const auto& p : parts_) p->heard(*this, c);
    }
}

void Game::storeParts() {
    noteSounds();
    for (const auto& p : parts_) {
        StateIo io;
        p->state(io);
        if (!options_.story->visiting()) options_.story->extras()[partKey(*p)] = std::move(io.bytes());
    }
}

// True while one of them has the picture.
bool Game::stepParts(const GameInput& in) {
    hums_.clear();
    tore_ = false;
    for (const auto& p : parts_) p->step(*this, in);
    targets_.clear();
    seat_ = nullptr;
    for (const auto& p : parts_) {
        p->targets(*this, targets_);
        if (!seat_ && playerAlive() && p->seat(1)) seat_ = p.get();
    }
    GamePart* const before = director_;
    director_ = nullptr;
    for (const auto& p : parts_)
        if (!director_ && p->view(1)) director_ = p.get();
    if (director_ && phase_ == Phase::Playing) phase_ = Phase::Cinematic;
    if (director_) {
        fade_ = director_->view(1)->fade;  // from there the picture comes back
        useHeld_ = in.use, jumpHeld_ = in.jump, fireHeld_ = in.fire || in.use;  // meant for the film
    }
    if (before && !director_) backFromFilm();
    return director_ != nullptr;
}

// The level goes on without the player.
void Game::stepDirected(bool skipping) {
    useTarget_ = kNoEntity;
    const char* const prompt = director_->prompt();
    prompt_ = prompt ? prompt : "";
    before_ = motion_.feet, eyeBefore_ = eyeHeight_;
    motion_.velocity = {};
    if (people_) {
        Listener who;
        who.feet = motion_.feet, who.eye = playerEye(), who.yaw = yaw_, who.skipping = skipping;
        people_->step(*world_, who);
        passSpeech();
    }
    // Enemies wait, but who falls does not stop half way.
    for (const std::unique_ptr<Bandit>& b : bandits_)
        if (const Entity* e = b->dead() ? world_->get(b->entity()) : nullptr; e && e->present()) b->step(*this, 1.0f / kTicksPerSecond);
    world_->step();
    digest();
    if (options_.story) options_.story->step(*world_);
    solids_->follow(*world_);
}

void Game::restThreads() {
    floorWay_.rest(), lastStretch_.rest();
    for (const auto& p : parts_) p->settle();
}

}  // namespace rage::game
