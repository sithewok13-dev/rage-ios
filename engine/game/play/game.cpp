#include "engine/game/play/jointed_part.h"
#include "engine/game/play/part.h"
#include "engine/game/play/way_out.h"
#include "engine/game/play/zipline.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/town/town_part.h"

#include "engine/audio/sound_library.h"
#include "engine/render/screen.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {
namespace {

constexpr float kOtherFloor = 100;  // so much higher or lower somebody is to be looked for above or below
constexpr float kFightNear = 1000;  // on foot, whoever fights the player from so near
constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kShotLightFor = 0.13f;  // the game says 0.066, but then the light of a machine gun would go on and off with each shot
constexpr float kGotSeen = 1.2f;    // seconds; who had so long to read what he got has read it
constexpr size_t kGotAtOnce = 4;    // names of things in one message

// Chosen by feel: the data does not say how fast people run.
constexpr uint64_t kSensesHum = 1 << 22;
constexpr float kClimbSpeed = 130, kOverEdge = 0.4f;
constexpr float kPlayedOnce = 120;  // seconds that a piece of music may take, at a guess
constexpr const char* kRungSound = "footsteps/boots/ladder_metal";
constexpr float kUnderLine = 30;
constexpr float kRunSpeed = 200, kSprintSpeed = 300, kCrouchSpeed = 95, kGravity = 1066, kJumpHeight = 48;  // a desk in the door of the distillery wants 44
constexpr float kRadius = 16, kStepHeight = 20;
constexpr float kReach = 110;             // of the use button
constexpr float kSheet = 48;              // half of what a sheet to use covers
constexpr float kTakeRadius = 58;         // walking over things picks them up
constexpr float kFastestRide = 3000, kRideEnds = 250, kSlowestRide = 150;         // on a zipline; its braking is in the data, where that begins is not
constexpr float kDeepFall = 150, kPitWide = 500;              // further down than one gets up again; no pit is wider
constexpr float kStaysLong = 60, kOnwards = 1500;            // seconds of walking about in one place, and how far on from there
constexpr float kDeepHall = 400, kHallWide = 3000, kTriesInHall = 15, kTriesInHallAtAll = 60;  // the same for a hall. Guess
constexpr float kFarFromFloor = 300;  // of the paths: nobody is meant to be there. Guess
constexpr float kTriesAfterFall = 5, kTriesAtAll = 20;       // seconds of walking about there before it is looked at. Guess
constexpr float kWedgeWide = 90, kTriesInGap = 8, kNiche = 250, kTriesInNiche = 40;            // the same for a gap hardly wider than himself. Guess
constexpr float kSamePlace = 1200;        // two falls are not further apart than that
constexpr float kThrownFor = 5;            // seconds in the air, no longer
constexpr float kSafeFall = 900;          // units per second
// Falls hurt in three steps, and the data say how much each does. From what speeds is a guess.
constexpr float kHardFall = 1200, kFatalFall = 1567;
constexpr float kAfterShot = 0.4f;        // seconds until one sprints again. Guess
// How health comes back by itself: seconds after the last hit, and how much a second. GUESSES: the data only has the
// numbers of what makes it faster. Whoever times it in the original changes it here.
constexpr struct {
    float after, perSecond;
} kHealsBack = {4, 10}, kHealsBackHard = {6, 6};  // the second from Hard on
constexpr int kFast = 60;                 // steps of the level in one of the game while a cinematic is passed over
constexpr uint64_t kMusic = 1ull << 41, kLineSound = 1ull << 40;  // owners of sounds besides entities
constexpr const char* kHandsModel = "player/fp_hands.md6";

// Something solid closer to it than this belongs to the thing itself or to what it is fixed to.
constexpr float kFarOff = 24;
constexpr float kNear = 400;  // what may be used at all
constexpr float kBeforeRungs = 6;
constexpr float kEdge = 60, kDeep = 300;  // no waking up so close to such a fall
constexpr float kMostCover = 2.5f;  // pictures full of smoke and blood from explosions and hits, on top of each other
constexpr float kGrip = 30;  // so far below a zipline hangs what one takes hold of
constexpr float kShutNear = 1500;
constexpr float kFarOn = 1200;
constexpr float kBackFromGuns = 2500;  // so far back at most, rather than to wake up before a gun. Guess
constexpr float kGunSees = 2000;  // no waking up so close before a hostile gun. Guess
constexpr size_t kLately = 60;
constexpr float kDeadlyWithin = 10;  // seconds after coming back
constexpr int kDeadly = 2;
constexpr int kNoOtherWay = 6;  // so often by the same thing on his way, and he comes back behind it
constexpr int kAbyss = 3;  // so often in the same one, and he comes back by his vehicle
constexpr int kBeforeHeFell = 6;  // seconds
constexpr float kUnderLift = 400;  // so far below it one still fell down its shaft
constexpr float kFloorBelow = 200;  // a place to come back to has one this close
constexpr float kEarlier = 300;  // so far apart are the places kept to go back to
constexpr float kPeace = 6, kSoonAgain = 60;  // seconds that nobody harms somebody who is back; what counts as the same fight
constexpr float kGreat = 450;  // health of those who keep their wounds when the player dies: two clips, which is what he comes back with, do not bring them down
constexpr float kSettlerRadius = 14;
constexpr float kPushFor = 0.6f;   // seconds of pushing until a settler lets the player by
constexpr float kUnitsPerMeter = 39.37f;
constexpr float kBackOnRoad = 2500;  // from where somebody died in the vehicle
constexpr size_t kMostDead = 12;   // of those made during play who stay lying about
constexpr float kNearDead = 400;
constexpr float kParkedSeen = 6000;
constexpr float kHandsDown = 24;   // how far the hands sink to be out of the picture
constexpr float kInSurface = 70;
constexpr float kCalm = 4;  // seconds without a fight until dying leads back to here

bool isFighter(const Entity& e) { return e.className == "idAI2" || e.className == "idTurretGunner"; }

constexpr float kPanelsSeen = 3000;

float decay(float v, float seconds) { return std::max(0.0f, v - kStep / seconds); }

// Vertical field of view of a 16:9 picture that is this wide.
float verticalFov(float horizontal) { return 2 * std::atan(std::tan(horizontal / 2) * 9 / 16); }

Mat4 matrix(Vec3 origin, const Axis& a, Vec3 scale = {1, 1, 1}) {
    Mat4 m;
    const Vec3 axes[3] = {a.x * scale.x, a.y * scale.y, a.z * scale.z};
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m.at(r, c) = axes[c][r];
    for (int r = 0; r < 3; ++r) m.at(r, 3) = origin[r];
    return m;
}

// Axes with x along a direction.
Axis along(Vec3 x) {
    Axis a;
    a.x = normalize(x, {1, 0, 0});
    a.y = normalize(cross(std::fabs(a.x.z) < 0.99f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, a.x));
    a.z = cross(a.x, a.y);
    return a;
}

}  // namespace

const char* phaseName(Game::Phase p) {
    static const char* names[] = {"playing", "cinematic", "dead", "complete"};
    return names[size_t(p)];
}

Game::Game(const GameAssets& assets) : assets_(assets) {}
Game::~Game() {
    if (!belongings_) return;
    const Inventory::State had = inventory_.state();
    for (const auto& [item, n] : had.items) belongings_->last[lowerName(item)] = n;
    for (const Inventory::Weapon& w : had.weapons) belongings_->last[lowerName(w.name)] = 1;
    belongings_->game = nullptr;
}

bool Game::start(const GameOptions& options, std::string& error) {
    floorWay_.reset(), lastStretch_.reset();  // they work on what was there before
    if (!assets_.settled()) return error = "The paths of the level are not there yet.", false;  // see GameAssets::settle
    options_ = options;
    world_.reset();
    talk_.clear();
    bandits_.clear(), banditOf_.clear(), pickups_.clear(), sounds_.clear(), noted_ = 0, effects_.clear(), marks_.clear(), shotLights_.clear(), show_.clear(), silenced_.clear(), objects_.clear(), dummies.clear();
    ride_.clear(), doorMiddles_.clear(), lately_.clear(), wayOut_.clear(), outSearch_.drop(), searchOut_ = 0, wallBefore_ = gapBefore_ = farBefore_ = {}, obstacle_.reset(), tries_.drop(), sway_.drop(), hold_.drop(), noCar_.drop(), missed_ = 0, ledge_ = {};
    walls_.clear(), blockers_.clear(), grindsAt_ = wayBlocked_ = wayBomb_ = wayBombGate_ = wayGate_ = wayOpener_ = wayFlame_ = wayValve_ = wayFor_ = carLeftFor_ = viewFor_ = lastRounds_ = roundsAt_ = kNoEntity, outOfReach_.clear(), sought_ = {}, noBombCar_ = 0, shutRoad_ = {}, shutWalls_.clear(), fieldAsked_ = wallAsked_ = {1e9f, 0, 0}, liftCalled_ = {}, gates_.clear(), fields_.clear(), behindIt_.clear(), allBehind_.clear(), gatesKnown_ = false, staysShut_ = {}, endsJob_.clear(), behind_.clear(), openedFor_ = kNoEntity, barFrom_.clear(), lacking_.clear(), notHere_.clear(), warned_.clear(), exitsKnown_ = false, storyWaits_.clear();
    climbing_ = false, stepOver_ = {};
    complete_ = false;
    rng_.seed(options.seed), looksRng_.seed(options.seed), luckRng_.seed(options.seed * 2654435761u + 77);
    people_.reset(), car_.reset();
    news_.clear(), got_.clear(), gotHint_.clear(), gotFor_ = saidNothing_ = newJobFor_ = 0, opened_.clear(), searched_.clear();
    saveWish_ = acceptHeld_ = recoverHeld_ = wayKnown_ = wayToCar_ = false;
    sinceSave_ = sinceSpare_ = 0, carLook_ = {};
    Story* const story = options.story;
    WorldOptions w;
    if (story) {
        if (lowerName(story->map()) != lowerName(assets_.map)) return error = assets_.map + ": the campaign is in " + story->map(), false;
        // The answers go through this game, which only lives as long as its level. Between two levels they are what it
        // knew last.
        if (belongings_) belongings_->game = nullptr;
        belongings_ = std::make_shared<Belongings>();
        belongings_->game = this;
        story->setItemStore({[this, b = belongings_](const std::string& item) {
                                 if (b->game) return inventory_.count(item);
                                 const auto it = b->last.find(lowerName(item));
                                 return it == b->last.end() ? 0 : it->second;
                             },
                             [this, b = belongings_](const std::string& item, int n) {
                                 if (!b->game) return;
                                 if (n < 0) spend(item, std::min(-n, inventory_.count(item)));
                                 else if (give(item, n, true) > 0 && isWeapon(item) && ticks_ > 0) selectWeapon(item);
                             }});
        w = story->worldOptions();
        jobs_.reset();
    } else {
        w.seed = options.seed;
        jobs_ = std::make_unique<JobLog>(*assets_.decls);
    }
    w.clock = uint64_t(options.clock) * kTicksPerSecond;
    world_ = std::make_unique<World>(*assets_.decls, story ? story->jobs() : *jobs_);
    nature_ = assets_.nature;
    if (assets_.game) {
        const auto sounds = std::make_shared<SoundLibrary>(makeGameSoundSource(*assets_.game), SoundLibrary::Options{false, 0});
        world_->setSoundSeconds([sounds, game = assets_.game](const std::string& name, bool voiceOver) { return sounds->seconds(name, voiceOver); });
        if (!nature_)
            nature_ = [sounds, game = assets_.game](const std::string& name) {
                const auto decl = sounds->find(name);
                return decl ? SoundNature{decl->parms.has(SoundParms::Looping), decl->parms.channel} : SoundNature();
            };
    }
    makeParts();
    sides_ = std::make_unique<Allegiance>(*assets_.decls);
    Allegiance::classes(*world_);
    // A job with a stand for a shooter is all in the script; the rest of such a map is done by hand and stays that way.
    const JobTrip* trip = story ? story->trip() : nullptr;
    const Field* job = trip ? assets_.decls->find("job", trip->job) : nullptr;
    stand_ = job && job->boolean("edit.sniperMission");
    const std::string& script = stand_ ? assets_.jobScript : assets_.script;
    if (!script.empty()) useLevelScript(*world_, script, stand_ ? std::vector<std::string>() : assets_.scriptParts);
    // What opens what it says also where all that is done by hand.
    openers_.read(script.empty() ? assets_.jobScript : script);
    if (!world_->load(assets_.entities, assets_.map, assets_.volumes, w, error)) return false;
    if (story && world_->renewed()) story->forget(assets_.map);
    solids_ = std::make_unique<LevelSolids>(assets_.solids);
    lost_ = 0, noWayFor_ = beforePart_ = unreached_ = noGrinder_ = 0, wayAsked_ = false, straight_ = notStraight_ = false;
    solids_->collect(*world_, assets_.shapes);
    for (const Entity& e : world_->entities())
        if (openers_.untouched(*world_, e)) solids_->stay(e.id);
    if (w.state && !w.resume && !world_->renewed())
        for (EntityId id : solids_->leftStanding(*world_)) world_->setHidden(id, true);

    // The player.
    const Field* def = assets_.decls->find("entitydef", "player");
    const Field none;
    const Field& body = def && def->find("edit") ? *def->find("edit") : none;
    standEye_ = std::min(kStandHeight - 2, float(body.vector("actorConstants.perception.eyeOffset", {0, 0, 86}).z));
    crouchEye_ = std::max(kCrouchHeight - 8, float(body.vector("actorConstants.perception.crouchedEyeOffset", {0, 0, 32}).z));
    stepSound_ = body.text("actorConstants.actorSounds.sndFootsteps");
    static const char* const kGaits[] = {"", "_Sprint", "_SlowWalk", "_CrouchWalk", "_Landing"};
    for (size_t i = 0; i < size_t(Gait::Count); ++i) stepTables_[i] = lowerName(body.text(std::string("actorConstants.footstepEffectTable") + kGaits[i]));
    senses_.begin(*assets_.decls, assets_.senses, body.text("playerProps")), hurts_.clear();
    tuning_ = MotionTuning();
    tuning_.capsule.radius = kRadius, tuning_.capsule.height = kStandHeight;
    tuning_.stepHeight = kStepHeight, tuning_.gravity = kGravity, tuning_.walkSpeed = kRunSpeed;
    motion_ = CharacterMotion();
    phase_ = Phase::Playing;
    ticks_ = 0, roomAgain_ = 0, rest_ = 0, ahead_ = 1;
    rising(false, 1);
    kicking_ = sprints_ = false, healWait_ = sprintWait_ = 0;
    pitch_ = kick_ = kickYaw_ = kickHold_ = walked_ = stride_ = handsMove_ = healing_ = pushing_ = letGo_ = onEdge_ = hurt_ = hitMark_ = fallSpeed_ = deadFor_ = messageFor_ = fade_ = calmFor_ = muzzleFlash_ = sparedFor_ = 0;
    sinceHurt_ = sinceBack_ = 1e9f;
    fallen_ = deadlyPlace_ = inRow_ = abyss_ = sameAbyss_ = 0, stirred_ = false, landed_ = -10, earlier_.clear();
    fall_ = {}, wedged_ = {}, niche_ = {}, lid_ = {}, liftAway_ = {}, offLift_ = {}, begins_ = true;
    eyeHeight_ = eyeBefore_ = standEye_;
    crouching_ = jumpHeld_ = useHeld_ = healHeld_ = fireHeld_ = killMark_ = false;
    kills_ = 0;
    playerDamage_ = 1, lens_ = {};
    film_ = {};
    useTarget_ = kNoEntity;
    travels_.clear();
    tapped_ = {};
    musicUntil_ = 0, scriptMusic_ = false;
    mission_.clear(), music_.clear(), prompt_.clear(), objective_.clear(), title_.clear(), text_.clear(), area_.clear();

    // What the level gives a player who starts right here.
    hands_ = assets_.model(kHandsModel);
    if (story) beginStory();
    arm();
    if (story) {
        const std::map<std::string, int> given = story->releaseItems();
        for (const auto& [item, n] : given) give(item, n, true);
        if (given.count("weapon/pistol")) equip("weapon/pistol");
    }

    // Everyone and everything that can matter.
    collectThings();
    for (const Entity& e : world_->entities()) {
        if (const auto it = assets_.objects.find(lowerName(e.name)); it != assets_.objects.end() && it->second.mesh != kNone)
            objects_.push_back({e.id, it->second}), objects_.back().second.blinks = lowerName(e.fields.text("renderModelInfo.customMaterial")).find("_strobe") != std::string::npos || e.className == "idProp_Explosive",
                objects_.back().second.scenery = !objects_.back().second.blinks && isScenery(*world_, e), objects_.back().second.ownLamps = hasOwnLamps(e);
        showSpawned(e);
        // A door is held by its hinge; one aims for the middle of the leaf, wherever that is.
        if (e.className == "idDoor_Parametric" && assets_.shapes)
            if (const std::shared_ptr<const SolidShape> shape = assets_.shapes(doorLeaf(e)); shape && !shape->mesh.empty())
                doorMiddles_[e.id] = shape->mesh.bounds().center();
        // So does what one takes hold of far from where it is hung up.
        if (e.className == "idMover" && !e.fields.text("scriptObject.type").empty())
            if (const std::shared_ptr<const ClipVolume> grip = world_->volume(lowerName(e.fields.text("clipModelInfo.clipModelName"))))
                if (const Aabb b = grip->bounds({}, Axis()); b.min.z > kFarOff || b.max.z < -kFarOff) doorMiddles_[e.id] = b.center();
        listPickup(e);
    }
    world_->setSpared([this](EntityId who, EntityId by) {
        if (by != world_->player() || who == by) return false;
        const Bandit* const b = banditAt(who);
        return !b || !b->quarry();
    });
    world_->setSight([this](Vec3 feet) {
        const Vec3 eye = playerEye(), d = feet - eye;
        if (film_.running) return World::Sight::None;  // what a film shows keeps its time
        for (const float up : {15.0f, 40.0f, 65.0f})
            if (solids_->sees(feet + Vec3{0, 0, up}, eye)) return std::fabs(std::remainder(std::atan2(d.y, d.x) - yaw_, 2 * kPi)) < radians(45.0f) ? World::Sight::Ahead : World::Sight::Aside;
        return World::Sight::None;
    });
    world_->setVehicles([this] { return car_ ? std::vector<Vec3>{car_->vehicle.position()} : std::vector<Vec3>(); });
    if (story ? !story->entered(*world_) : world_->spawnPlayer(assets_.playerStart) == kNoEntity && world_->spawnPlayer() == kNoEntity)
        return error = assets_.map + ": no place to start", false;
    if (!world_->stateProblem().empty()) log("the level starts anew: " + world_->stateProblem());
    {
        Entity& self = *world_->get(world_->player());
        placePlayer(self.origin, std::atan2(self.axis.x.y, self.axis.x.x));
        self.actor->maxHealth = float(body.number("health", 100));
        self.actor->health = story && health_ > 0 ? std::min(health_, self.actor->maxHealth) : self.actor->maxHealth;
    }
    for (const Entity& e : world_->entities())
        if (e.present() && joins(e)) {
            bandits_.push_back(std::make_unique<Bandit>(*this, e));
            banditOf_[e.id] = bandits_.back().get();
            // It came in the game that was loaded: made then, or shown.
            if (e.id > world_->player() || e.fields.boolean("flags.hide") || e.fields.boolean("hide")) bandits_.back()->wasSent();
            if (e.actor->dead) bandits_.back()->lie(*this), bandits_.back()->searched = searched_.count(e.name) != 0;
        }
    mix();
    addPassages();
    beginParts();
    digest();
    checkpoint();
    makeRoom();
    // Settle on the floor before anyone looks.
    for (int i = 0; i < 90 && !motion_.grounded; ++i) motion_.step(kStep, {}, 0, tuning_, LevelSolids::Query(*solids_, Mover::Player, world_->player()));
    before_ = motion_.feet;
    if (story) world_->setTransform(world_->player(), motion_.feet, playerAxis());
    checkpoint();
    arriveByCar();
    carFollows();
    if (car_) {
        if (!car_->driven) fetchCar();
        // Who comes out of a door finds it ready to leave; who loads a game finds it as it was, if it can get away.
        const Entity* spot = story && !car_->driven ? world_->find(options.story->spot()) : nullptr;
        readyCar(spot && std::hypot(spot->origin.x - motion_.feet.x, spot->origin.y - motion_.feet.y) < 60);
    }
    if (car_ && car_->driven) car_->driven = false, enterCar();
    ticks_ += uint64_t(options.clock) * kTicksPerSecond;
    openers_.know(*world_);  // takes too long for the first step
    return true;
}

bool Game::playerAlive() const {
    const Entity* e = world_ ? world_->get(world_->player()) : nullptr;
    return e && e->actor && !e->actor->dead;
}

Axis Game::playerAxis() const { return Axis::fromAngles(0, yaw_ * 180 / kPi, 0); }

void Game::placePlayer(Vec3 feet, float yaw) {
    motion_ = CharacterMotion();
    motion_.feet = before_ = feet;
    stoodKnown_ = false;
    yaw_ = yaw, pitch_ = 0, fallSpeed_ = thrownFor_ = 0;
    fall_.top = feet.z, fall_.asks = false;
    ride_.clear();
    climbing_ = false, stepOver_ = {};
    world_->setTransform(world_->player(), feet, playerAxis());
    if (options_.story) options_.story->movedAway();
}

// A barrier may come up just where the player stands, or a lift take him down along the wall that he leans over. Left in it, he would sooner or later be let out on either side,
// and beside a lift one of them is the shaft.
void Game::makeRoom() {
    Vec3 to;
    bool stuck = false;
    if (!solids_->freePlace(Mover::Player, tuning_.capsule, motion_.feet, world_->player(), to, &stuck)) {
        if (stuck) roomAgain_ = ticks_ + 15;  // it looks at some 200 places, too much for each step on the way
        return;
    }
    motion_.feet = before_ = to;
    world_->setTransform(world_->player(), to, playerAxis());
}

bool Game::belowTheLevel() const { return motion_.feet.z < assets_.solids.solid().bounds().min.z - 400; }

void Game::checkpoint() {
    safePlace_ = motion_.feet;
    const Entity* on = solids_ && !driving() ? world_->get(solids_->under(tuning_.capsule, motion_.feet)) : nullptr;
    safeOn_ = on ? on->id : kNoEntity;
    if (on) safeLocal_ = on->axis.toLocal(motion_.feet - on->origin);
    safeYaw_ = yaw_;
    calmFor_ = 0, shutBehind_ = false;
    lately_.clear();
    if (!earlier_.empty() && lengthSq(earlier_.back().at - safePlace_) < kEarlier * kEarlier) return;
    if (earlier_.size() >= 8) earlier_.erase(earlier_.begin());
    earlier_.push_back({safePlace_, safeLocal_, safeOn_, safeYaw_});
}

// Neither the ground nor anything on it leads out of here.
bool Game::caught() const {
    if (fall_.pit.state() != PitSearch::State::Pit || world_->get(solids_->under(tuning_.capsule, motion_.feet))) return false;  // a lift may go on
    return nothingHelps(fall_.pit.reached(), 90);
}

bool Game::nothingHelps(Aabb pit, float around) const {
    pit.min -= Vec3{around, around, 60}, pit.max += Vec3{around, around, 160};
    const auto in = [&](const Aabb& b) {
        return b.valid() && b.max.x > pit.min.x && b.min.x < pit.max.x && b.max.y > pit.min.y && b.min.y < pit.max.y && b.max.z > pit.min.z && b.min.z < pit.max.z;
    };
    if (!in({motion_.feet, motion_.feet})) return false;  // out since the search began
    for (const Ladder& l : solids_->ladders())
        if (in({l.foot, l.foot}) || in({l.landing, l.landing})) return false;
    for (const World::Passage& p : world_->passages())
        if (in({p.a, p.a}) || in({p.b, p.b})) return false;
    // Whatever can be used, opened, broken or moved there may be the way out. An enemy who came after him is not, nor is a lamp.
    for (const Entity& e : world_->entities())
        if (e.present() && e.id != world_->player() && !openers_.untouched(*world_, e) && ((!(e.actor && e.actor->kind == ActorKind::Ai) && in(solids_->boxOf(e.id))) || (in({e.origin, e.origin}) && (doorOf(world_->get(e.id)) || world_->promptOf(e))))) return false;
    return true;
}

// The floor under there that carries the player, which some lifts have only for him.
bool Game::treadAt(Vec3 at, float& height) const {
    TraceHit hit;
    if (!solids_->trace(at + Vec3{0, 0, 60}, at - Vec3{0, 0, 160}, kContentsSolid | kContentsPlayerClip, hit) || hit.normal.z < 0.5f) return false;
    height = hit.position.z;
    return true;
}

// Where the way that the arrow leads is out of there. The start of the level may be behind a gate that has shut for good.
// Where one stands on a lift, as near to him as possible. True if that is nearer than `least`.
bool Game::ontoIt(EntityId lift, float lowest, float highest, const PitSearch* notIn, Vec3& best, float& least) {
    constexpr int kAcross = 9, kDecks = 6;
    const Capsule c{tuning_.capsule.radius, kStandHeight};
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    const Aabb box = solids_->boxOf(lift);
    const Vec3 size = box.extent();
    const float before = least;
    for (int i = 0; i < kAcross * kAcross; ++i) {
        Vec3 from{box.min.x + size.x * (float(i % kAcross) + 0.5f) / kAcross, box.min.y + size.y * (float(i / kAcross) + 0.5f) / kAcross, box.max.z + 5};
        TraceHit hit;
        for (int k = 0; k < kDecks && solids_->trace(from, {from.x, from.y, std::max(box.min.z, lowest - 30) - 5}, kContentsSolid | kContentsPlayerClip, hit); ++k) {
            const Vec3 at = hit.position + Vec3{0, 0, 1};
            from.z = hit.position.z - 5;
            Contact in;
            const float far = length(at - motion_.feet);
            if (hit.normal.z < 0.7f || at.z < lowest || at.z > highest || far >= least || (notIn && notIn->has(at)) || solid.deepest(c, at, 1, in) || solids_->under(c, at) != lift) continue;
            best = at, least = far;
        }
    }
    return least < before;
}

void Game::putOnto(const Entity& lift, Vec3 at, const char* why) {
    safePlace_ = at, safeYaw_ = yaw_, safeOn_ = lift.id, safeLocal_ = lift.axis.toLocal(at - lift.origin);
    earlier_.clear(), lately_.clear(), staysShut_.forget();
    placePlayer(at, yaw_);
    fade_ = 1;
    log(why);
}

// He dropped into the hollow below a lift while that was up, and it came down again. Its lever may be up there, and nothing else leads out.
void Game::stepLid(float wish) {
    constexpr float kTries = 25, kTriesInAll = 75, kStill = 10, kGetsOn = 60, kHigh = 250;  // seconds; from his feet to where one stands on it. Guesses
    Lid& l = lid_;
    const Capsule c{tuning_.capsule.radius, kStandHeight};
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    Contact low;
    if (length(motion_.feet - l.at) > kPitWide) return void((l.at = l.lowAt = l.stood = motion_.feet, l.tried = l.all = l.still = 0, l.room.drop()));
    // Who crouches where he has to may be on the way out through a low gap. But he may also crawl into one niche after the other.
    if (crouching_ && solid.deepest(c, motion_.feet, 3, low)) {
        if (length(motion_.feet - l.lowAt) > kGetsOn) l.lowAt = motion_.feet, l.still = 0;
        l.tried = 0, l.still += kStep;
        if (l.still < kStill) l.room.drop();
    } else {
        l.still = kStill;
        if (motion_.grounded) l.stood = motion_.feet;
    }
    if (l.room.state() != PitSearch::State::Searching) {
        if (wish < 0.5f || !motion_.grounded) return;
        l.tried += kStep, l.all += kStep;
        if (l.tried < kTries && (l.all < kTriesInAll || l.still < kStill)) return;
        l.tried = l.all = 0, l.lifts.clear();
        if (foughtHere() || world_->get(solids_->under(tuning_.capsule, motion_.feet))) return;
        const auto called = [&](const Entity& e) {
            const auto& ways = world_->passages();
            const auto& all = world_->entities();
            return std::any_of(ways.begin(), ways.end(), [&](const World::Passage& p) { return p.floor == e.id; }) ||
                   std::any_of(all.begin(), all.end(), [&](const Entity& by) { return by.className == "idMover" && std::any_of(by.targets.begin(), by.targets.end(), [&](const std::string& t) { return sameName(t, e.name); }); });
        };
        for (const Entity& e : world_->entities()) {
            const Aabb box = e.className == "idMover" && e.present() ? solids_->boxOf(e.id) : Aabb();
            const Vec3 f = motion_.feet;
            if (box.valid() && f.x > box.min.x - kPitWide && f.x < box.max.x + kPitWide && f.y > box.min.y - kPitWide && f.y < box.max.y + kPitWide && box.max.z > f.z + 30 && box.min.z < f.z + kHigh && called(e)) l.lifts.emplace_back(e.id, e.origin);
        }
        if (l.lifts.empty()) return;
        l.room.begin(l.stood, true, false);
    }
    // As wide as he is, for a line gets out between the lift and the edge of its shaft, and only where he can stand: who would know that
    // he has to crawl. What does not fit is given as too high for him.
    const auto trace = [&](Vec3 a, Vec3 b, TraceHit& hit) {
        const Vec3 d = b - a, flat{d.x, d.y, 0};
        const float r = 0.7f * tuning_.capsule.radius;
        const bool upright = lengthSq(flat) < 1;
        const Vec3 side = upright ? Vec3{r, 0, 0} : normalize(Vec3{-d.y, d.x, 0}) * r;
        bool any = solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit);
        // Sideways also at his head: the search only looks at 30 and more above the floor, and that leads through where he has to crawl.
        const Vec3 head{0, 0, 40};
        for (const Vec3 by : {side, side * -1.0f, upright ? Vec3{0, r, 0} : side + head, upright ? Vec3{0, -r, 0} : head - side}) {
            TraceHit beside;
            if (!solids_->trace(a + by, b + by, kContentsSolid | kContentsPlayerClip, beside) || (any && beside.fraction >= hit.fraction)) continue;
            hit = beside, hit.position -= by, any = true;
        }
        Contact in;
        if (any && upright && b.z < a.z && solid.deepest(c, hit.position + Vec3{0, 0, 2}, 3, in)) hit.position.z = a.z + 1000;
        return any;
    };
    if (l.room.step(trace, tracesNow()) != PitSearch::State::Pit) return;
    const PitSearch room = std::exchange(l.room, {});
    if (!room.has(l.stood)) return;
    for (const Ladder& way : solids_->ladders())
        if (room.has(way.foot) || room.has(way.landing)) return;
    Vec3 best;
    float least = FLT_MAX;
    const Entity* on = nullptr;
    for (const auto& [id, from] : l.lifts) {
        const Entity* const lift = world_->get(id);
        if (!lift || !lift->present() || length(lift->origin - from) > 1) return;
        const Aabb box = solids_->boxOf(id);
        if (!room.below(box)) continue;
        if (ontoIt(id, motion_.feet.z + 30, motion_.feet.z + kHigh, &room, best, least)) on = lift;
    }
    if (on) putOnto(*on, best, "shut in under a lift that came down: put onto it");
}

// He waits at one end for a lift that only starts with somebody on it, and it is at the other.
void Game::stepLiftAway(float wish) {
    constexpr float kTries = 40, kBeside = 150, kLevel = 100, kAway = 200;  // seconds, the rest units. Guesses
    LiftAway& l = liftAway_;
    const Vec3 f = motion_.feet;
    const auto waits = [&](const World::Passage& p, const Entity& lift) {
        if (p.lever != kNoEntity || p.down) return false;
        const Aabb box = solids_->boxOf(p.floor);
        if (!box.valid() || lift.className != "idMover") return false;
        bool near = false;
        for (const bool low : {true, false}) {
            const Vec3 here = low ? p.a : p.b, there = low ? p.b : p.a, mid{box.center().x, box.center().y, box.max.z};
            const float aside = std::hypot(f.x - here.x, f.y - here.y);
            if (aside < p.radius + kBeside && std::fabs(f.z - here.z) < kLevel && length(mid - here) > kAway && length(mid - there) < length(mid - here)) near = true;
        }
        // Unless a lever calls it.
        const auto& all = world_->entities();
        return near && std::none_of(all.begin(), all.end(), [&](const Entity& by) { return by.className == "idMover" && std::any_of(by.targets.begin(), by.targets.end(), [&](const std::string& t) { return sameName(t, lift.name); }); });
    };
    const World::Passage* at = nullptr;
    if (motion_.grounded)
        for (const World::Passage& p : world_->passages())
            if (const Entity* const e = p.floor != kNoEntity ? world_->get(p.floor) : nullptr; e && e->present() && waits(p, *e)) at = &p;
    const Entity* const lift = at ? world_->get(at->floor) : nullptr;
    if (!motion_.grounded && l.lift != kNoEntity) return;
    if (!lift || l.lift != lift->id || length(lift->origin - l.from) > 1 || foughtHere()) return void((l.lift = lift ? lift->id : kNoEntity, l.from = lift ? lift->origin : Vec3{}, l.tried = 0));
    if (wish < 0.5f || (l.tried += kStep) < kTries) return;
    l.tried = 0;
    Vec3 best;
    float least = FLT_MAX;
    const Aabb box = solids_->boxOf(lift->id);
    if (ontoIt(lift->id, box.min.z, box.max.z + 5, nullptr, best, least)) putOnto(*lift, best, "the lift is at the other end, and nobody there: put onto it");
}

bool Game::onwards(Aabb pit) {
    pit.min -= Vec3{40, 40, 200}, pit.max += Vec3{40, 40, 60};
    const std::vector<Vec3>& way = guide_.line();
    float gone = 0;
    for (size_t i = 0; i + 1 < way.size() && gone < kOnwards; ++i) {
        const Vec3 d = way[i + 1] - way[i];
        const int n = std::max(1, int(length(d) / 30));
        for (int k = 1; k <= n; ++k) {
            const Vec3 p = way[i] + d * (float(k) / float(n));
            float z = p.z;
            if ((p.x > pit.min.x && p.x < pit.max.x && p.y > pit.min.y && p.y < pit.max.y && p.z > pit.min.z && p.z < pit.max.z) || !treadAt(p, z)) continue;
            Vec3 at{p.x, p.y, z}, free;
            if (world_->get(solids_->under(tuning_.capsule, at))) continue;  // not onto what moves
            if (solids_->freePlace(Mover::Player, tuning_.capsule, at, world_->player(), free)) at = free;
            safePlace_ = at, safeYaw_ = std::atan2(d.y, d.x), safeOn_ = kNoEntity;
            return true;
        }
        gone += length(d);
    }
    return false;
}

void Game::stepFall(float wish) {
    // A game may have been saved down there.
    if (std::exchange(begins_, false)) hall_ = {}, hall_.at = motion_.feet, hall_.asks = true, fall_ = {}, fall_.at = motion_.feet, fall_.top = motion_.feet.z, fall_.asks = true;
    // Nor is every way down a fall: he may slide.
    if (!fall_.asks) {
        if (length(motion_.feet - fall_.at) > kPitWide) return void((fall_.at = motion_.feet, fall_.stays = 0));
        if (wish < 0.5f || !motion_.grounded || (fall_.stays += kStep) < kStaysLong) return;
        fall_ = {}, fall_.at = motion_.feet, fall_.top = motion_.feet.z, fall_.tried = kTriesAtAll, fall_.asks = true;
    }
    if (length(motion_.feet - fall_.at) > kPitWide) return void(fall_.asks = false);
    if (fall_.pit.state() != PitSearch::State::Searching) {
        if (wish < 0.5f || !motion_.grounded || (fall_.tried += kStep) < (fall_.known ? kTriesAfterFall : kTriesAtAll)) return;
        if (world_->get(solids_->under(tuning_.capsule, motion_.feet))) return void(fall_.asks = false);
        fall_.pit.begin(motion_.feet);
    }
    if (fall_.pit.step([&](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, tracesNow()) == PitSearch::State::Searching) return;
    fall_.asks = false;
    if (!caught()) {
        // What seemed to be of help may be gone, or be of none: he asks again if he is still there.
        if (fall_.pit.state() == PitSearch::State::Pit) fall_.asks = true, fall_.tried = kTriesAfterFall - kTriesAtAll;
        return;
    }
    const Vec3 here = motion_.feet;
    const auto inside = [&](Vec3 p) { return length(p - here) < kPitWide && std::fabs(p.z - here.z) < 100; };
    earlier_.erase(std::remove_if(earlier_.begin(), earlier_.end(), [&](const SafePlace& p) { return inside(p.at); }), earlier_.end());
    if (fall_.known && !inside(fall_.from.at)) safePlace_ = fall_.from.at, safeYaw_ = fall_.from.yaw, safeOn_ = fall_.from.on, safeLocal_ = fall_.from.local;
    else if (!onwards(fall_.pit.reached())) safePlace_ = here, leaveDeadlyPlace();
    if (const Entity* on = world_->get(safeOn_); on && on->present()) safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
    lately_.clear(), staysShut_.forget();
    placePlayer(safePlace_, safeYaw_);
    fade_ = 1;
    log("nothing leads out of there: back up");
}

void Game::stepHall(float wish) {
    Hall& h = hall_;
    if (!h.asks) return;
    if (!assets_.roads.empty() || motion_.feet.z > h.at.z + kDeepFall) return void(h.asks = false);
    if (length(motion_.feet - h.at) > kHallWide) {
        if (!underTheLevel()) return void(h.asks = false);
        h.at = motion_.feet, h.pit.drop(), h.again = false;
    }
    if (h.pit.state() != PitSearch::State::Searching) {
        if (wish < 0.5f || !motion_.grounded || (h.tried += kStep) < (h.known ? kTriesInHall : kTriesInHallAtAll)) return;
        if (world_->get(solids_->under(tuning_.capsule, motion_.feet))) return void(h.asks = false);
        if (underTheLevel()) return h.asks = false, outOfHall({{-1e6f, -1e6f, -1e6f}, {1e6f, 1e6f, 1e6f}}, "below everything there is: back up");
        // Where the level knows a way on, there is one.
        NavScratch scratch;
        NavPath path;
        if (guide_.known() && !assets_.nav.empty() && assets_.nav.findPath(motion_.feet, wayForPlace_, NavOptions(), scratch, path) && path.complete) return void(h.asks = false);
        h.pit.begin(motion_.feet, true);
    }
    if (h.pit.step([&](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, tracesNow()) == PitSearch::State::Searching) return;
    const bool caught = h.pit.state() == PitSearch::State::Pit && nothingHelps(h.pit.reached(), 90);
    // The search leaps somewhat higher than he does, and so onto roofs that he never gets to. Where nobody is meant to walk
    // it is made once more with leaps like his.
    if (!caught && !h.again && !assets_.nav.empty() && !assets_.nav.nearest(motion_.feet, kFarFromFloor)) return h.again = true, h.pit.begin(motion_.feet, true, false, 3000);
    h.asks = false;
    if (!caught) return;
    outOfHall(h.pit.reached(), "nothing leads out of that hall: back up");
}

void Game::outOfHall(const Aabb& all, const char* what) {
    constexpr float kBesideIt = 60;  // about a square of the search
    Hall& h = hall_;
    const Vec3 here = motion_.feet;
    // Where he does not get to from here he was before he fell, even if it lies hardly any higher.
    const auto below = [&](Vec3 p) {
        return p.z < h.at.z + kDeepFall && p.x > all.min.x - kBesideIt && p.x < all.max.x + kBesideIt && p.y > all.min.y - kBesideIt && p.y < all.max.y + kBesideIt && p.z < all.max.z + kBesideIt;
    };
    earlier_.erase(std::remove_if(earlier_.begin(), earlier_.end(), [&](const SafePlace& p) { return below(p.at); }), earlier_.end());
    if (h.known && !below(h.from.at)) safePlace_ = h.from.at, safeYaw_ = h.from.yaw, safeOn_ = h.from.on, safeLocal_ = h.from.local;
    else safePlace_ = here, leaveDeadlyPlace(true);
    if (const Entity* on = world_->get(safeOn_); on && on->present()) safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
    lately_.clear(), staysShut_.forget();
    placePlayer(safePlace_, safeYaw_);
    fade_ = 1;
    log(what);
}

// Some levels stand on a floor that nobody is meant to see, wider than any hall. All that the characters walk on far and wide
// lies above it. That holds for no place at which a player stood in twelve whole games.
bool Game::underTheLevel() const {
    constexpr float kFarAndWide = 3000, kAbove = 250;
    const NavMesh& nav = assets_.nav;
    bool near = false, any = false, lower = false;  // if he has run on till nothing is near, all of it counts
    for (uint32_t a = 1; a < nav.areaCount(); ++a) {
        if (!nav.cornerCount(a)) continue;
        const Vec3 p = nav.corner(a, 0);
        const bool low = p.z < motion_.feet.z + kAbove, here = std::hypot(p.x - motion_.feet.x, p.y - motion_.feet.y) < kFarAndWide;
        if (low && here) return false;
        any = true, near |= here, lower |= low;
    }
    return near || (any && !lower);
}

// Whoever has crawled in below something cannot stand. Taken to stand there he would be in it, and be pushed out through it.
bool Game::standsAt(const SolidQuery& solid, Vec3 at) const {
    Contact c;
    return !solid.deepest({tuning_.capsule.radius, kStandHeight}, at, 3, c);
}

void Game::stepWedged(float wish) {
    Wedged& w = wedged_;
    if (length(motion_.feet - w.at) > kWedgeWide) return void((w.at = motion_.feet, w.tried = 0, w.search.drop()));
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player(), !insideClip_, false);
    if (w.search.state() != WedgeSearch::State::Searching) {
        if (wish < 0.5f || !motion_.canJump() || (w.tried += kStep) < kTriesInGap) return;
        w.tried = -kTriesInGap;  // before it is looked at again
        if (world_->get(solids_->under(tuning_.capsule, motion_.feet))) return;
        w.low = crouching_ && !standsAt(solid, motion_.feet);
        MotionTuning t = tuning_;
        t.capsule.height = w.low ? kCrouchHeight : kStandHeight;
        w.search.begin(motion_, {t, w.low ? kCrouchSpeed : kSprintSpeed, kCrouchSpeed, w.low ? 0 : std::sqrt(2 * kGravity * kJumpHeight), kCrouchHeight});
    }
    if (w.search.step(solid) != WedgeSearch::State::Pit) return;
    w.search.drop();
    // Where he can get up in there he may jump out as well.
    for (int i = 0; w.low && i < 25; ++i) {
        const Aabb& b = w.search.reached();
        if (standsAt(solid, {b.min.x + (b.max.x - b.min.x) * float(i % 5) / 4, b.min.y + (b.max.y - b.min.y) * float(i / 5) / 4, b.min.z + 2})) return;
    }
    if (!nothingHelps(w.search.reached(), 20)) return;
    // The nearest floor that one sees from over there, and that he has room on.
    const Vec3 here = motion_.feet;
    const Aabb gap = w.search.reached();
    Vec3 best;
    float least = FLT_MAX;
    NavScratch search;
    // First what no invisible wall is before; he may have got in there past the end of one. Then only where the way goes on.
    for (int i = 0; i < 48 && (i != 24 || (least == FLT_MAX && guide_.known())); ++i) {
        const bool past = i >= 24;
        const float a = float(i % 8) * kPi / 4;
        const NavHit floor = assets_.nav.nearest(here + Vec3{std::cos(a), std::sin(a), 0} * float(60 + 60 * (i % 24 / 8)), 120);
        if (!floor) continue;
        const Vec3 to = floor.position + Vec3{0, 0, 2};
        const float far = length(to - here);
        const bool same = to.x > gap.min.x - 12 && to.x < gap.max.x + 12 && to.y > gap.min.y - 12 && to.y < gap.max.y + 12 && to.z < gap.max.z;
        Contact c;
        TraceHit hit;
        if (same || far >= least || std::fabs(to.z - here.z) > 130 || solid.deepest(tuning_.capsule, to, 1, c)) continue;
        const Vec3 over{here.x, here.y, std::max(here.z, to.z) + 60};
        if (solids_->trace(here + Vec3{0, 0, 40}, over, kContentsSolid, hit) || solids_->trace(over, {to.x, to.y, over.z}, past ? kContentsSolid : kContentsSolid | kContentsPlayerClip, hit)) continue;
        NavPath path;
        if (past && (!assets_.nav.findPath(to, wayForPlace_, NavOptions(), search, path) || !path.complete)) continue;
        best = to, least = far;
    }
    if (least == FLT_MAX) {
        safePlace_ = here, leaveDeadlyPlace();
        if (const Entity* on = world_->get(safeOn_); on && on->present()) safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
        best = safePlace_;
    }
    placePlayer(best, yaw_);
    fade_ = 1;
    log("wedged in there: put beside it");
}

// Between things that he sees through or over, but does not get past: he can take some steps, and that is all. There he has
// to have tried for longer, as something may be about to open.
void Game::stepNiche(float wish) {
    Wedged& w = niche_;
    if (length(motion_.feet - w.at) > kNiche) return void((w.at = motion_.feet, w.tried = 0, w.search.drop()));
    if (w.search.state() != WedgeSearch::State::Searching) {
        if (wish < 0.5f || !motion_.canJump() || foughtHere() || (w.tried += kStep) < kTriesInNiche) return;
        w.tried = 0;
        if (world_->get(solids_->under(tuning_.capsule, motion_.feet))) return;
        MotionTuning t = tuning_;
        t.capsule.height = kStandHeight;
        w.search.begin(motion_, {t, kSprintSpeed, kCrouchSpeed, std::sqrt(2 * kGravity * kJumpHeight), kCrouchHeight}, kNiche);
    }
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player(), !insideClip_, false);
    w.search.step(solid, 40);
    bool worse = false;
    if (w.search.state() == WedgeSearch::State::Free && w.search.crouched() && !crouching_) {
        // He could have crawled there himself, had he known.
        const Vec3 out = w.search.out();
        Contact c;
        w.search.drop();
        if (worse = !leadsOnFrom(out); !worse) {
            if (solid.deepest({tuning_.capsule.radius, kStandHeight}, out, 1, c)) return;
            placePlayer(out, yaw_);
            fade_ = 1;
            message({}, "Crouch to get out of there", 4);
            return log("only crouching leads out of that niche: put outside");
        }
    }
    if (!worse && w.search.state() != WedgeSearch::State::Pit) return;
    w.search.drop();
    const Aabb niche = w.search.reached();
    if (!worse && !nothingHelps(niche, 20)) return;
    // The arrow may lead through bars there. Where he was before he got in he got to by himself.
    if (worse || !onwards(niche)) {
        earlier_.erase(std::remove_if(earlier_.begin(), earlier_.end(), [&](const SafePlace& p) { return niche.overlaps({p.at - Vec3{10, 10, 10}, p.at + Vec3{10, 10, 10}}); }), earlier_.end());
        const Vec3 was = safePlace_, here = motion_.feet;
        safePlace_ = here, leaveDeadlyPlace(!worse);
        // He can still crawl out by himself. Right after loading there may only be a start left that nothing leads here from.
        if (worse && lengthSq(safePlace_ - here) < 1) return safePlace_ = was, message({}, "Crouch to get out of there", 4), log("only crouching leads out of that niche: told so");
    }
    if (const Entity* on = world_->get(safeOn_); on && on->present()) safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
    lately_.clear(), staysShut_.forget();
    placePlayer(safePlace_, safeYaw_);
    fade_ = 1;
    log(worse ? "crouching leads out of that niche to where nothing leads on: put back" : "nothing leads out of that niche: put where the way goes on");
}

// Whether that is a place to stand from which the level's paths lead on to where he wants to go, and nothing is in their way.
bool Game::leadsOnFrom(Vec3 at) {
    float z = at.z;
    if (!treadAt(at, z) || std::fabs(z - at.z) > 40) return false;
    if (!guide_.known() || assets_.nav.empty()) return true;
    NavScratch scratch;
    NavPath path;
    if (!assets_.nav.findPath({at.x, at.y, z}, wayForPlace_, NavOptions(), scratch, path) || !path.complete) return false;
    std::vector<Vec3> line;
    for (const NavPoint& p : path.points) line.push_back(p.position);
    return !throughWall(line) && blockedBy(line) == kNoEntity;
}

// A lift may have come down on him and stand still now. Crouching he might crawl out below it, but who would know.
void Game::stepFilled(float wish) {
    constexpr float kTries = 6, kNear = 200, kAlong = 1500;
    if (length(motion_.feet - filledAt_) > kNear) return void((filledAt_ = motion_.feet, filledFor_ = 0));
    if (wish < 0.5f || (filledFor_ += kStep) < kTries) return;
    filledFor_ = 0;
    const Capsule c{tuning_.capsule.radius, kStandHeight};
    if (solids_->filledBy(Mover::Player, c, motion_.feet) == kNoEntity) return;
    // On the side where the way goes on, and so not behind anything that is shut.
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    const std::vector<Vec3>& way = guide_.line();
    float gone = 0;
    for (size_t i = 0; i + 1 < way.size() && gone < kAlong; ++i) {
        const Vec3 d = way[i + 1] - way[i];
        const int n = std::max(1, int(length(d) / 20));
        for (int k = 1; k <= n; ++k) {
            Vec3 p = way[i] + d * (float(k) / float(n));
            float z = p.z;
            Contact in;
            if (!treadAt(p, z) || std::fabs(z - p.z) > 100) continue;
            p.z = z + 1;
            if (solid.deepest(c, p, 3, in)) continue;
            placePlayer(p, std::atan2(d.y, d.x));
            fade_ = 1;
            return log("something came to rest on him: put beside it");
        }
        gone += length(d);
    }
    safePlace_ = motion_.feet, leaveDeadlyPlace();
    if (const Entity* on = world_->get(safeOn_); on && on->present()) safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
    if (solids_->filledBy(Mover::Player, c, safePlace_) != kNoEntity) return;
    placePlayer(safePlace_, safeYaw_);
    fade_ = 1;
    log("something came to rest on him: back to where he was before");
}

// Whether it was shut by a trigger behind it that only the player sets off: so he has been over there.
bool Game::shutFromBeyond(EntityId bar, Vec3 at, Vec3 onward) const {
    constexpr float kBehind = 600;
    std::vector<const Entity*> from;
    if (const Entity* const e = world_->get(bar)) from.push_back(e);
    // What stands in the same place has shut with it.
    const Aabb box = solids_->boxOf(bar);
    for (const Entity& e : world_->entities())
        if (e.present() && e.id != bar && e.className == "idMover" && box.valid() && solids_->boxOf(e.id).overlaps(box)) from.push_back(&e);
    for (size_t i = 0; i < from.size(); ++i)
        for (const Entity& e : world_->entities()) {
            if (std::none_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return lowerName(t) == lowerName(from[i]->name); })) continue;
            if (const auto* const t = dynamic_cast<const TriggerLogic*>(e.logic.get())) {
                const Vec3 d = e.origin - at;
                if (t->passed() && length(d) < kBehind && dot(d, onward) > 0) return true;
            } else if (std::find(from.begin(), from.end(), &e) == from.end()) {
                from.push_back(&e);
            }
        }
    return false;
}

// The same if the trigger calls a function of the script that shows it.
bool Game::shownBeyond(EntityId bar, Vec3 at, Vec3 onward) const {
    constexpr float kBehind = 600;
    const Entity* const e = world_->get(bar);
    if (!e) return false;
    const std::vector<EntityId> by = openers_.showers(*world_, *e);
    return std::any_of(by.begin(), by.end(), [&](EntityId id) {
        const Entity* const from = world_->get(id);
        const auto* const t = from ? dynamic_cast<const TriggerLogic*>(from->logic.get()) : nullptr;
        if (!t || !t->passed()) return false;
        const Vec3 d = from->origin - at;
        return length(d) < kBehind && dot(d, onward) > 0;
    });
}

// Doors are often shut by a script, and nothing tells by what. But if it opens for nobody now, and close behind it is a
// trigger that he has set off, he has been over there, too.
bool Game::shutsAfterHim(EntityId bar, Vec3 at, Vec3 onward) {
    constexpr float kBehind = 600;
    for (int n = 0; n < 8 && !doorOf(world_->get(bar)); ++n) {
        const Entity* const e = world_->get(bar);
        if (!e) return false;
        bar = e->bindParent;
    }
    const Locks locks = locksOnTheWay();
    if (std::find(locks.doors.begin(), locks.doors.end(), bar) == locks.doors.end()) return false;
    return std::any_of(world_->entities().begin(), world_->entities().end(), [&](const Entity& e) {
        const auto* const t = dynamic_cast<const TriggerLogic*>(e.logic.get());
        if (!t || !t->passed()) return false;
        const Vec3 d = (e.clipBounds.valid() ? (e.clipBounds.min + e.clipBounds.max) * 0.5f : e.origin) - at;
        return length(d) < kBehind && dot(d, onward) > 0;
    });
}

// A gate may shut behind whoever went through, and an earlier rescue, or a game saved then, have him before it again.
void Game::stepLedge(float wish) {
    constexpr float kTries = 30, kNear = 800, kRoad = 3000, kApart = 150, kAgain = 60, kLevel = 60;
    constexpr int kTraces = kTracesPerStep / 2;  // nobody waits for it
    Ledge& l = ledge_;
    using State = WayOutSearch::State;
    if (assets_.roads.empty() || length(motion_.feet - l.at) > kNear) return void((l.at = motion_.feet, l.tried = 0, l.search.drop()));
    if (l.search.state() == State::Idle) {
        if (wish < 0.5f || (l.tried += kStep) < kTries || !motion_.grounded) return;  // on a slope he slides back again and again
        l.tried = kTries - kAgain;  // before it is looked at again
        if (world_->get(solids_->under(tuning_.capsule, motion_.feet)) || !wayKnown_ || foughtHere()) return;
        const auto leads = [this, to = wayForPlace_](Vec3 p) {
            const std::vector<RoadPoint> way = assets_.roads.route(p, to, RoadNetwork::Use::Walk);
            return !way.empty() && length(way.front().position - p) < kApart;
        };
        return l.search.onto(motion_.feet, roadNear(motion_.feet, kRoad, kApart), leads, wayFits(), true);
    }
    if (l.search.step(assets_.solids.model(), assets_.nav, kTraces) == State::Searching) return;
    const bool shut = l.search.shutIn();
    const Aabb in = l.search.reached();
    l.search.drop();
    if (!shut) return;
    const auto there = [&](Vec3 p) { return p.x > in.min.x - 90 && p.x < in.max.x + 90 && p.y > in.min.y - 90 && p.y < in.max.y + 90 && p.z > in.min.z - 60 && p.z < in.max.z + 160; };
    if (!there(motion_.feet) || (car_ && there(car_->vehicle.position()))) return;
    for (const Ladder& r : solids_->ladders())
        if (there(r.foot) || there(r.landing)) return;
    for (const World::Passage& p : world_->passages())
        if (there(p.a) || there(p.b)) return;
    for (const Entity& e : world_->entities())
        if (e.present() && there(e.origin) && doorOf(world_->get(e.id))) return;
    const Fits fits = wayFits();
    for (const Vec3& p : roadNear(motion_.feet, kRoad, kApart)) {
        Vec3 at = p;
        if (there(p) || !treadAt(p, at.z) || std::fabs(at.z - p.z) > kLevel || !fits(at)) continue;
        if (const std::vector<RoadPoint> way = assets_.roads.route(p, wayForPlace_, RoadNetwork::Use::Walk); way.empty() || length(way.front().position - p) > kApart) continue;
        safePlace_ = at, safeYaw_ = yaw_, safeOn_ = kNoEntity;
        earlier_.clear(), lately_.clear(), staysShut_.forget();
        placePlayer(safePlace_, safeYaw_);
        fade_ = 1;
        return log("nothing leads up from there: back to the road");
    }
}

std::vector<Vec3> Game::roadNear(Vec3 feet, float far, float apart) const {
    std::vector<Vec3> places;
    for (const RoadNetwork::Road& r : assets_.roads.roads())
        for (size_t i = 0; i + 1 < r.points.size(); ++i) {
            const Vec3 a = r.points[i].position, d = r.points[i + 1].position - a;
            const int n = std::max(1, int(length(d) / apart));
            for (int k = 0; k <= n; ++k)
                if (const Vec3 p = a + d * (float(k) / float(n)); lengthSq(p - feet) < far * far) places.push_back(p);
        }
    std::sort(places.begin(), places.end(), [&](Vec3 a, Vec3 b) { return lengthSq(a - feet) < lengthSq(b - feet); });
    return places;
}

// What has shut may be the only way for the paths, too, and then the arrow ends before it.
bool Game::backBehindShut() {
    constexpr float kNear = 200, kEnds = 300, kThin = 60, kLow = 60;
    const std::vector<Vec3>& way = guide_.line();
    if (!wayAsked_ || (way.size() > 1 && length(way.back() - wayTo_) < kEnds)) return false;
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    const Vec3 feet = motion_.feet;
    for (const Entity& e : world_->entities()) {
        const Aabb box = e.present() && (e.className == "idMover" || e.className == "idDynamicEntity" || doorOf(world_->get(e.id))) ? solids_->boxOf(e.id) : Aabb();
        const Vec3 size = box.extent(), mid = box.center();
        if (!box.valid() || std::min(size.x, size.y) > kThin || size.z < kLow || box.min.z > feet.z + kLow || box.max.z < feet.z + kLow) continue;
        const bool alongX = size.x < size.y;  // the way through it
        const float to = alongX ? mid.x - feet.x : mid.y - feet.y, aside = alongX ? feet.y : feet.x;
        if (std::fabs(to) > kNear || aside < (alongX ? box.min.y : box.min.x) - kNear || aside > (alongX ? box.max.y : box.max.x) + kNear) continue;
        const Vec3 on = alongX ? Vec3{to > 0 ? 1.0f : -1.0f, 0, 0} : Vec3{0, to > 0 ? 1.0f : -1.0f, 0};
        if (!shutFromBeyond(e.id, mid, on) && !shownBeyond(e.id, mid, on) && !shutsAfterHim(e.id, mid, on)) continue;
        for (const float far : {60.0f, 90.0f, 120.0f, 160.0f}) {
            Vec3 p = Vec3{mid.x, mid.y, std::max(box.min.z, feet.z)} + on * far;
            const float was = p.z;
            Contact in;
            if (!treadAt(p, p.z) || std::fabs(p.z - was) > 100) continue;
            p.z += 1;
            if (inFire(p) || solid.deepest({tuning_.capsule.radius, kStandHeight}, p, 3, in)) continue;
            safePlace_ = p, safeYaw_ = std::atan2(on.y, on.x), safeOn_ = kNoEntity;
            earlier_.clear(), lately_.clear(), staysShut_.forget();
            placePlayer(safePlace_, safeYaw_);
            fade_ = 1;
            log("shut out of where he has been: put behind it");
            return true;
        }
    }
    return false;
}

void Game::stepShutOut(float wish) {
    constexpr float kTries = 60, kNear = 300, kAhead = 600, kThrough = 300;
    if (length(motion_.feet - shutAt_) > kNear) return void((shutAt_ = motion_.feet, shutFor_ = 0));
    if (wish < 0.5f || (shutFor_ += kStep) < kTries) return;
    shutFor_ = 0;
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    const std::vector<Vec3>& way = guide_.line();
    float gone = 0, since = -1;
    for (size_t i = 0; i + 1 < way.size() && gone < kAhead; ++i) {
        const Vec3 d = way[i + 1] - way[i];
        const int n = std::max(1, int(length(d) / 20));
        for (int k = 1; k <= n; ++k) {
            Vec3 p = way[i] + d * (float(k) / float(n));
            if (since < 0) {
                TraceHit hit;
                EntityId bar = kNoEntity;
                const Vec3 a = way[i] + d * (float(k - 1) / float(n)) + Vec3{0, 0, 50};
                if (!solids_->trace(a, p + Vec3{0, 0, 50}, kContentsSolid | kContentsPlayerClip, hit, &bar)) continue;
                if (!world_->get(bar) || !(shutFromBeyond(bar, hit.position, d) || shownBeyond(bar, hit.position, d) || shutsAfterHim(bar, hit.position, d))) return;
                since = 0;
                continue;
            }
            if ((since += length(d) / float(n)) > kThrough) return;
            float z = p.z;
            Contact in;
            if (!treadAt(p, z) || std::fabs(z - p.z) > 100) continue;
            p.z = z + 1;
            if (solid.deepest({tuning_.capsule.radius, kStandHeight}, p, 3, in)) continue;
            safePlace_ = p, safeYaw_ = std::atan2(d.y, d.x), safeOn_ = kNoEntity;
            earlier_.clear(), lately_.clear(), staysShut_.forget();
            placePlayer(safePlace_, safeYaw_);
            fade_ = 1;
            return log("shut out of where he has been: put behind it");
        }
        gone += length(d);
    }
    if (since < 0) backBehindShut();
}

Game::Locks Game::locksAndArk() {
    Locks out = locksOnTheWay();
    if (openingUnderWay(world_->jobs(), world_->map())) return out;
    std::vector<Aabb> pieces;
    for (const Entity& e : world_->entities()) {
        const AnimatedDoorLogic* const d = e.present() ? animatedDoorOf(world_->get(e.id)) : nullptr;
        if (!d || d->opened() || !d->locked()) continue;
        pieces.clear(), solids_->boxesOf(e.id, pieces);
        for (const Aabb& box : pieces) out.shut.push_back({box, true}), out.doors.push_back(e.id);
    }
    return out;
}

// He stands in a room all of whose doors are locked, and nothing that he has or finds there opens one. An older save may
// have him there, from when one still walked through them. He is let out by the door that the arrow leads through.
void Game::stepShutIn(float wish) {
    constexpr float kTries = 20, kTriesMore = 60, kTriesLong = 180, kNearDoor = 70, kWidest = 1200, kAhead = 800;
    ShutIn& s = shutIn_;
    using State = PitSearch::State;
    if (length(motion_.feet - s.at) > kPitWide) return void((s.at = motion_.feet, s.tried = s.all = 0, s.room.drop()));
    const std::vector<Vec3>& way = guide_.line();
    const auto leads = [&](const Aabb& box) {
        float gone = 0;
        for (size_t i = 1; i < way.size() && gone < kAhead; gone += length(way[i] - way[i - 1]), ++i)
            if (FloorWay::crosses(way[i - 1], way[i], box)) return true;
        return false;
    };
    const auto isDoor = [&](EntityId id) { return doorOf(world_->get(id)) || animatedDoorOf(world_->get(id)); };
    const auto passed = [&](EntityId door) { return std::count_if(s.through.begin(), s.through.end(), [&](const auto& t) { return t.first == door; }); };
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
    // On the side of the door that `beyond` says.
    const auto passes = [&](EntityId door, const Aabb& box, const std::function<bool(Vec3)>& beyond) {
        const Vec3 wide = box.extent(), across = wide.x < wide.y ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        for (const float far : {50.0f, 70.0f, 90.0f, 120.0f})
            for (const float side : {1.0f, -1.0f}) {
                if (std::find(s.through.begin(), s.through.end(), std::pair(door, side > 0)) != s.through.end()) continue;
                Vec3 p = Vec3{box.center().x, box.center().y, box.min.z} + across * (side * far);
                Contact in;
                if (!beyond(p) || !treadAt(p, p.z) || std::fabs(p.z - box.min.z) > 60) continue;
                p.z += 1;
                if (solid.deepest({tuning_.capsule.radius, kStandHeight}, p, 3, in)) continue;
                s.through.push_back({door, side > 0});
                safePlace_ = p, safeYaw_ = std::atan2(across.y * side, across.x * side), safeOn_ = kNoEntity;
                earlier_.clear(), lately_.clear(), staysShut_.forget();
                placePlayer(safePlace_, safeYaw_);
                fade_ = 1;
                return true;
            }
        return false;
    };
    if (s.room.state() != State::Searching) {
        if (wish < 0.5f || !motion_.grounded || (s.tried += kStep) < kTries) return;
        s.all += std::exchange(s.tried, 0.f);
        const Entity* const on = world_->get(solids_->under(tuning_.capsule, motion_.feet));
        if (foughtHere() || (on && on->className == "idMover")) return;  // a lift may go on
        // As the game was saved one could still walk through locked doors, and what is behind this one may be as large as it likes.
        if (olderDoors_) {
            const Locks locks = locksAndArk();
            for (size_t i = 0; i < locks.doors.size(); ++i) {
                const Aabb box = locks.shut[i].box;
                const Vec3 mid = box.center(), here = motion_.feet - mid;
                // Something may still open it; but that may have been passed by back then, or been lost.
                if (!locks.shut[i].forGood && s.all < kTriesLong) continue;
                if (!isDoor(locks.doors[i]) || passed(locks.doors[i]) || !leads(box)) continue;
                if (passes(locks.doors[i], box, [&](Vec3 p) { return (p.x - mid.x) * here.x + (p.y - mid.y) * here.y < 0; })) return log("behind a door that he once walked through: put before it");
            }
        }
        s.shut.clear();
        for (const Entity& e : world_->entities())
            if (const DoorLogic* const d = e.present() ? doorOf(world_->get(e.id)) : nullptr; d && d->state() == DoorLogic::State::Closed) solids_->boxesOf(e.id, s.shut);
            else if (const AnimatedDoorLogic* const old = e.present() ? animatedDoorOf(world_->get(e.id)) : nullptr; old && !old->opened()) solids_->boxesOf(e.id, s.shut);
        s.room.begin(motion_.feet, true, false);
    }
    // A line gets through bars where he does not.
    const auto through = [](Vec3 a, Vec3 b, const Aabb& box) {
        float in = 0, out = 1;
        for (int k = 0; k < 3; ++k) {
            const float from = (&a.x)[k], way = (&b.x)[k] - from, low = (&box.min.x)[k], high = (&box.max.x)[k];
            if (std::fabs(way) < 0.01f) {
                if (from < low || from > high) return false;
                continue;
            }
            in = std::max(in, std::min((low - from) / way, (high - from) / way)), out = std::min(out, std::max((low - from) / way, (high - from) / way));
        }
        return in <= out;
    };
    const auto trace = [&](Vec3 a, Vec3 b, TraceHit& hit) {
        return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit) || std::any_of(s.shut.begin(), s.shut.end(), [&](const Aabb& box) { return through(a, b, box); });
    };
    const State found = s.room.step(trace, tracesNow());
    if (found == State::Searching) return;
    const PitSearch room = std::exchange(s.room, {});
    if (found != State::Pit) return;
    // In what is larger than a room the arrow may well not know the way.
    const Vec3 size = room.reached().max - room.reached().min;
    if (!room.has(motion_.feet) || std::max(size.x, size.y) > kWidest) return;
    for (const Ladder& l : solids_->ladders())
        if (room.has(l.foot) || room.has(l.landing)) return;
    for (const World::Passage& p : world_->passages())
        if (room.has(p.a) || room.has(p.b)) return;
    const Locks locks = locksAndArk();
    const auto beside = [&](const Aabb& b) {
        const Aabb wide{b.min - Vec3{kNearDoor, kNearDoor, 60}, b.max + Vec3{kNearDoor, kNearDoor, 0}};
        return b.valid() && wide.overlaps(room.reached());
    };
    std::vector<std::pair<EntityId, Aabb>> shut;
    std::vector<Aabb> pieces;
    for (const Entity& e : world_->entities()) {
        if (!e.present() || !isDoor(e.id)) continue;
        // Of several, the first may be the one over his head.
        pieces.clear(), solids_->boxesOf(e.id, pieces);
        Aabb box;
        for (const Aabb& piece : pieces) box.add(piece);
        if (!beside(box)) continue;
        const auto it = std::find(locks.doors.begin(), locks.doors.end(), e.id);
        if (it != locks.doors.end()) {
            if (!locks.shut[size_t(it - locks.doors.begin())].forGood) {
                // By something in there, or by a script that takes its time.
                const Entity* const by = world_->get(openerOf(e));
                if ((by && room.has(by->origin)) || s.all < kTriesMore) return;
            }
        } else {
            const auto k = std::find_if(locks.keys.begin(), locks.keys.end(), [&](const auto& l) { return l.first.overlaps(box); });
            const Entity* const key = k == locks.keys.end() ? nullptr : world_->get(k->second);
            if (!key || room.has(key->origin)) return;  // he only has to open it, or to look for the key
        }
        // Whoever can make what opens the lock on it is told so there.
        if (lockOn(e, true) != kNoEntity) return;
        // Who leaned in the doorway may have been put on the wrong side of it.
        if (passed(e.id) < 2) shut.push_back({e.id, box});
    }
    if (shut.empty()) return;
    const auto led = std::find_if(shut.begin(), shut.end(), [&](const auto& d) { return leads(d.second); });
    if (led != shut.end()) std::iter_swap(shut.begin(), led);
    else if (way.size() > 1 && s.all < kTriesMore) return;  // another way is known, but perhaps through what is shut, too
    for (const auto& [door, box] : shut)
        if (passes(door, box, [&](Vec3 p) { return !room.has(p); })) return log("shut in for good: put before the door");
}

// One step from a deep fall: no place to wake up and run from.
bool Game::atAnEdge() const {
    for (const Vec3 d : {Vec3{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0.7f, 0.7f, 0}, {0.7f, -0.7f, 0}, {-0.7f, 0.7f, 0}, {-0.7f, -0.7f, 0}}) {
        TraceHit hit;
        const Vec3 from = motion_.feet + Vec3{0, 0, 40}, to = from + d * kEdge;
        if (!solids_->trace(from, to, kContentsSolid | kContentsPlayerClip, hit) && !solids_->trace(to, to - Vec3{0, 0, 40 + kDeep}, kContentsSolid | kContentsPlayerClip, hit)) return true;
    }
    return false;
}

// Whoever wakes up before a gun that waits there falls again and again.
bool Game::underGuns() const {
    const Vec3 eye = playerEye();
    return std::any_of(targets_.begin(), targets_.end(), [&](const Target* t) {
        if (!t->hostile()) return false;
        const Vec3 at = t->middle(), way = eye - at;
        const float far = length(way);
        // From its outside: it may be solid itself.
        return far < kGunSees && (far <= t->radius() || solids_->sees(at + way * (t->radius() / far), eye));
    });
}

// By those that lie folded away as well, or have only got their power since.
bool Game::guarded(Vec3 feet) {
    return std::any_of(parts_.begin(), parts_.end(), [&](const auto& p) { return p->guards(*this, feet); });
}
// To the last place out of their sight, unless that is far back.
void Game::leaveGuardedPlace() {
    if (!guarded(safePlace_)) return;
    const std::vector<SafePlace> all = earlier_;
    const SafePlace bad{safePlace_, safeLocal_, safeOn_, safeYaw_};
    const auto good = [&](const SafePlace& p) { return lengthSq(p.at - bad.at) < kBackFromGuns * kBackFromGuns && !guarded(p.at); };
    while (std::any_of(earlier_.begin(), earlier_.end(), good)) {
        leaveDeadlyPlace();
        if (good({safePlace_, safeLocal_, safeOn_, safeYaw_})) return log("not before the gun again");
    }
    earlier_ = all, safePlace_ = bad.at, safeLocal_ = bad.local, safeOn_ = bad.on, safeYaw_ = bad.yaw;
    log("wakes before a gun: nowhere else to go");
}

// Whether that, or what hangs on it, now stands across the way from here to where the player would wake up.
bool Game::cutsOff(const Entity& mover) const {
    std::vector<Vec3> line{safePlace_, motion_.feet};
    NavScratch scratch;
    NavPath path;
    if (NavOptions options; !assets_.nav.empty() && assets_.nav.findPath(safePlace_, motion_.feet, options, scratch, path) && path.complete) {
        line.clear();
        for (const auto& p : path.points) line.push_back(p.position);
    }
    const auto across = [&](EntityId id) {
        const Aabb box = solids_->boxOf(id);
        // Neither what one stands on nor a step.
        if (!box.valid() || box.max.z < std::min(safePlace_.z, motion_.feet.z) + 30) return false;
        for (size_t i = 1; i < line.size(); ++i)
            if (FloorWay::crosses(line[i - 1], line[i], box)) return true;
        return false;
    };
    if (across(mover.id)) return true;
    for (const Entity& e : world_->entities())
        if (e.present() && e.bindParent == mover.id && across(e.id)) return true;
    return false;
}

void Game::riseClock(double seconds, const GameInput& in) {
    riseTime_ += seconds;
    const int down = in.riseHold ? 2 : in.riseHalf ? 1 : 0;
    if (rising_ && down > riseDown_ && riseTap_ < 0) riseTap_ = riseTime_;
    riseDown_ = down;
}

void Game::update(float dt, const GameInput& input) {
    if (!world_) return;
    riseClock(std::clamp(dt, 0.0f, 0.1f), input);
    float pace = pace_ * slowed_;
    if (dt > 0) rest_ += std::min(dt, 0.1f) * pace;
    // A display at the same rate as the game must not alternate between no step and two because of small errors. In slow
    // motion no step comes with every picture anyway, and rounding would make it faster or slower by how many there are.
    if (pace == 1 && std::fabs(rest_ - kStep) < 0.002f) rest_ = kStep;
    GameInput in = input;
    // A button that is let go again before the next step still counts.
    for (bool GameInput::*b : {&GameInput::jump, &GameInput::fire, &GameInput::reload, &GameInput::use, &GameInput::heal, &GameInput::nextWeapon, &GameInput::previousWeapon, &GameInput::nextAmmo, &GameInput::throwItem,
                                      &GameInput::nextThrowable, &GameInput::nextScope, &GameInput::gadget, &GameInput::melee, &GameInput::accept, &GameInput::decline, &GameInput::recover}) in.*b = tapped_.*b = tapped_.*b || in.*b;
    if (in.weapon < 0) in.weapon = tapped_.weapon;
    tapped_.weapon = in.weapon;
    for (uint8_t GameInput::*w : {&GameInput::riseLeft, &GameInput::riseRight}) in.*w = tapped_.*w = in.*w ? in.*w : tapped_.*w;
    constexpr float kFull = kStep - 1e-5f;  // two halves are a step, however they are rounded
    if (rest_ < kFull) {
        // Turning must not wait for the next step.
        if (driving()) {
            carLook_ = carLook_ + Vec2{in.yaw, in.pitch};
        } else if (phase_ != Phase::Cinematic && playerAlive()) {
            const float turn = turnScale();
            yaw_ = std::remainder(yaw_ + in.yaw * turn, 2 * kPi);
            pitch_ = clampf(pitch_ + in.pitch * turn, -1.5f, 1.5f);
        }
    } else {
        tapped_ = {};
    }
    while (rest_ >= kFull) {
        rest_ -= kStep;
        updating_ = true, step(in), updating_ = false;
        in.yaw = in.pitch = 0;
        // Slow motion that begins in the middle of a long picture.
        if (const float now = pace_ * slowed_; now != pace) rest_ *= now / pace, pace = now;
    }
    ahead_ = rest_ < 1e-5f ? 1 : rest_ / kStep;
}

void Game::step(const GameInput& input) {
    if (!world_) return;
    if (!updating_) riseClock(kStep / slowed_, input);
    GameInput in = input;
    if (bound_) in = {}, in.yaw = input.yaw, in.pitch = input.pitch;
    ahead_ = 1;
    if (options_.story && options_.story->leaving()) {
        // On the way out; nothing happens here any more.
        fade_ = std::min(1.0f, fade_ + kStep / 0.5f);
        before_ = motion_.feet, eyeBefore_ = eyeHeight_;
        return;
    }
    if (Screen* const s = screen())
        for (const std::string& what : s->takeDeeds()) deed(what);
    for (const auto& p : parts_)
        if (p->holds(*this)) return;
    ++ticks_;
    // Once for each: a loop of the level's script that found no end, which costs time for nothing and may be waited for.
    if (options_.trace && ticks_ % kTicksPerSecond == 0)
        for (const std::string& what : scriptComplaints(*world_))
            if (what.rfind("no end in ", 0) == 0 && endless_.insert(what).second) log("the script of " + (options_.story ? options_.story->map() : "this level") + ": " + what);
    sparedFor_ = std::max(0.0f, sparedFor_ - kStep), sinceBack_ += kStep;
    stirred_ |= input.forward != 0 || input.right != 0 || input.jump;
    hurt_ = decay(hurt_, 0.8f), hitMark_ = decay(hitMark_, 0.25f), muzzleFlash_ = decay(muzzleFlash_, 0.06f), sinceFlash_ += kStep;
    endSounds();
    blowSeen_ = clampf(blowSeen_ + (blowFor_ > 0 ? kStep / 0.05f : -kStep / 0.25f), 0, 1);
    messageFor_ = std::max(0.0f, messageFor_ - kStep);
    if (messageFor_ <= 0) title_.clear(), text_.clear();
    if (gotFor_ > 0) gotFor_ += kStep;
    if (messageFor_ <= 0 && !got_.empty()) {
        if (gotFor_ > 0) got_.clear(), gotHint_.clear(), gotFor_ = 0;
        else tellGot();
    }
    show_.update(kStep);
    for (Effect& e : effects_) e.age += kStep;
    for (ShotLight& l : shotLights_) l.age += kStep;
    shotLights_.erase(std::remove_if(shotLights_.begin(), shotLights_.end(), [](const ShotLight& l) { return l.age >= kShotLightFor; }), shotLights_.end());
    effects_.erase(std::remove_if(effects_.begin(), effects_.end(), [](const Effect& e) { return e.age > e.life; }), effects_.end());

    if (film_.running) {
        stepFilm();
        stepSenses();
        useTarget_ = kNoEntity, prompt_.clear();
        return;
    }
    if (stepParts(in)) {
        stepDirected();
        for (int i = 1; i < kFast && director_ && director_->hurry() && !(options_.story && options_.story->leaving()) && stepParts({}); ++i) stepDirected(true);
        stepSenses();
        return;
    }
    stepSenses();
    if (phase_ != Phase::Dead) fade_ = decay(fade_, comesUp_);
    if (fade_ <= 0) comesUp_ = kComesUp;

    before_ = motion_.feet;
    eyeBefore_ = eyeHeight_;
    if (playerAlive() && driving()) {
        placeBodies();
        drive(in);
    } else if (playerAlive()) {
        GameInput now = in;
        bool held = false;
        if (!seat_)
            for (const auto& p : parts_) held = p->steer(*this, now) || held;
        const float turn = held ? 1 : turnScale();
        yaw_ = std::remainder(yaw_ + now.yaw * turn, 2 * kPi);
        pitch_ = clampf(pitch_ + now.pitch * turn, -1.5f, 1.5f);
        placeBodies();
        if (seat_) {
            // The part has the input.
            motion_.velocity = {}, wish_ = {};
            useTarget_ = kNoEntity, prompt_.clear();
            useHeld_ = in.use, jumpHeld_ = in.jump;
            motion_.step(kStep, {}, 0, tuning_, LevelSolids::Query(*solids_, Mover::Player, world_->player()));
            tendHealth(in);
        } else {
            movePlayer(now);
            if (held) useTarget_ = kNoEntity, prompt_.clear(), useHeld_ = true;
            else useThings(now);
            lowerHands(now);
            if (!handsDown()) useWeapons(now);
        }
    } else {
        deadFor_ = rising_ ? std::min(deadFor_ + kStep, 1.0f) : deadFor_ + kStep;
        useTarget_ = kNoEntity, prompt_.clear();
        if (driving()) {
            // It rolls out.
            solids_->near(car_->vehicle.position(), 500, car_->ground.placed);
            car_->vehicle.step({});
            car_->vehicle.takeEvents();
            car_->camera.step(car_->vehicle, {});
            motion_.feet = car_->vehicle.position(), motion_.velocity = car_->vehicle.velocity();
            yaw_ = car_->camera.view().yaw;
        } else {
            eyeHeight_ += (14 - eyeHeight_) * (1 - std::exp(-5 * kStep));
            motion_.step(kStep, {}, 0, tuning_, LevelSolids::Query(*solids_, Mover::Player, world_->player()));
        }
        fade_ = clampf((deadFor_ - 1.5f) / 1.5f, 0, 1);
        const bool waits = std::any_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->wakes(); });
        if (!waits && (deadFor_ > 4 || (deadFor_ > 1.5f && (in.fire || in.use) && !fireHeld_))) respawn();
    }
    fireHeld_ = in.fire || in.use;
    animateHands(kStep);

    int fighting = 0;
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (!e || !e->present()) continue;
        b->step(*this, kStep);
        fighting += b->threatens();
    }
    trails_.step(kStep);
    fliesNow_ = true;
    for (size_t i = 0; i < flying_.size();) {
        if (flying_[i].step(*this, kStep)) ++i;
        else flying_.erase(flying_.begin() + std::ptrdiff_t(i));
    }
    fliesNow_ = false;
    for (const Projectile& p : std::exchange(launched_, {}))
        if (flying_.size() < 64) flying_.push_back(p);
    for (Travel& t : travels_) {
        const Entity* e = world_->get(t.entity);
        if (!e) continue;
        t.time = t.time < t.flight.seconds ? t.time + kStep : 0;  // the scripts start over at the end
        const float at = t.curve.length() * flightProgress(t.flight, t.time);
        const Vec3 d = t.curve.direction(at);
        const Mat4 turn = Mat4::rotationZ(std::remainder(std::atan2(d.y, d.x) - t.yaw, 2 * kPi));
        world_->setTransform(t.entity, t.curve.point(at) + t.offset, {transformVector(turn, t.axis.x), transformVector(turn, t.axis.y), t.axis.z});
    }
    world_->setTransform(world_->player(), motion_.feet, playerAxis());
    if (options_.story) stepStory(in);
    stepStand();
    world_->setPlayerDriving(driving());
    if (const GameView v = view(); true) world_->setPlayerView(v.eye, forwardFromAngles(v.yaw, v.pitch));
    // Whoever stands on a lift goes with it, and turns with what turns.
    struct Stand {
        Bandit* who;  // nobody: the player
        EntityId floor;
        Vec3 at;
        Axis turned;
        Vec3 feet;
    };
    std::vector<Stand> stands;
    const auto standsOn = [&](Bandit* who, const Capsule& c, Vec3 feet) {
        if (const Entity* floor = world_->get(solids_->under(c, feet))) stands.push_back({who, floor->id, floor->origin, floor->axis, feet});
    };
    // Also who has fallen: back on his feet he would be below, and the lift gone.
    if (!driving() || !playerAlive()) carStood_.known = false;  // whoever wakes up does so somewhere else
    else if (carStands()) carStood_ = {car_->vehicle.position(), car_->vehicle.yaw(), true};
    if (motion_.grounded && !driving() && !seat_ && ride_.empty()) {
        const size_t others = stands.size();
        standsOn(nullptr, tuning_.capsule, motion_.feet);
        const Entity* on = stands.size() > others ? world_->get(stands.back().floor) : nullptr;
        stood_ = motion_.feet, stoodOn_ = on ? on->id : kNoEntity, stoodKnown_ = true;
        if (on) stoodLocal_ = on->axis.toLocal(stood_ - on->origin);
    }
    for (const std::unique_ptr<Bandit>& b : bandits_)
        if (const Entity* e = world_->get(b->entity()); e && e->present() && e->bindParent == kNoEntity && b->stands()) standsOn(b.get(), b->capsule(), b->feet());
    world_->step();
    bool taken = false;  // the player, by a lift
    for (const Stand& s : stands) {
        const EntityId id = s.who ? s.who->entity() : world_->player();
        const Entity *floor = world_->get(s.floor), *e = world_->get(id);
        // Unless a script has just put them somewhere else.
        if (!floor || !floor->present() || !e || lengthSq(e->origin - s.feet) >= 0.01f) continue;
        const Vec3 to = floor->origin + floor->axis.toWorld(s.turned.toLocal(s.feet - s.at)), by = to - s.feet;
        // Not when it was put somewhere else at once.
        const Vec3 ahead = floor->axis.toWorld(s.turned.toLocal({1, 0, 0}));
        if (lengthSq(by) >= 60 * 60 || (lengthSq(by) == 0 && ahead.y == 0)) continue;
        const float turn = std::atan2(ahead.y, ahead.x);
        if (s.who) {
            s.who->carry(*world_, by, turn);
        } else {
            motion_.feet = to, taken = true;
            yaw_ += turn;
            world_->setTransform(id, to, playerAxis());
            // It may not come down again for whoever would wake up where it was.
            if (lengthSq(by) > 0) safePlace_ = to, safeYaw_ = yaw_, safeOn_ = s.floor, safeLocal_ = floor->axis.toLocal(to - floor->origin);
        }
    }
    digest();
    if (options_.story) options_.story->step(*world_);
    solids_->follow(*world_);
    EntityId pressed = kNoEntity;
    if (Vec3 to; !driving() && !seat_ && ride_.empty() && solids_->pushed(Mover::Player, tuning_.capsule, motion_.feet, world_->player(), to, &pressed)) {
        motion_.feet = to;
        world_->setTransform(world_->player(), to, playerAxis());
    }
    // Under a gate or a lift that comes down.
    if (const Entity* by = world_->get(pressed); by && ticks_ % 6 == 0)
        if (const std::string how = by->fields.text("crushDamage"); !how.empty()) world_->damage(world_->player(), damageOf(*assets_.decls, how), by->id);
    if ((solids_->appeared() || (taken && ticks_ >= roomAgain_)) && playerAlive() && !driving() && !seat_ && ride_.empty()) makeRoom();

    watchLift(taken);
    if (ticks_ % 60 == 0) {
        buryDead();
        if (motion_.grounded && playerAlive() && !driving()) {
            if (lately_.size() >= kLately) lately_.erase(lately_.begin());
            lately_.push_back({motion_.feet, yaw_});
        }
    }

    // A quiet moment is a good one to come back to.
    calmFor_ = fighting || spared() || !motion_.grounded || !playerAlive() || driving() ? 0 : calmFor_ + kStep;
    if ((calmFor_ > kCalm && !underGuns() && !guarded(motion_.feet) && !atAnEdge()) || (shutBehind_ && motion_.grounded && playerAlive() && !driving())) checkpoint();
    // Someone who runs past a fight should not have to come all the way again.
    if (motion_.grounded && playerAlive() && !driving() && !spared() && sinceHurt_ > 3 && lengthSq(motion_.feet - safePlace_) > kFarOn * kFarOn && !underGuns() && !guarded(motion_.feet) && !atAnEdge()) checkpoint();
    if (playerAlive() && !driving() && !seat_ && ride_.empty() && !climbing_) stepFall(length(wish_)), stepLid(length(wish_)), stepLiftAway(length(wish_)), stepHall(length(wish_)), stepWedged(length(wish_)), stepNiche(length(wish_)), stepFilled(length(wish_)), stepShutOut(length(wish_)), stepShutIn(length(wish_)), stepLedge(length(wish_));
    if (!driving() && belowTheLevel()) world_->damage(world_->player(), 1e6f, kNoEntity);
}

// Where enemies keep coming the dead would pile up without end, each of them to be drawn and saved. The oldest go,
// where nobody sees it, and first those who have nothing left on them.
void Game::buryDead() {
    const auto lies = [&](const Bandit& b) {
        const Entity* e = world_->get(b.entity());
        return b.dead() && e && e->present() && e->id > world_->player();  // those of the level itself are few
    };
    // Those who went a second ago are really gone now.
    bandits_.erase(std::remove_if(bandits_.begin(), bandits_.end(), [&](const std::unique_ptr<Bandit>& b) {
        if (!b->dead() || world_->get(b->entity())) return false;
        silence(uint64_t(b->entity())), banditOf_.erase(b->entity());
        return true;
    }), bandits_.end());
    size_t n = size_t(std::count_if(bandits_.begin(), bandits_.end(), [&](const auto& b) { return lies(*b); }));
    const Vec3 eye = playerEye(), ahead = forwardFromAngles(yaw_, 0);
    for (const bool any : {false, true})
        for (size_t i = 0; i < bandits_.size() && n > (any ? 2 * kMostDead : kMostDead); ++i) {
            const Bandit& b = *bandits_[i];
            if (!lies(b) || (!any && !b.searched)) continue;
            const Vec3 at = b.feet() + Vec3{0, 0, 30}, d = at - eye;
            if (lengthSq(d) < kNearDead * kNearDead || (dot(d, ahead) > 0 && solids_->sees(eye, at))) continue;
            world_->remove(b.entity());
            --n;
        }
}

void Game::placeBodies() {
    solids_->bodies.clear();
    solids_->bodies.push_back({world_->player(), motion_.feet, kRadius, tuning_.capsule.height});
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (e && e->present() && !b->dead()) solids_->bodies.push_back({b->entity(), b->feet(), b->capsule().radius, b->capsule().height});
    }
    if (people_) {
        // Settlers stand on narrow catwalks, some of them on purpose. Whoever keeps pushing gets past them.
        EntityId pressed = kNoEntity;
        bool between = false;
        for (const Person& p : people_->all()) {
            const Vec3 d = p.feet() - motion_.feet;
            if (!people_->present(p) || lengthSq(d) > 400 * 400) continue;
            const float away = length(Vec3{d.x, d.y, 0});
            const bool level = std::fabs(d.z) < 80;
            if (level && away < kRadius + kSettlerRadius + 4 && dot(d, wish_) > 0.3f * away) pressed = p.entity();
            if (p.entity() == letBy_ && level && away < kRadius + kSettlerRadius + 6) between = true;
            else solids_->bodies.push_back({p.entity(), p.feet(), kSettlerRadius, 80});
        }
        if (!between) letBy_ = kNoEntity;
        pushing_ = pressed == kNoEntity ? 0 : pushing_ + kStep;
        if (pushing_ > kPushFor) letBy_ = pressed;
    }
    for (const Car* c : otherCars())
        if (lengthSq(c->vehicle.position() - motion_.feet) < 1000 * 1000)
            for (float x : {-55.0f, 0.0f, 55.0f}) solids_->bodies.push_back({kNoEntity, c->vehicle.position() + c->vehicle.forward() * x, 36, 56});
    const auto block = [&](const Vehicle& v) {
        for (float x : {-28.0f, 28.0f}) solids_->bodies.push_back({kNoEntity, v.position() + v.forward() * x, 30, 46});
    };
    if (car_ && !car_->driven) block(car_->vehicle);
    for (const Parked& p : parked_)
        if (p.there && (!car_ || p.entity != car_->entity)) block(p.car->vehicle);
}

void Game::movePlayer(const GameInput& in) {
    if (!ride_.empty()) {
        // Hanging from the zipline.
        // As fast as the slope makes him, and braking so as to be slow at the end.
        if (const Entity* line = world_->get(rideOn_)) {
            float rest = 0;
            for (size_t i = 0; i < ride_.size(); ++i) rest += length(ride_[i] - (i ? ride_[i - 1] : motion_.feet));
            const auto of = [&](const char* key, float fallback, float least, float most) { return clampf(float(line->fields.number(std::string("ziplinePhysicsParams.") + key, double(fallback))), least, most); };
            const Vec3 d = normalize(ride_.front() - motion_.feet, {});
            rideSpeed_ += (d.z * of("gravity", -750, -5000, 0) + of("acceleration", 0, 0, 5000) - of("friction", 50, 0, 1000)) * kStep;
            const float slows = of("brakingDecel", 1500, 100, 20000);
            rideSpeed_ = clampf(rideSpeed_, kSlowestRide, std::min(kFastestRide, std::sqrt(kRideEnds * kRideEnds + 2 * slows * rest)));
        }
        float left = rideSpeed_ * kStep;
        Vec3 at = motion_.feet;
        while (!ride_.empty() && left > 0) {
            const Vec3 d = ride_.front() - at;
            const float l = length(d);
            if (l > left) {
                at += d * (left / l);
                break;
            }
            at = ride_.front();
            left -= l;
            ride_.erase(ride_.begin());
        }
        motion_.feet = at;
        motion_.velocity = {};
        if (ride_.empty()) {
            const Entity* line = world_->get(rideOn_);
            endSounds();
            if (line) sound(line->fields.text("ziplineSounds.sndStop"), motion_.feet), sound(line->fields.text("ziplineSounds.sndDetach"), motion_.feet);
            motion_.grounded = false;
            // Out of whatever the end of the line hangs next to.
            const LevelSolids::Query solid(*solids_, Mover::Player, world_->player());
            motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, {0, 0, 0.5f}, false, tuning_.minGroundZ, nullptr);
        }
        return;
    }
    // Whoever has been thrown over an invisible wall into the block that it is gets out of there again.
    if (ticks_ % 8 == 0 || insideClip_) insideClip_ = assets_.solids.insideClip(Mover::Player, motion_.feet);
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player(), !insideClip_ && thrownFor_ <= 0);
    // Crouching.
    if (in.crouch != crouching_) {
        Contact c;
        Capsule tall = tuning_.capsule;
        tall.height = kStandHeight;
        if (in.crouch || !solid.deepest(tall, motion_.feet, 3, c)) {
            crouching_ = in.crouch;
            tuning_.capsule.height = crouching_ ? kCrouchHeight : kStandHeight;
            sound(crouching_ ? "object_event/movement/crouch_stand/crouch" : "object_event/movement/crouch_stand/stand", motion_.feet);
        }
    }
    eyeHeight_ += ((crouching_ ? crouchEye_ : standEye_) - eyeHeight_) * (1 - std::exp(-12 * kStep));

    Vec3 wish = forwardFromAngles(yaw_, 0) * clampf(in.forward, -1, 1) + rightFromYaw(yaw_) * clampf(in.right, -1, 1);
    const float l = length(wish);
    if (l > 1) wish = wish * (1 / l);
    // One cannot fire and sprint at once. Firing wins, as on glass a full push of the stick is a sprint already.
    sprintWait_ = in.fire || in.throwItem || in.melee ? kAfterShot : std::max(0.0f, sprintWait_ - kStep);
    const bool sprint = in.sprint && in.forward > 0.5f && !crouching_ && gun_.zoom() <= 0 && !gun_.reloading() && sprintWait_ <= 0;
    sprints_ = sprint;
    float speed = crouching_ ? kCrouchSpeed : sprint ? kSprintSpeed : kRunSpeed;
    speed *= 1 + (gun_.zoomMove() * (crouching_ ? gun_.def().zoomCrouch : 1) - 1) * gun_.zoom();
    wish_ = wish;
    tries_.step(motion_.feet, wish, wayOut_.empty() ? nullptr : &wayOut_.front());

    if (climb(in, wish)) return tendHealth(in);

    const bool jump = in.jump && !jumpHeld_ && motion_.canJump() && !crouching_;
    jumpHeld_ = in.jump;
    if (jump) sound("player_jump", motion_.feet, uint64_t(world_->player()));
    const bool wasInAir = !motion_.grounded;
    if (!wasInAir) fall_.top = motion_.feet.z;
    fall_.top = std::max(fall_.top, motion_.feet.z);
    if (wasInAir) fallSpeed_ = std::max(fallSpeed_, -motion_.velocity.z);
    // Who was thrown off his vehicle flies on as fast as he was, whatever he wants.
    motion_.step(kStep, thrownFor_ > 0 ? Vec3{motion_.velocity.x, motion_.velocity.y, 0} : wish * speed, jump ? std::sqrt(2 * kGravity * kJumpHeight) : 0, tuning_, solid);
    motion_.settle(kStep);
    if (thrownFor_ > 0) landThrown();
    const float moves = motion_.grounded ? clampf(length(Vec3{motion_.velocity.x, motion_.velocity.y, 0}) / kRunSpeed, 0, 1) : 0;
    handsMove_ += (moves - handsMove_) * std::min(1.0f, kStep * 8);
    if (motion_.grounded) {
        if (wasInAir && fallSpeed_ > 250) footstep(Gait::Landing);
        if (fallSpeed_ > kSafeFall) {
            const char* const how = fallSpeed_ > kFatalFall ? "fatalfall" : fallSpeed_ > kHardFall ? "hardfall" : "softfall";
            const Field* harm = assets_.decls->find("damage", std::string("damage/code_referenced/") + how);
            const float fallback = fallSpeed_ > kFatalFall ? 300 : fallSpeed_ > kHardFall ? 40 : 20;
            landed_ = world_->tick();
            world_->damage(world_->player(), harm ? clampf(float(harm->number("edit.maxDamage", double(fallback))), 0, 1000) : fallback, kNoEntity);
        }
        fallSpeed_ = 0;
        if (wasInAir && fall_.top - motion_.feet.z > kDeepFall) {
            if (!fall_.asks || !fall_.known) fall_.from = {safePlace_, safeLocal_, safeOn_, safeYaw_};
            fall_.known = fall_.asks = true, fall_.tried = 0, fall_.at = motion_.feet, fall_.pit.drop();
            if (fall_.top - motion_.feet.z > kDeepHall && !(hall_.asks && hall_.known)) hall_ = {}, hall_.from = fall_.from, hall_.at = motion_.feet, hall_.known = hall_.asks = true;
        }
        const Vec3 v{motion_.velocity.x, motion_.velocity.y, 0};
        walked_ += length(v) * kStep;
        // Two steps, left and right, make one swing of the hands. Unlike walked_ this never jumps.
        stride_ = std::fmod(stride_ + length(v) * kStep / (crouching_ ? 60 : 82), 2.0f);
        if (walked_ > (crouching_ ? 60 : 82)) {
            walked_ = 0;
            footstep(crouching_ ? Gait::Crouch : sprints_ ? Gait::Sprint : length(v) < 0.5f * kRunSpeed ? Gait::Slow : Gait::Run);
        }
    }
    tendHealth(in);
}

// The walls that only keep people in do not hold who flies over a guard rail: the goals are behind them. Nobody could
// walk back through one, so whoever comes down behind it finds himself beside the vehicle again, unhurt. So does whoever
// comes down too hard: behind one of the goals is a gorge.
void Game::landThrown() {
    thrownFor_ += kStep;
    if (!motion_.grounded && thrownFor_ < kThrownFor) return;
    thrownFor_ = 0;
    const Vec3 up{0, 0, 40};
    TraceHit hit;
    if (motion_.grounded && fallSpeed_ <= kSafeFall && !assets_.solids.insideClip(Mover::Player, motion_.feet) && !solids_->trace(motion_.feet + up, thrownFrom_ + up, kContentsPlayerClip, hit) && !solids_->trace(thrownFrom_ + up, motion_.feet + up, kContentsPlayerClip, hit)) return;
    Vec3 feet = thrownFrom_;
    if (car_) car_->vehicle.findExit(LevelSolids::Query(*solids_, Mover::Player, world_->player()), tuning_.capsule, feet);
    placePlayer(feet, yaw_);
    log("back beside the vehicle");
}

void Game::knock(Vec3 velocity) {
    if (!playerAlive() || driving() || !ride_.empty()) return;
    // What strikes several times a second would lift him over the walls.
    if (!motion_.grounded) velocity.z = std::min(velocity.z, motion_.velocity.z);
    motion_.velocity = velocity;
    if (velocity.z > 0) motion_.grounded = false, motion_.touching = motion_.hanging = 0;
    fallSpeed_ = 0;
}

// Toward a ladder leads up and away from it down, wherever one looks. A jump lets go.
bool Game::climb(const GameInput& in, Vec3 wish) {
    letGo_ = std::max(0.0f, letGo_ - kStep);
    const bool held = std::exchange(climbing_, false);
    if (held && lengthSq(stepOver_) > 0) {
        // Over the edge, to or from the floor above.
        const Vec3 d = stepOver_ - motion_.feet;
        const float left = length(d), way = kRunSpeed * kStep;
        motion_.feet = left > way ? motion_.feet + d * (way / left) : stepOver_;
        motion_.velocity = {}, motion_.grounded = false;
        if (left <= way) stepOver_ = {};
        return climbing_ = true;
    }
    if (letGo_ > 0) return false;
    bool above = false;
    for (const Ladder& ladder : solids_->ladders()) {
        const Aabb& l = ladder.box;
        const Vec3 feet = motion_.feet;
        Vec3 on = l.center() - ladder.landing;
        on.z = 0, on = normalize(on);
        // From above, by keeping on toward it; at once where nothing holds one back at the edge.
        if (ladder.floorAbove && motion_.grounded && length(feet - ladder.landing) < 40 && dot(wish, on) > 0.7f) {
            above = true, onEdge_ += kStep;
            if (onEdge_ < kOverEdge && dot(l.center() - feet, on) > 12) break;
            onEdge_ = 0;
            stepOver_ = Vec3{ladder.foot.x, ladder.foot.y, l.max.z - 12};
            return climbing_ = true;
        }
        Vec3 to = Vec3{clampf(feet.x, l.min.x, l.max.x), clampf(feet.y, l.min.y, l.max.y), feet.z} - feet;
        const float away = length(to);
        if (away > kRadius + 14 || feet.z > l.max.z || feet.z < l.min.z - 40) continue;
        if (away > 1e-3f) to = to * (1 / away);
        else to = normalize(Vec3{l.center().x - feet.x, l.center().y - feet.y, 0});
        const float push = dot(wish, to);
        if (motion_.grounded && push < 0.5f) continue;
        // Nor whoever comes along beside it and can still walk to its foot: he would hang there at the wrong side.
        if (const Vec3 across{-on.y, on.x, 0}; !held && std::fabs(feet.z - ladder.foot.z) < 60 && std::max(std::fabs(on.x), std::fabs(on.y)) > 0.95f &&
            std::fabs(dot(feet - l.center(), across)) > std::fabs(dot((l.max - l.min) * 0.5f, across)) + kBeforeRungs) {
            TraceHit wall;
            const Vec3 chest{0, 0, 40};
            if (!solids_->trace(feet + chest, Vec3{ladder.foot.x, ladder.foot.y, feet.z} + chest, kContentsSolid | kContentsPlayerClip, wall)) continue;
        }
        // Whoever jumps past does not mean to climb; whoever falls along it does.
        if (!held && !motion_.grounded && push < 0.3f && motion_.velocity.z > -60) continue;
        if (in.jump && !jumpHeld_ && held) {
            letGo_ = 0.5f, jumpHeld_ = true, motion_.velocity = to * -120 + Vec3{0, 0, 120};
            sound("player_jump", feet, uint64_t(world_->player()));
            return false;
        }
        const LevelSolids::Query solid(*solids_, Mover::Player, world_->player(), false);
        float up = std::fabs(push) < 0.15f ? 0 : push * kClimbSpeed;
        if (!ladder.floorAbove && feet.z >= l.max.z - 4) up = std::min(up, 0.0f);
        motion_.feet = slideCapsule(solid, tuning_.capsule, feet, (wish - to * push) * (kClimbSpeed * 0.5f * kStep), false, tuning_.minGroundZ, nullptr);
        bool hit = false;
        motion_.feet = sweepVertical(solid, tuning_.capsule, motion_.feet, up * kStep, &hit);
        if (hit && up < 0) {
            motion_.velocity = {};  // back on the floor
            return false;
        }
        jumpHeld_ = in.jump;
        motion_.velocity = {}, motion_.grounded = false, fallSpeed_ = 0;
        handsMove_ += (0 - handsMove_) * std::min(1.0f, kStep * 8);
        walked_ += std::fabs(motion_.feet.z - feet.z);
        if (walked_ > 34) walked_ = 0, sound(kRungSound, motion_.feet);
        // Up to the last rung, or to the edge overhead.
        if (ladder.floorAbove && up > 0 && (motion_.feet.z >= l.max.z - 2 || (hit && motion_.feet.z > l.max.z - 90))) stepOver_ = ladder.landing;
        return climbing_ = true;
    }
    if (!above) onEdge_ = 0;
    return false;
}

void Game::footstep(Gait gait) {
    const std::string& table = stepTables_[size_t(gait)];
    std::string step = gait == Gait::Crouch ? std::string() : stepSound_;
    TraceHit ground;
    if (!table.empty() && solids_->trace(motion_.feet + Vec3{0, 0, 24}, motion_.feet - Vec3{0, 0, 24}, kContentsSolid, ground)) {
        std::vector<ImpactLook>& all = impacts_[table];
        if (all.empty()) all = impactLooks(*assets_.decls, table);
        if (const size_t kind = ground.surfaceType < all.size() ? ground.surfaceType : 0; !all[kind].sound.empty()) step = all[kind].sound;
    }
    if (!step.empty()) sound(step, motion_.feet);
}

void Game::tendHealth(const GameInput& in) {
    sinceHurt_ += kStep;
    Actor& self = *world_->get(world_->player())->actor;
    if (in.heal && !healHeld_ && healing_ <= 0 && healWait_ <= 0 && self.health < self.maxHealth && inventory_.useBandage()) {
        const Field* d = assets_.decls->find("health", "inventory/health/bandages");
        healing_ = d ? clampf(float(d->number("edit.healthAmount", 100)), 1, 1000) : self.maxHealth;
        healWait_ = d ? clampf(float(d->number("edit.quickUseCoolDown")) / 1000, 0, 30) : 0;
        sound("items/health/use", playerEye(), uint64_t(world_->player()));
    }
    healWait_ = std::max(0.0f, healWait_ - kStep);
    healHeld_ = in.heal;
    const auto& back = skill() >= Bandit::kHard ? kHealsBackHard : kHealsBack;
    float more = sinceHurt_ > back.after ? back.perSecond * kStep : 0;
    if (healing_ > 0) more += 60 * kStep, healing_ -= 60 * kStep;
    self.health = std::min(self.maxHealth, self.health + more);
    if (self.health >= self.maxHealth) healing_ = 0;
}

void Game::take(size_t i) {
    std::vector<Pickup> all{pickups_[i]};
    const Entity* e = world_->get(all[0].entity);
    const std::string own = e ? e->fields.text("sound_pickup") : std::string();
    for (const EntityId other : world_->itemsWith(all[0].entity))
        for (const Pickup& p : pickups_)
            if (p.entity == other && canCarryMore(p.item) && (!options_.story || options_.story->canTake(*world_, other)) && !behindHatch(*world_->get(other))) {
                all.push_back(p);
                break;  // one whose layer came later is listed twice
            }
    // The weapon before its rounds: those are for something then.
    std::stable_partition(all.begin(), all.end(), [](const Pickup& p) { return isWeapon(p.item); });
    std::vector<LootItem> items;
    for (const Pickup& p : all) items.push_back({p.item, p.count});
    take(items, own == "NULL" ? std::string() : own);
    for (const Pickup& p : all) {
        log("took " + p.item);
        world_->itemTaken(p.entity);
        pickups_.erase(std::remove_if(pickups_.begin(), pickups_.end(), [&](const Pickup& o) { return o.entity == p.entity; }), pickups_.end());
    }
}

bool Game::canCarryMore(const std::string& item) const {
    const Field* decl = findItem(*assets_.decls, item);
    return inventory_.count(item) < (decl ? int(decl->number("maxCount", 999999)) : 999999);
}

Vec3 Game::gripOf(const Entity& e) const {
    Vec3 at = e.origin;
    if (const auto middle = doorMiddles_.find(e.id); middle != doorMiddles_.end()) at += e.axis.toWorld(middle->second);
    if (e.className == "idProp_Zipline") at.z -= kGrip;
    return at;
}

void Game::useThings(const GameInput& in) {
    useTarget_ = kNoEntity;
    prompt_.clear();
    const bool pressed = in.use && !useHeld_;
    useHeld_ = in.use;
    if (!ride_.empty()) return;
    const Vec3 middle = motion_.feet + Vec3{0, 0, 40};
    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Entity* e = world_->get(pickups_[i].entity);
        if (!e || !e->present()) continue;
        // Most of them are elsewhere.
        const Vec3 d = e->origin - middle;
        if (d.x * d.x + d.y * d.y >= kTakeRadius * kTakeRadius || std::fabs(d.z) >= 75) continue;
        // Not what one cannot carry more of.
        if (!canCarryMore(pickups_[i].item)) continue;
        if (options_.story && !options_.story->canTake(*world_, e->id)) continue;
        if (behindHatch(*e)) continue;
        return take(i);
    }
    // The dead have something on them.
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (!b->dead() || b->searched || !e || !e->present()) continue;
        const Vec3 d = b->feet() - motion_.feet;
        if (d.x * d.x + d.y * d.y > kTakeRadius * kTakeRadius || std::fabs(d.z) > 75) continue;
        b->searched = true;
        searched_.insert(e->name);
        std::vector<LootItem> items;
        if (loot_.search(*world_, e->def, *e, rng_, items)) {
            // In a level that does not say, a few rounds.
            if (items.empty() && loot_.empty()) items.push_back({gun_.def().ammo, b->weapon().melee ? 4 : 8});
            shareRounds(items);
            take(items);
            deed("met/loot");
        }
    }
    if (options_.story && useStory(in, pressed)) return;
    // The thing closest to the middle of the view.
    const Vec3 eye = playerEye(), ahead = forwardFromAngles(yaw_, pitch_);
    float best = 0.72f;
    EntityId shut = kNoEntity;
    float shutBest = 0;
    for (const Entity& e : world_->entities()) {
        if (!e.present()) continue;
        // Nearly all of them. A few stand far from where they are hung up.
        if (lengthSq(e.origin - middle) > kNear * kNear && (e.className != "idMover" || lengthSq(gripOf(e) - middle) > kNear * kNear)) continue;
        const bool door = e.className == "idDoor_Parametric", line = e.className == "idProp_Zipline";
        const char* const other = door || line ? nullptr : world_->promptOf(e);
        if (!door && !line && !other) continue;
        const Vec3 there = gripOf(e);
        Vec3 d = there - eye;
        const float reach = door ? kReach : kTalkReach;
        if (d.x * d.x + d.y * d.y > reach * reach || std::fabs(d.z) > 140) continue;
        d.z *= 0.3f;  // looking slightly up or down should not matter
        float facing = dot(normalize(d), normalize(Vec3{ahead.x, ahead.y, ahead.z * 0.3f}));
        // Right under the handle of a line it is ahead of nobody, wherever he looks.
        if (line && std::hypot(d.x, d.y) < kUnderLine) facing = std::max(facing, 0.73f);
        // The place for a charge is in the surface of what it is to blow up. A sheet hangs around what it is for, and is
        // wider than its middle.
        if (facing < best || !canReach(eye, there, e.id, other ? kInSurface : e.className == "idDoor_Blocker" ? kSheet : 30)) continue;
        if (door) {
            DoorLogic* logic = doorOf(world_->get(e.id));
            if (!logic || (logic->state() != DoorLogic::State::Closed && e.fields.boolean("forceUnusableWhenOpened"))) continue;
            if (logic->locked() && !logic->hasKey(*world_, e)) {
                // It can only be rattled. Whatever else there is comes first: the lock that hangs on it, for one.
                if (facing > shutBest) shutBest = facing, shut = e.id;
                continue;
            }
            prompt_ = logic->locked() ? "Unlock" : logic->state() == DoorLogic::State::Closed ? "Open" : "Close";
        } else {
            prompt_ = other ? other : "Ride the zipline";
        }
        best = facing;
        useTarget_ = e.id;
    }
    if (useTarget_ == kNoEntity && shut != kNoEntity) prompt_ = "Locked", useTarget_ = shut;
    if (const Entity* box = useTarget_ == kNoEntity ? container(eye, ahead) : nullptr) {
        prompt_ = "Search";
        useTarget_ = box->id;
        if (!pressed) return;
        containers_.erase(box->id);
        opened_.insert(box->name);
        take(LootTables::open(*box, rng_));
        return;
    }
    if (pressed && useTarget_ != kNoEntity) world_->use(useTarget_, world_->player());
}

std::string Game::keepsFrom(Vec3 feet, const Entity& e) const {
    const Vec3 eye = feet + Vec3{0, 0, eyeHeight_}, middle = feet + Vec3{0, 0, 40};
    if (!e.fields.text("inventoryDecl").empty()) {
        constexpr float kArm = 120, kClutter = 50, kCounter = 100;  // as in useStory
        const Vec3 d = e.origin - middle, f = e.origin - eye;
        if (d.x * d.x + d.y * d.y < kTakeRadius * kTakeRadius && std::fabs(d.z) < 75) return {};
        if (f.x * f.x + f.y * f.y > kArm * kArm || std::fabs(f.z) > 100) return "far";
        return canReach(eye, e.origin + Vec3{0, 0, 4}, e.id, kClutter, kCounter) ? "" : "behind something";
    }
    const bool door = e.className == "idDoor_Parametric", line = e.className == "idProp_Zipline";
    const bool box = std::count(containers_.begin(), containers_.end(), e.id) > 0;
    const Vec3 there = box && e.clipBounds.valid() ? e.clipBounds.center() : gripOf(e), d = there - eye;
    const float reach = door ? kReach : box ? 100 : kTalkReach;
    if (d.x * d.x + d.y * d.y > reach * reach || std::fabs(d.z) > 140) return "far";
    if (!box && !door && !line && e.className != "idMover" && lengthSq(e.origin - middle) > kNear * kNear) return "far from its own origin";
    return canReach(eye, there, e.id, door || line || box ? 30 : kInSurface) ? "" : "behind something";
}

// Not through walls, nor through what the mission has yet to take away.
bool Game::canReach(Vec3 eye, Vec3 thing, EntityId id, float slack, float barrier) const {
    const auto free = [&](uint32_t what, float room) {
        TraceHit hit;
        EntityId in = kNoEntity;
        return !solids_->trace(eye, thing, what, hit, &in) || in == id || length(thing - hit.position) < room;
    };
    return free(kContentsSolid | kContentsShotClip, slack) && free(kContentsPlayerClip, std::max(slack, barrier));
}

// A machine may show what it has made before it opens. What a script moves to and fro is no clutter that one reaches past.
bool Game::behindHatch(const Entity& thing) const {
    const Vec3 at = thing.origin + Vec3{0, 0, 4};
    return solids_->between(playerEye(), at, [&](EntityId id) {
        const Entity* const e = world_->get(id);
        return e && id != thing.id && id != thing.bindParent && e->className == "idMover" && !solids_->boxOf(id).overlaps({at, at}) && openers_.scripted(*world_, *e);
    });
}

bool Game::helped() const {
    return options_.help && inRow_ >= kHardPlace && !driving() && std::none_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->contest(); });
}

float Game::mercy() {
    float eased = 1;
    for (const auto& p : parts_)
        if (options_.help && p->contest()) eased = std::min(eased, p->eases(*this));
    if (eased < 1) return eased;
    return inRow_ < kHarderPlace || length(motion_.feet - fellAt_) > 2 * kSamePlace || !helped() ? 1 : std::max(0.5f, std::pow(0.8f, float(inRow_ - kHarderPlace + 1)));
}

bool Game::engineer() { return clothesOf(*assets_.decls, purseOf(*this).items()).engineer; }

void Game::hurtPlayer(float amount, Vec3 from, EntityId by, const std::string& how) {
    if (const Bandit* b = banditAt(by); b && b->friendly()) return;
    if (!playerAlive() || film_.running || (spared() && by != world_->player())) return;
    if (driving())
        for (const auto& p : parts_)
            if (p->shield(*this, amount * options_.damageToPlayer, from, by)) {
                hurt_ = std::max(hurt_, 0.6f), hurtYaw_ = std::remainder(std::atan2(from.y - playerEye().y, from.x - playerEye().x) - yaw_, 2 * kPi);
                return;
            }
    if (options_.story) {
        // No suit helps against a giant's fists.
        const Field* harm = how.empty() ? nullptr : assets_.decls->find("damage", how);
        if (!harm || !harm->boolean("edit.ignoreArmor")) amount *= 1 - clothesOf(*assets_.decls, purseOf(*this).items()).protection;
    }
    if (by != world_->player()) amount *= mercy();
    const Vec3 d = from - playerEye();
    hurtYaw_ = std::remainder(std::atan2(d.y, d.x) - yaw_, 2 * kPi);
    const Entity* self = world_->get(world_->player());
    const float before = self && self->actor ? self->actor->health : 0;
    world_->damage(world_->player(), amount * options_.damageToPlayer, by);
    if (self && self->actor && self->actor->health < before) sinceHurt_ = 0, hurts_.push_back({amount * options_.damageToPlayer, hurtYaw_, how});
}

// Some of it comes from the level itself: fire, falling, things that move.
void Game::feelHit(const Event& e) {
    const Entity* self = world_->get(e.entity);
    const float all = self && self->actor ? std::max(1.0f, self->actor->maxHealth) : 100;
    const auto known = std::find_if(hurts_.begin(), hurts_.end(), [&](const Hurt& h) { return h.amount == e.value; });
    if (known != hurts_.end()) {
        senses_.struck(e.value / all, known->yaw, known->how);
        hurts_.erase(known);
    } else {
        const Entity* by = world_->get(e.other);
        senses_.struck(e.value / all, Senses::kNowhere, by ? by->fields.text("damageDecl") : std::string());
    }
}

void Game::stepSenses() {
    const Entity* self = world_->get(world_->player());
    if (!self || !self->actor) return;
    Senses::State s;
    s.health = self->actor->health / std::max(1.0f, self->actor->maxHealth), s.alive = playerAlive(), s.down = rising_;
    s.shown = !director_ && !film_.running;
    const uint64_t who = uint64_t(world_->player());
    senses_.step(kStep, s, {[&](const std::string& name, float db) {
        SoundCue c;
        c.sound = name, c.owner = who, c.volumeDb = db;
        sound(std::move(c));
    }, [&](int key, const std::string& name, float db) { hum(kSensesHum + uint64_t(key), name, playerEye(), db, 0); }});
}

void Game::noise(Vec3 at, float radius, const Bandit* by) {
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (b.get() == by || !e || !e->present() || b->dead()) continue;
        const float distance = length(b->eye() - at);
        if (distance > radius) continue;
        // Walls muffle it.
        if (distance > radius * 0.45f && !solids_->sees(b->eye(), at)) continue;
        b->hear(*this, by ? motion_.feet : at - Vec3{0, 0, eyeHeight_});
    }
}

void Game::clearFlying() {
    for (const Projectile& p : flying_) silence(p.soundOwner());
    flying_.clear(), trails_.clear();
}

// Levels shut gates behind the player for good. If he falls in the fight that follows, the last quiet place is on the
// wrong side of one. Then the first place he was at since then that is not shut off takes its part.
void Game::unlockSafePlace() {
    if (assets_.nav.empty() || lately_.empty()) return;
    const float r = assets_.nav.agentRadius() + 1;
    // Fire and laser gates are nothing solid.
    std::vector<Aabb> live;
    for (const EntityId id : world_->ofClass("idTrigger_Hurt"))
        if (const Entity& e = *world_->get(id); burns(e)) live.push_back(e.clipBounds);
    const auto inFire = [&](Vec3 at) {
        const Aabb who{at - Vec3{r, r, 0}, at + Vec3{r, r, kStandHeight}};  // a search lets him out on any side, too
        return std::any_of(live.begin(), live.end(), [&](const Aabb& b) { return b.overlaps(who); });
    };
    // Whoever fell in the fire itself was somewhere else before.
    size_t end = lately_.size();
    while (end > 0 && inFire(lately_[end - 1].feet)) --end;
    if (end == 0) return;
    const size_t count = end--;
    NavOptions open;
    open.maxDrop = 320;
    NavScratch scratch;
    NavPath path;
    // He may have fallen on a slope or a thing that the paths know nothing of; a moment earlier he was on their floor.
    // Where they know of no way at all they cannot tell.
    Vec3 from = safePlace_;
    const auto known = [&](Vec3 start) {
        from = start;
        size_t at = count - 1;
        for (int tries = 0; !assets_.nav.findPath(from, lately_[at].feet, open, scratch, path) || !path.complete; --at)
            if (at == 0 || ++tries >= kBeforeHeFell) return false;
        end = at;
        return true;
    };
    // The quiet place, too, may be one that they do not reach, such as a dip. Then the one before it tells, or else where he was right after it.
    bool any = known(safePlace_);
    for (size_t n = earlier_.size(); n > 0 && !any; --n) any = known(earlier_[n - 1].at);
    // Where they know nothing of the quiet place itself, as inside the first Ark, it is another that they are asked about, or none.
    // That says nothing with a door beside it that has shut for good.
    const Locks locks = locksAndArk();
    constexpr float kDoorNear = 600;
    const bool unknown = !assets_.nav.findPath(safePlace_, safePlace_, open, scratch, path) || !path.complete;
    const bool shutBeside = unknown && std::any_of(locks.shut.begin(), locks.shut.end(), [&](const FloorWay::Shut& door) { return door.forGood && lengthSq(door.box.center() - safePlace_) < kDoorNear * kDoorNear; });
    if (!any && (lately_.size() >= kLately || !known(lately_.front().feet)) && !shutBeside) return;
    const Vec3 last = lately_[end].feet;
    NavOptions now = open;
    // Not what he leaned against as he fell: a search does not end inside of anything.
    std::vector<Aabb> boxes, solid = solids_->obstacles(Mover::Player);
    // Doors are not among them, as most open for whoever comes; these do not.
    for (const FloorWay::Shut& door : locks.shut) solid.push_back(door.box);
    for (const auto& door : locks.keys) solid.push_back(door.first);
    std::vector<Aabb> leaned;
    for (const Aabb& b : solid) {
        const bool off = last.x < b.min.x - r || last.x > b.max.x + r || last.y < b.min.y - r || last.y > b.max.y + r || last.z < b.min.z - 100 || last.z > b.max.z + r;
        (off ? boxes : leaned).push_back(b);
    }
    boxes.insert(boxes.end(), live.begin(), live.end());
    now.obstacles = boxes.data(), now.obstacleCount = boxes.size();
    const Capsule body{kRadius, kStandHeight};
    const auto leads = [&](Vec3 from) {
        if (inFire(from)) return false;
        if (!assets_.nav.findPath(from, last, now, scratch, path) || !path.complete) return false;
        // One that stands askew has a wide box, and he may have fallen in that and yet beyond it.
        for (size_t i = 1; i < path.points.size() && !leaned.empty(); ++i) {
            const Vec3 a = path.points[i - 1].position + Vec3{0, 0, 40}, b = path.points[i].position + Vec3{0, 0, 40};
            TraceHit hit;
            EntityId what = kNoEntity;
            if (!solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit, &what) || what == kNoEntity) continue;
            const Aabb box = solids_->boxOf(what);
            if (std::any_of(leaned.begin(), leaned.end(), [&](const Aabb& l) { return box.valid() && l.overlaps(box) && l.overlaps({hit.position, hit.position}); }) && box.max.z > hit.position.z + 20) return false;
        }
        // A search lets one out of the box that one is in, on any side. But who stands at a gate may not be through.
        for (size_t i = 0; i < now.obstacleCount; ++i) {
            const Aabb& b = now.obstacles[i];
            if (from.x < b.min.x - r || from.x > b.max.x + r || from.y < b.min.y - r || from.y > b.max.y + r) continue;
            Contact c;
            if (LevelSolids::Query(*solids_, Mover::Player, world_->player()).deepest(body, from, 3, c)) return false;
            Vec3 at = from + Vec3{0, 0, 40};
            float gone = 0;
            for (const NavPoint& p : path.points) {
                const Vec3 to = p.position + Vec3{0, 0, 40};
                TraceHit hit;
                EntityId what = kNoEntity;
                if (solids_->trace(at, to, kContentsSolid | kContentsPlayerClip, hit, &what) && what != kNoEntity) return false;
                gone += length(to - at), at = to;
                if (gone > 200) break;
            }
            break;
        }
        return true;
    };
    // Paths that do not go on to where he fell say nothing about the rest of the way. His own steps do: what stands across
    // them now has shut behind him.
    size_t past = 0;
    for (size_t i = end + 1; i < count; ++i) {
        const Vec3 up{0, 0, 40}, a = lately_[i - 1].feet + up, b = lately_[i].feet + up;
        for (const Aabb& box : solid) {
            // What he may have climbed over or onto has shut nothing.
            if (box.max.z < std::max(a.z, b.z) + 60 || box.min.z > std::min(a.z, b.z)) continue;
            const Aabb wide{box.min - Vec3{2, 2, 2}, box.max + Vec3{2, 2, 2}};
            float in = 0, out = 1;
            for (int k = 0; k < 3; ++k) {
                const float from1 = (&a.x)[k], way = (&b.x)[k] - from1, low = (&wide.min.x)[k], high = (&wide.max.x)[k];
                if (std::fabs(way) < 0.01f) {
                    if (from1 < low || from1 > high) out = -1;
                    continue;
                }
                const float t = (low - from1) / way, u = (high - from1) / way;
                in = std::max(in, std::min(t, u)), out = std::min(out, std::max(t, u));
            }
            TraceHit hit;
            EntityId what = kNoEntity;
            // From side to side of it, not only into it.
            if (in < out && in > 0 && out < 1 && solids_->trace(a + (b - a) * in, a + (b - a) * out, kContentsSolid | kContentsPlayerClip, hit, &what) && what != kNoEntity) past = i;
        }
    }
    if (past == 0 && !(shutBeside && lengthSq(from - safePlace_) > 1) && leads(from)) return;
    // Once past the gate he stayed there: few searches find the first place, which counts in a large level.
    size_t shut = 0;
    if (past > 0) shut = end = past;
    while (shut < end) {
        const size_t middle = (shut + end) / 2;
        if (leads(lately_[middle].feet)) end = middle;
        else shut = middle + 1;
    }
    for (; end < count; ++end) {
        const Step& s = lately_[end];
        if (inFire(s.feet)) continue;
        Contact c;
        if (LevelSolids::Query(*solids_, Mover::Player, world_->player()).deepest(body, s.feet, 3, c)) continue;
        safePlace_ = s.feet, safeYaw_ = s.yaw, safeOn_ = kNoEntity;
        log("the way back is shut");
        return;
    }
}

// What takes this along in the end: the lift, for its gate or its lever.
EntityId Game::carrierOf(EntityId part) const {
    for (int n = 0; n < 8; ++n) {
        const Entity* const e = world_->get(part);
        if (!e || !world_->get(e->bindParent)) break;
        part = e->bindParent;
    }
    return part;
}

void Game::watchLift(bool taken) {
    constexpr float kRests = 1, kStepsOff = 400, kLevel = 60;
    OffLift& o = offLift_;
    if (taken) return void(o = {safeOn_, motion_.feet, {}, yaw_, 0, false});
    const Entity* const lift = world_->get(o.lift);
    if (!lift || o.off || !motion_.grounded || !playerAlive() || driving() || seat_ || !ride_.empty()) return;
    if (const Entity* const on = world_->get(solids_->under(tuning_.capsule, motion_.feet))) {
        if (on->id == o.lift && (o.rests += kStep) >= kRests) o.at = motion_.feet, o.stop = lift->origin;
    } else if (std::hypot(motion_.feet.x - o.at.x, motion_.feet.y - o.at.y) > kStepsOff || std::fabs(motion_.feet.z - o.at.z) > kLevel) {
        o = {};  // fallen, or taken away
    } else if (!atAnEdge() && wayFits()(motion_.feet)) {
        o.at = motion_.feet, o.stop = lift->origin, o.yaw = yaw_, o.off = true;
    }
}

// He would wake up down on it, and up there is where his way goes on.
void Game::leaveLostLift() {
    constexpr float kLost = 200, kBeside = 400, kLevel = 60;
    const OffLift o = offLift_;
    const Entity* const lift = world_->get(o.lift);
    if (!lift || safeOn_ != o.lift || (!o.off && o.rests < 1) || lift->origin.z > o.stop.z - kLost) return;
    Vec3 to = o.at;
    if (!o.off) {
        const NavHit floor = assets_.nav.empty() ? NavHit() : assets_.nav.nearest(o.at, kBeside);
        if (!floor || std::fabs(floor.position.z - o.at.z) > kLevel) return;
        to = floor.position + Vec3{0, 0, 1};
    }
    TraceHit hit;
    Contact c;
    if (!solids_->trace(to + Vec3{0, 0, 30}, to - Vec3{0, 0, kFloorBelow}, kContentsSolid | kContentsPlayerClip, hit) || !wayFits()(to)) return;
    if (LevelSolids::Query(*solids_, Mover::Player, world_->player(), true, false).deepest({kRadius, kStandHeight}, to, 3, c)) return;
    safePlace_ = to, safeYaw_ = o.yaw, safeOn_ = kNoEntity, deadlyPlace_ = 0, offLift_ = {};
    log("the lift has gone down since: back where it had brought him");
}

// In the middle of its floor, or as near to that as there is room. False if there is none.
bool Game::wakeOn(EntityId lift) {
    const Entity* const e = world_->get(lift);
    const Aabb box = e && e->present() ? solids_->boxOf(lift) : Aabb();
    if (!box.valid()) return false;
    const LevelSolids::Query solid(*solids_, Mover::Player, world_->player(), true, false);
    const Vec3 middle = box.center();
    const Capsule body{kRadius, kStandHeight};
    float least = 1e30f;
    Vec3 best;
    const int nx = std::min(24, int(box.extent().x / 16)), ny = std::min(24, int(box.extent().y / 16));
    for (int i = -nx; i <= nx; ++i)
        for (int j = -ny; j <= ny; ++j) {
            const Vec3 at{middle.x + float(i) * 16, middle.y + float(j) * 16, e->origin.z};
            const float off = std::hypot(at.x - middle.x, at.y - middle.y);
            TraceHit hit;
            EntityId on = kNoEntity;
            Contact c;
            if (off >= least || !solids_->trace(at + Vec3{0, 0, 90}, at - Vec3{0, 0, 40}, kContentsSolid | kContentsPlayerClip, hit, &on) || hit.normal.z < 0.7f || carrierOf(on) != lift) continue;
            const Vec3 feet = hit.position + Vec3{0, 0, 1};
            if (!solid.deepest(body, feet, 1, c)) least = off, best = feet;
        }
    if (least > 1e29f) return false;
    safePlace_ = best, safeYaw_ = yaw_, safeOn_ = lift, safeLocal_ = e->axis.toLocal(best - e->origin);
    log("back on " + e->name);
    return true;
}

// Rather to where he was before, than to a start of the level: that may be far back, behind a lift that has gone since.
void Game::leaveDeadlyPlace(bool astray) {
    deadlyPlace_ = 0;
    const Vec3 bad = safePlace_;
    // Nor to before a door that has locked behind him since: he would never get here again.
    std::vector<Aabb> locked;
    for (const FloorWay::Shut& door : earlier_.empty() || assets_.nav.empty() ? std::vector<FloorWay::Shut>() : locksOnTheWay().shut) locked.push_back(door.box);
    NavScratch search;
    const auto lockedOut = [&](Vec3 from) {
        NavOptions how;
        how.maxDrop = 320, how.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
        NavPath path;
        if (locked.empty() || !assets_.nav.findPath(from, bad, how, search, path) || !path.complete) return false;  // nothing is known about it
        how.obstacles = locked.data(), how.obstacleCount = locked.size();
        return !assets_.nav.findPath(from, bad, how, search, path) || !path.complete;
    };
    const auto goTo = [&](const SafePlace& p) { safePlace_ = p.at, safeYaw_ = p.yaw, safeOn_ = p.on, safeLocal_ = p.local, log("nowhere to stand there"); };
    std::optional<SafePlace> before;
    while (!earlier_.empty()) {
        const SafePlace p = earlier_.back();
        earlier_.pop_back();
        if (lengthSq(p.at - bad) < kEarlier * kEarlier) continue;
        if (!lockedOut(p.at)) return goTo(p);
        if (!before) before = p;
    }
    if (before) {
        // Where he dies without a step of his own even that is better.
        if (astray) return goTo(*before);
        return log("stays where it is deadly: all before it is locked");
    }
    const Entity* start = nullptr;
    for (const Entity& e : world_->entities())
        if (e.present() && e.className == "idPlayerStart" && lengthSq(e.origin - bad) > 50 * 50 && (!start || lengthSq(e.origin - bad) < lengthSq(start->origin - bad))) start = &e;
    // Nor to a start that nothing leads on from any more, if he went into the danger by himself and can leave it alone.
    if (start && !astray && !assets_.nav.empty()) {
        const std::vector<Aabb> boxes = solids_->obstacles(Mover::Player);
        NavOptions now;
        now.maxDrop = 320, now.obstacles = boxes.data(), now.obstacleCount = boxes.size();
        NavScratch scratch;
        NavPath path;
        if (!assets_.nav.findPath(start->origin, bad, now, scratch, path) || !path.complete) return log("stays where it is deadly: nothing leads here from the start");
    }
    if (start) safePlace_ = start->origin, safeYaw_ = std::atan2(start->axis.x.y, start->axis.x.x), safeOn_ = kNoEntity, log("nowhere to stand there");
}

// His way leads right through what kills him, and there is no other: the lift over that shaft has gone for good, say. Any
// save made down there would be lost.
bool Game::wakeBeyond() {
    constexpr float kAround = 40, kFloor = 60;
    const Entity* const by = world_->get(abyssBy_);
    if (!by || !by->present() || by->className != "idTrigger_Hurt" || !by->clipBounds.valid() || !assets_.roads.empty() || !guide_.known()) return false;
    Aabb box = by->clipBounds;
    box.min -= Vec3{kAround, kAround, kStandHeight}, box.max += Vec3{kAround, kAround, kAround};
    const std::vector<Vec3>& way = guide_.line();
    const Fits fits = wayFits();
    bool through = false;
    for (size_t i = 0; i < way.size(); ++i) {
        const Vec3 p = way[i];
        const bool in = p.x > box.min.x && p.x < box.max.x && p.y > box.min.y && p.y < box.max.y && p.z > box.min.z && p.z < box.max.z;
        const bool crosses = i > 0 && comesBy({way[i - 1], p}, box.center(), std::min(box.extent().x, box.extent().y) / 2);
        if (in || crosses) through = true;
        float z = p.z;
        if (!through || in || !treadAt(p, z) || std::fabs(z - p.z) > kFloor) continue;
        const Vec3 at{p.x, p.y, z + 1};
        if (world_->get(solids_->under(tuning_.capsule, at)) || !fits(at)) continue;
        // Not where he gets to without it: that is before it still.
        NavScratch scratch;
        NavPath path;
        if (!assets_.nav.empty() && assets_.nav.findPath(safePlace_, at, NavOptions(), scratch, path) && path.complete) {
            std::vector<Vec3> walk{safePlace_};
            for (const auto& q : path.points) walk.push_back(q.position);
            if (!comesBy(walk, box.center(), std::max(box.extent().x, box.extent().y))) continue;
        }
        const Vec3 d = way[std::min(i + 1, way.size() - 1)] - p;
        safePlace_ = at, safeYaw_ = lengthSq(d) > 1 ? std::atan2(d.y, d.x) : yaw_, safeOn_ = kNoEntity;
        return log("no other way than through " + by->name + ": back behind it"), true;
    }
    return false;
}

// Whoever climbs about by an abyss and falls again and again is off the road. That is where his vehicle can get him on.
bool Game::wakeByCar() {
    constexpr float kFar = 6000, kBeside = 130, kLevel = 60;
    if (!car_ || driving() || assets_.roads.empty() || onFootHere() || !car_->started) return false;
    if (!car_->kind->key.empty() && inventory_.count(car_->kind->key) == 0) return false;
    if (length(car_->vehicle.position() - motion_.feet) > kFar || carInPit()) return false;
    readyCar(true);
    const Vec3 at = car_->vehicle.position();
    const float yaw = std::atan2(car_->vehicle.forward().y, car_->vehicle.forward().x);
    const Fits fits = wayFits();
    for (const float turn : {90.0f, -90.0f, 135.0f, -135.0f, 180.0f, 45.0f, -45.0f, 0.0f}) {
        const float a = yaw + radians(turn);
        Vec3 p = at + Vec3{std::cos(a), std::sin(a), 0} * kBeside;
        TraceHit hit;
        if (!treadAt(p, p.z) || std::fabs(p.z - at.z) > kLevel || !fits(p) || solids_->trace(at + Vec3{0, 0, 60}, p + Vec3{0, 0, 60}, kContentsSolid | kContentsPlayerClip, hit)) continue;
        safePlace_ = p, safeYaw_ = a + kPi, safeOn_ = kNoEntity;
        return log("fell too often there: back by the vehicle"), true;
    }
    return false;
}

// Where he fell, in the middle of it all.
void Game::rise(float share, float peace) {
    Entity* self = world_->get(world_->player());
    if (playerAlive() || !self || !self->actor) return;
    self->actor->dead = false;
    self->actor->health = std::max(1.0f, self->actor->maxHealth * clampf(share, 0, 1));
    rising(false, 1), helpedUp_ = true;
    phase_ = complete_ ? Phase::Complete : Phase::Playing;
    deadFor_ = 0, hurt_ = 0, sinceHurt_ = 0, healing_ = 0, fade_ = 0, deadlyPlace_ = 0;
    sparedFor_ = std::max(sparedFor_, peace);
    handsAlias_.clear();
}

void Game::respawn() {
    Entity* self = world_->get(world_->player());
    self->actor->dead = false, helpedUp_ = false;
    self->actor->health = self->actor->maxHealth;
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        Entity* e = world_->get(b->entity());
        if (!e || b->dead() || !e->present()) continue;
        // The first time all begin anew, except the great ones: whoever comes back with a last clip or two could never bring
        // them down in one go. And who falls again in the same fight should not have done all of it for nothing.
        const float whole = float(e->fields.number("health", double(e->actor->maxHealth)));
        if (sinceBack_ >= kSoonAgain && whole < kGreat) e->actor->health = whole;
        if (e->bindParent == kNoEntity) b->moveHome(*this);
        b->calm(*this);
        if (e->bindParent == kNoEntity) world_->setTransform(b->entity(), b->feet(), Axis::fromAngles(0, 0, 0));
    }
    if (driving()) {
        phase_ = Phase::Playing;
        deadFor_ = 0, hurt_ = 0, sinceHurt_ = 1e9f, healing_ = 0, fade_ = 1, senses_.clear();
        // Not in front of the same guns again.
        car_->vehicle.goBack(kBackOnRoad);
        readyCar(true);
        car_->vehicle.takeEvents();
        car_->camera.reset(car_->vehicle), car_->trail.clear();
        motion_ = CharacterMotion();
        motion_.feet = before_ = car_->vehicle.position(), motion_.grounded = true;
        yaw_ = car_->camera.view().yaw;
        clearFlying();
        log("respawn");
        return;
    }
    leaveLostLift();
    // Whoever came back only to die there again, and by nobody's hand, would do so for ever. A careless step beside an abyss is no reason yet.
    if (deadlyPlace_ >= kDeadly) leaveDeadlyPlace(!stirred_);
    // Nor where the floor was only there for a while, as over the shaft of a lift.
    const auto floorThere = [&] {
        const Entity* const on = world_->get(safeOn_);
        const Vec3 at = on && on->present() ? on->origin + on->axis.toWorld(safeLocal_) : safePlace_;
        TraceHit hit;
        return solids_->trace(at + Vec3{0, 0, 30}, at - Vec3{0, 0, kFloorBelow}, kContentsSolid | kContentsPlayerClip, hit);
    };
    // Nor where a lift or the like has come to rest since.
    const auto filled = [&] {
        const Entity* const on = world_->get(safeOn_);
        return !(on && on->present()) && solids_->filledBy(Mover::Player, {tuning_.capsule.radius, kStandHeight}, safePlace_) != kNoEntity;
    };
    if (abyss_ >= kAbyss && wakeByCar()) abyss_ = sameAbyss_ = 0;
    if (!floorThere()) wakeOn(carrierOf(safeOn_));
    // The lift went without him, its lever with it, and he fell down its shaft: from up there he would do so for ever.
    for (const World::Passage& p : world_->passages()) {
        const EntityId lift = carrierOf(p.lever);
        const Aabb box = lift == kNoEntity || lift == p.lever ? Aabb() : solids_->boxOf(lift);
        const Vec3 f = motion_.feet;
        if (!box.valid() || p.down || f.x < box.min.x || f.x > box.max.x || f.y < box.min.y || f.y > box.max.y || f.z < box.min.z - kUnderLift || f.z > box.max.z + 20) continue;
        if (safeOn_ == kNoEntity && safePlace_.z > box.max.z + kDeep && wakeOn(lift)) break;
    }
    for (size_t n = earlier_.size() + 1; n > 0 && (!floorThere() || filled()); --n) leaveDeadlyPlace();
    leaveGuardedPlace();
    if (const Entity* on = world_->get(safeOn_); on && on->present()) {
        safePlace_ = on->origin + on->axis.toWorld(safeLocal_);
        // Not below its floor, from where it may be the only way up.
        TraceHit floor;
        EntityId what = kNoEntity;
        if (solids_->trace(safePlace_ + Vec3{0, 0, 120}, safePlace_ + Vec3{0, 0, 2}, kContentsSolid, floor, &what) && what == on->id && floor.normal.z > 0.7f) safePlace_.z = floor.position.z + 1;
    }
    if (sameAbyss_ >= kNoOtherWay && wakeBeyond()) abyss_ = sameAbyss_ = 0;  // that nothing leads there from here is the reason for it
    else unlockSafePlace();
    lately_.clear(), staysShut_.forget();
    placePlayer(safePlace_, safeYaw_);
    // Whoever comes back into the same fight can first get away or take cover, the longer the more often it went wrong.
    fallen_ = sinceBack_ < kSoonAgain ? std::min(fallen_ + 1, 3) : 1;
    sparedFor_ = kPeace * float(fallen_), sinceBack_ = 0, stirred_ = false;
    // The place may have been reached crouching.
    Contact c;
    tuning_.capsule.height = kStandHeight;
    crouching_ = LevelSolids::Query(*solids_, Mover::Player, world_->player()).deepest(tuning_.capsule, safePlace_, 3, c);
    if (crouching_) tuning_.capsule.height = kCrouchHeight;
    eyeHeight_ = eyeBefore_ = crouching_ ? crouchEye_ : standEye_;
    phase_ = complete_ ? Phase::Complete : Phase::Playing;
    deadFor_ = 0, hurt_ = 0, sinceHurt_ = 1e9f, healing_ = 0, fade_ = 1, senses_.clear();
    restock();
    keepCount();
    clearFlying();
    handsAlias_.clear();
    fetchCar();
    log("respawn at " + std::to_string(int(safePlace_.x)) + " " + std::to_string(int(safePlace_.y)) + " " + std::to_string(int(safePlace_.z)));
}

// ---- Sides.

bool Game::joins(const Entity& e) {
    if (!isFighter(e) || !e.actor || e.actor->kind != ActorKind::Ai || isFriendly(e)) return false;
    if (hostile(e.id, world_->player())) return true;
    // The others only if they are armed, and there is somebody for them to fight.
    for (const Field* item : e.fields.list("startingInventory"))
        if (isWeapon(item->text("inventoryDecl"))) return true;
    return false;
}

void Game::mix() {
    mixed_ = false;
    for (size_t i = 0; i < bandits_.size() && !mixed_; ++i)
        for (size_t k = 0; k < bandits_.size() && !mixed_; ++k)
            if (i != k && !bandits_[i]->dead() && !bandits_[k]->dead()) mixed_ = hostile(bandits_[i]->entity(), bandits_[k]->entity());
}

// ---- What the level reports.

void Game::listPickup(const Entity& e) {
    if ((e.className == "idProp_Moveable" || e.className == "idProp_Flower" || e.className == "idProp_Breakable") && !e.fields.text("inventoryDecl").empty())
        pickups_.push_back({e.id, e.fields.text("inventoryDecl"), std::max(1, int(e.fields.number("inventoryCount", 1)))});
    // One out of a few things. Which one goes by its number, so that it is the same after loading.
    if (e.className == "idProp_Loot")
        if (const std::vector<std::string> pool = e.fields.names("randomLootPool"); !pool.empty())
            pickups_.push_back({e.id, pool[std::minstd_rand(uint32_t(e.id) * 7919u + 1)() / 97 % pool.size()], 1});
}

// Things that spawners make are not among the objects of the scene, but their models are.
void Game::showSpawned(const Entity& e) {
    if (e.def.compare(0, 15, "generated/maps/") != 0 || e.actor) return;
    const auto it = assets_.props.find(lowerName(e.fields.text("renderModelInfo.model")));
    if (it == assets_.props.end() || it->second == kNone) return;
    if (std::any_of(objects_.begin(), objects_.end(), [&](const auto& o) { return o.first == e.id; })) return;
    objects_.push_back({e.id, {it->second, {1, 1, 1}, {1, 1, 1, 1}, false}}), objects_.back().second.ownLamps = hasOwnLamps(e);
}

void Game::handle(const Event& e) {
    const Entity* self = world_->get(e.entity);
    if (options_.trace && e.type != Event::Type::SoundStart && e.type != Event::Type::SoundStop) {
        const Entity* other = world_->get(e.other);
        std::string line = eventName(e.type);
        for (const std::string& s : {self ? self->name : "", other ? "by " + other->name : "", e.text, e.text2})
            if (!s.empty()) line += " " + s;
        log(line);
    }
    sides_->event(*world_, e);
    if (e.type == Event::Type::Signal && e.text == "swapFaction") mix();
    if (e.type == Event::Type::Signal && self && e.text == "aiEvent") {
        for (const std::unique_ptr<Bandit>& b : bandits_)
            if (const Entity* o = world_->get(b->entity()); o && o->present() && !b->dead() && length(b->feet() - self->origin) < e.value) b->hear(*this, self->origin);
    }
    if (e.type == Event::Type::Signal && e.text == "groupMessage" && !e.text2.empty()) {
        for (const std::unique_ptr<Bandit>& b : bandits_)
            if (const Entity* o = world_->get(b->entity()); o && o->present() && !b->dead() && !b->friendly() && o->actor && o->actor->group == e.text2) b->hear(*this, motion_.feet);
    }
    const auto it = banditOf_.find(e.entity);
    Bandit* bandit = it == banditOf_.end() ? nullptr : it->second;
    switch (e.type) {
    case Event::Type::Spawned:
        if (self) showSpawned(*self), listPickup(*self);
        [[fallthrough]];
    case Event::Type::Shown:
        if (self && self->present() && isFighter(*self) && self->actor && !self->actor->dead && (bandit || joins(*self))) {
            // Most bandits are only there once the mission shows them.
            if (!bandit) {
                bandits_.push_back(std::make_unique<Bandit>(*this, *self));
                bandit = banditOf_[e.entity] = bandits_.back().get();
            }
            mix();
            bandit->show(*this);
        }
        break;
    case Event::Type::Teleported:
        if (car_ && !car_->driven && e.entity == car_->entity && self) car_->vehicle.place(self->origin, std::atan2(self->axis.x.y, self->axis.x.x));
        if (e.entity == world_->player() && self) {
            if (driving()) car_->driven = false;
            placePlayer(self->origin, std::atan2(self->axis.x.y, self->axis.x.x));
            checkpoint();
        }
        break;
    case Event::Type::Damaged:
        if (e.entity == world_->player()) {
            hurt_ = 1;
            sinceHurt_ = 0;
            feelHit(e);
        } else if (Bandit* const b = banditAt(e.entity)) {
            b->resent(*this, e.other);
        }
        break;
    case Event::Type::Died:
        if (e.entity == world_->player()) {
            phase_ = Phase::Dead;
            deadFor_ = 0, felledBy_ = e.other;
            inRow_ = driving() ? 0 : inRow_ && length(motion_.feet - fellAt_) < kSamePlace ? inRow_ + 1 : 1, fellAt_ = motion_.feet;
            // An abyss may have a floor.
            const bool fell = belowTheLevel() || world_->tick() - landed_ <= 1;
            if (const Entity* by = world_->get(e.other); sinceBack_ < kDeadlyWithin && (by ? !by->actor : fell)) deadlyPlace_ += stirred_ ? 1 : kDeadly;
            else deadlyPlace_ = 0;
            const Entity* const felled = world_->get(e.other);
            abyss_ = driving() || (felled ? felled->actor.has_value() : !fell) ? 0 : inRow_ > 1 ? abyss_ + 1 : 1;
            sameAbyss_ = !abyss_ || !felled ? 0 : felled->id == abyssBy_ ? sameAbyss_ + 1 : 1, abyssBy_ = e.other;
            ride_.clear();
            sound("player_death", playerEye(), uint64_t(e.entity));
        } else if (bandit) {
            bandit->die(*this, playerEye());
            if (e.other == world_->player()) ++kills_, killMark_ = true, hitMark_ = 1;
            // Someone who saw it says so.
            bool told = false;
            for (const std::unique_ptr<Bandit>& b : bandits_) {
                const Entity* other = world_->get(b->entity());
                if (b.get() == bandit || !other || !other->present() || !b->fighting() || length(b->feet() - bandit->feet()) > 900) continue;
                b->lost(*bandit);
                if (!told) told = true, b->comment(*this, "misc.memberKilled", 0.5f);
            }
        }
        break;
    case Event::Type::JobChanged:
        if (options_.story) {
            // What to tell comes from the story; see tellNews.
            saveWish_ = true;
            break;
        }
        if (JobState(int(e.value)) == JobState::ReadyToTurnIn || JobState(int(e.value)) == JobState::Completed) {
            // Others change along with it that the player never hears of.
            if (e.text != mission_) break;
            complete_ = true;
            if (phase_ == Phase::Playing) phase_ = Phase::Complete;
            message("Job complete", assets_.strings.get(jobs_->jobName(e.text)), 12);
            sound("ui/event/job_readytoturnin", playerEye());
        } else if (JobState(int(e.value)) == JobState::Accepted && mission_.empty()) {
            mission_ = e.text;
            message(assets_.strings.get(jobs_->jobName(e.text)), assets_.strings.get(jobs_->jobSummary(e.text)), 8);
        }
        break;
    case Event::Type::NoteGiven:
        objective_ = assets_.strings.get(world_->jobs().noteText(e.text));
        if (ticks_ > 0) sound("ui/event/job_updated", playerEye());
        // Something was achieved, which is worth coming back to even in the middle of a fight.
        if (ticks_ > 0 && !film_.running && motion_.grounded && playerAlive() && !driving()) checkpoint();
        break;
    case Event::Type::NoteRemoved:
        if (world_->jobs().notes().empty()) objective_.clear();
        break;
    case Event::Type::JobReward:
    case Event::Type::ItemGiven: {
        if (options_.story) break;  // which has given them already
        const std::string& item = e.type == Event::Type::JobReward ? e.text2 : e.text;
        if (isItem(item)) take(std::vector<LootItem>{{item, std::max(1, int(e.value))}});
        break;
    }
    case Event::Type::SoundStart:
        // Ambience plays by itself; what the mission switches is passed on.
        if (self && (self->fields.boolean("waitForTrigger") || silenced_.erase(e.entity)))
            sounds_.push_back({SoundCue::Kind::EmitterStart, self->name, self->origin, true, 0, {}, false});
        break;
    case Event::Type::SoundStop:
        if (self) {
            silenced_.insert(e.entity);
            sounds_.push_back({SoundCue::Kind::EmitterStop, self->name, self->origin, true, 0, {}, false});
        }
        break;
    case Event::Type::MoveStarted:
        // The level shuts a door that the player cannot open again: whoever is behind it by now must not wake up before it.
        if (const DoorLogic* d = self ? dynamic_cast<const DoorLogic*>(self->logic.get()) : nullptr; d && d->state() == DoorLogic::State::Closing && !d->usable() && playerAlive() && lengthSq(self->origin - motion_.feet) < kShutNear * kShutNear) shutBehind_ = true;
        break;
    case Event::Type::MoveDone:
        if (self && !dynamic_cast<const DoorLogic*>(self->logic.get()) && playerAlive() && lengthSq(self->origin - motion_.feet) < kShutNear * kShutNear && cutsOff(*self)) shutBehind_ = true;
        break;
    case Event::Type::DoorSound:
        // Of a way out, what turns on and on there would still be heard if the journey comes to nothing.
        if (!self) break;
        sound(e.text, self->origin, self->className.find("Leveltransition") != std::string::npos ? 0 : uint64_t(e.entity));
        if (!e.text.empty()) sounds_.back().lasts = true;
        break;
    case Event::Type::ScriptCall:
        // The level's script changes the music with these, where we have a logic of our own for it.
        if (!scriptMusic_ && e.text.compare(0, 12, "music_level_") == 0 && e.text.size() == 13 && e.text[12] >= '0' && e.text[12] <= '3') {
            const std::string& name = assets_.levelMusic[size_t(e.text[12] - '0')];
            if (name == music_ || (name.empty() && e.text[12] != '0')) break;
            if (!name.empty()) music(name, true);
            else if (music_.find("/level_") != std::string::npos) music_.clear(), hush(kMusic);
        }
        break;
    case Event::Type::ScriptTrigger: {
        const auto flight = assets_.flights.find(e.text);
        const Entity* path = flight == assets_.flights.end() ? nullptr : world_->find(flight->second.path);
        if (!self || !path) break;
        std::vector<Vec3> points;
        for (const Field* p : path->fields.list("controlPoints"))
            points.push_back({float(p->number("x")), float(p->number("y")), float(p->number("z"))});
        if (points.size() < 2) break;
        Travel t;
        t.script = e.text;
        t.entity = e.entity, t.flight = flight->second, t.curve = Curve(points);
        t.offset = self->origin - points[0], t.axis = self->axis;
        const Vec3 d = t.curve.direction(0);
        t.yaw = std::atan2(d.y, d.x);
        travels_.erase(std::remove_if(travels_.begin(), travels_.end(), [&](const Travel& o) { return o.entity == e.entity; }), travels_.end());
        travels_.push_back(std::move(t));
        break;
    }
    case Event::Type::Signal: signal(e); break;
    case Event::Type::CinematicStarted: startFilm(e.entity, e.text); break;
    case Event::Type::ZiplineUsed:
        if (e.other == world_->player() && self && ride_.empty()) {
            // Along the cable that is drawn. One lets go some way before the end, which may well hang beyond the edge.
            const Zipline line = readZipline(self->fields, [&](const std::string& name) -> const Entity* { return world_->find(name); });
            ride_ = line.ride(standEye_);
            if (ride_.empty()) break;
            letGo(line);
            rideOn_ = e.entity;
            rideSpeed_ = kSlowestRide;
            rideHeard_ = uint64_t(rideOn_) | kLineSound;
            sound(self->fields.text("ziplineSounds.sndAttach"), playerEye());
            // It may go on and on.
            sound(self->fields.text("ziplineSounds.sndStart"), playerEye(), rideHeard_);
        }
        break;
    default: break;
    }
}

// One lets go some way before the end of a zipline, which may well hang beyond the edge; but not right before a railing
// if there is floor behind it.
void Game::letGo(Zipline line) {
    constexpr float kBetween = 15, kDrop = 300, kOnwards = 60;
    const Traces trace = [this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); };
    for (; line.endsBefore >= 0; line.endsBefore -= kBetween) {
        const std::vector<Vec3> way = line.ride(standEye_);
        if (way.size() < 2) return;
        const Vec3 d = way.back() - way[way.size() - 2], at = way.back();
        const float l = length(Vec3{d.x, d.y, 0});
        TraceHit floor;
        if (l < 1 || !trace(at + Vec3{0, 0, 40}, at - Vec3{0, 0, kDrop}, floor)) continue;
        Vec3 to = floor.position + Vec3{d.x, d.y, 0} * (kOnwards / l);
        if (!hasRoom(floor.position) || !walksTo(trace, floor.position, to, [this](Vec3 p) { return hasRoom(p); })) continue;
        ride_ = way;
        return;
    }
}

// ---- Cinematics. What they show cannot be played yet, so the picture goes black, the level runs on at high speed
// for as long as the cinematic lasts, and the things it sets off happen in their order.

void Game::startFilm(EntityId camera, const std::string& animation) {
    for (const auto& p : parts_)
        if (p->film(*this, camera, animation)) {
            log("film by " + std::string(p->name()));
            return;
        }
    const Entity* e = world_->get(camera);
    GameAssets::Film film;
    if (!e || !assets_.films || !assets_.films(e->fields.text("renderModelInfo.model"), animation, film)) film.seconds = 1;
    const bool black = film_.running;
    film_ = {};
    film_.camera = camera;
    film_.seconds = film.seconds;
    film_.triggers = std::move(film.triggers);
    film_.running = true;
    if (!black && phase_ == Phase::Playing) phase_ = Phase::Cinematic;
    motion_.velocity = {};
}

void Game::stepFilm() {
    constexpr float kFade = 0.6f, kLinger = 5;
    fade_ = std::min(1.0f, fade_ + kStep / kFade);
    const int steps = fade_ < 1 ? 1 : kFast;
    for (int i = 0; i < steps && film_.running; ++i) {
        const EntityId camera = film_.camera;
        if (!film_.over) {
            film_.at += kStep;
            while (film_.next < film_.triggers.size() && film_.triggers[film_.next].first <= film_.at) world_->activateByName(film_.triggers[film_.next++].second, world_->player());
            if (film_.at >= film_.seconds) film_.over = true, world_->finishCinematic(camera);
        } else {
            // Another one or a change of place often follows at once.
            film_.linger += kStep;
            if (film_.linger > kLinger) film_.running = false;
        }
        for (const auto& p : parts_) p->step(*this, {});
        world_->step();
        digest();
        solids_->follow(*world_);
    }
    if (!film_.running) backFromFilm();
}

// The player has the picture again.
void Game::backFromFilm() {
    if (phase_ == Phase::Cinematic) phase_ = complete_ ? Phase::Complete : Phase::Playing;
    if (!playerAlive()) return;
    for (int i = 0; i < 90 && !motion_.grounded; ++i) motion_.step(kStep, {}, 0, tuning_, LevelSolids::Query(*solids_, Mover::Player, world_->player()));
    before_ = motion_.feet;
    fallSpeed_ = 0;
    world_->setTransform(world_->player(), motion_.feet, playerAxis());
    checkpoint();
}

// ---- Sound and effects.

// Owners of sounds are entities, or numbers beyond all of them.
static EntityId speakerOf(uint64_t owner) { return owner < (1ull << 31) ? EntityId(owner) : kNoEntity; }

void Game::sound(const std::string& name, Vec3 at, uint64_t owner, const std::string& channel) {
    if (name.empty()) return;
    SoundCue c;
    c.sound = name, c.position = at, c.owner = owner, c.channel = channel;
    c.positioned = !world_ || lengthSq(at - playerEye()) > 1;
    // Who leaps, rides or is a lift takes it along.
    if (const EntityId who = speakerOf(owner); world_ && owner && who != world_->player()) c.follows = who;
    sounds_.push_back(std::move(c));
}

void Game::endSounds() {
    if (rideHeard_ && ride_.empty()) hush(std::exchange(rideHeard_, 0));
    if (chargeHeard_ && (gun_.charge() <= 0 || !playerAlive())) {
        chargeHeard_ = false;
        sounds_.push_back({SoundCue::Kind::Stop, {}, {}, false, uint64_t(world_->player()), "charge", false});
    }
}

void Game::silence(uint64_t owner) {
    SoundCue c;
    c.kind = SoundCue::Kind::StopLoops, c.owner = owner;
    sounds_.push_back(std::move(c));
}

float Game::tell(const std::string& name, Vec3 at, uint64_t owner, bool everywhere, const std::string& nameKey) {
    constexpr float kReads = 2048;  // a guess: from further away it is not to be understood
    const bool near = everywhere || lengthSq(at - playerEye()) < kReads * kReads;
    const EntityId who = speakerOf(owner);
    VoiceLine line;
    if (people_) people_->cut(who);
    const bool recorded = people_ && people_->caption(who, name, nameKey, uint32_t(world_->tick()), near ? &at : nullptr, line) && !line.sample.empty();
    if (recorded) speak(line.sample, at, owner);
    else voice(name, at, owner), line.seconds = 0;
    // Who speaks to the player from afar comes along in the car: a radio, whatever place the level gives it.
    if (everywhere) sounds_.back().task = true, sounds_.back().positioned = !driving() && !riding();
    return line.seconds;
}

void Game::voice(const std::string& name, Vec3 at, uint64_t owner) {
    if (people_) people_->cut(speakerOf(owner));
    SoundCue c;
    c.kind = SoundCue::Kind::Voice;
    c.sound = name, c.position = at, c.owner = owner, c.positioned = true;
    sounds_.push_back(std::move(c));
}

bool Game::onlyHeard(EntityId id) const {
    const Entity* e = world_->get(id);
    return e && e->className == "idSound";
}

void Game::speak(const std::string& sample, Vec3 at, uint64_t owner) {
    sounds_.push_back({SoundCue::Kind::Speech, sample, at, true, owner, {}, false});
    if (!onlyHeard(speakerOf(owner))) return;
    sounds_.back().loudspeaker = true, sounds_.back().channel = world_->get(speakerOf(owner))->name;
}

void Game::hush(uint64_t owner) { sounds_.push_back({SoundCue::Kind::Stop, {}, {}, false, owner, {}, false}); }

void Game::music(const std::string& name, bool loop) {
    music_ = loop ? name : "";  // what goes on when the player comes back
    musicUntil_ = 0;
    if (!loop && !name.empty()) hasMusic(kPlayedOnce);
    hush(kMusic);
    if (!name.empty()) sounds_.push_back({SoundCue::Kind::Play, name, {}, false, kMusic, {}, loop});
}

void Game::levelMusic(const std::string& name, bool loop) {
    scriptMusic_ = true;
    if (!loop || name != music_) music(name, loop);
}

void Game::tracer(Vec3 from, Vec3 to, Vec4 tint, float width) {
    const float l = length(to - from);
    if (l > 60) effects_.push_back({Effect::Kind::Tracer, from, to, 0, l / 9000 + 0.02f, width, tint});
}

void Game::flare(EntityId object) {
    for (auto& [id, o] : objects_)
        if (id == object) o.flared = seconds();
}

void Game::glow(Vec3 at, float size, Vec4 tint, float seconds) { effects_.push_back({Effect::Kind::Glow, at, {}, 0, seconds, size, tint}); }

void Game::puff(Vec3 at, Vec3 drift, float size, Vec4 tint, float seconds) { effects_.push_back({Effect::Kind::Puff, at, drift, 0, seconds, size, tint}); }

void Game::log(const std::string& line) {
    if (!options_.trace) return;
    char time[32];
    std::snprintf(time, sizeof time, "%8.2f  ", seconds());
    log_.push_back(time + line);
}

bool Game::telling() const { return messaging() || (people_ && !people_->subtitle().text.empty()); }

void Game::message(std::string title, std::string text, float seconds) {
    title_ = std::move(title), text_ = std::move(text);
    messageFor_ = seconds;
    // What came too soon after it comes again.
    if (gotFor_ > kGotSeen) got_.clear(), gotHint_.clear();
    gotFor_ = 0;
}

void Game::got(const std::string& item, int count, const std::string& hint) {
    if (count <= 0 || ticks_ == 0) return;
    // Some is only there for the jobs to count. A vehicle is news, whatever the data says.
    const Field* d = findItem(*assets_.decls, item);
    if (d && d->boolean("noPickupMessage") && lowerName(item).rfind("inventory/keys/", 0) != 0) return;
    const std::string name = itemName(item);
    if (name.empty()) return;
    const auto same = std::find_if(got_.begin(), got_.end(), [&](const auto& g) { return g.first == name; });
    if (same != got_.end()) same->second += count;
    else got_.emplace_back(name, count);
    if (!hint.empty()) gotHint_ = hint;
    if (gotFor_ > 0 || messageFor_ <= 0) tellGot();
}

void Game::tellGot() {
    std::string text;
    const size_t n = got_.size(), shown = n > kGotAtOnce + 1 ? kGotAtOnce : n;
    // The latest are never left out.
    for (size_t i = n - shown; i < n; ++i) text += (text.empty() ? "" : ", ") + got_[i].first + (got_[i].second > 1 ? " x" + std::to_string(got_[i].second) : "");
    if (shown < n) text += " and " + std::to_string(n - shown) + " more";
    title_.clear(), text_ = gotHint_.empty() ? text : text + ". " + gotHint_;
    messageFor_ = gotHint_.empty() ? 2 + 0.5f * float(shown) : 7;
    gotFor_ = kStep;
}

// ---- What to show.

float Game::turnScale() const { return (1 + (gun_.zoomTurn() - 1) * gun_.zoom()) * (1 + (lens_.turn - 1) * lens_.share); }

GameView Game::view() const {
    if (const GameView* v = director_ ? director_->view(ahead_) : nullptr) return *v;
    if (const GameView* v = seat_ ? seat_->seat(ahead_) : nullptr) return *v;
    GameView v;
    if (driving()) {
        const CameraView c = car_->camera.view(ahead_);
        v.eye = c.eye, v.yaw = c.yaw, v.pitch = c.pitch, v.fovY = c.fovY;
        for (const auto& p : parts_) p->camera(*this, v, ahead_);
        return v;
    }
    v.eye = lerp(before_, motion_.feet, ahead_) + Vec3{0, 0, eyeBefore_ + (eyeHeight_ - eyeBefore_) * ahead_ + motion_.stepOffset};
    v.yaw = yaw_;
    v.yaw += kickYaw_, v.pitch = clampf(pitch_ + kick_, -1.5f, 1.5f);
    const Vec2 drift = sway();
    v.yaw += drift.x, v.pitch += drift.y;
    const float hip = verticalFov(radians(kHipFov)), zoomed = gun_.zoomFov() > 0 ? verticalFov(gun_.zoomFov()) : hip;
    v.fovY = hip + (zoomed - hip) * gun_.zoom();
    if (lens_.share > 0) v.fovY += (verticalFov(lens_.fovX) - v.fovY) * lens_.share;
    return v;
}

GameView Game::picture() const {
    GameView v = view();
    if (director_ || film_.running) return v;
    const Senses::Shaken s = senses_.shaken();
    const Vec3 ahead = forwardFromAngles(v.yaw, v.pitch), right = rightFromYaw(v.yaw);
    v.eye += ahead * s.move.x + right * s.move.y + cross(right, ahead) * s.move.z;
    v.yaw += s.yaw, v.pitch = clampf(v.pitch + s.pitch, -1.55f, 1.55f), v.roll += s.roll;
    return v;
}

HudState Game::hud() const {
    HudState h;
    if (!world_) return h;
    const Actor& self = *world_->get(world_->player())->actor;
    h.health = std::max(0.0f, self.health), h.maxHealth = self.maxHealth;
    h.clip = gun_.clip(), h.reserve = gun_.reserve(), h.bandages = inventory_.bandages();
    h.spread = gun_.spread(crouching_, length(Vec3{motion_.velocity.x, motion_.velocity.y, 0}) / kRunSpeed);
    h.aim = gun_.zoom();
    h.scope = throughScope() && !seat_ && !driving() && !director_ && !film_.running && playerAlive();
    h.scopeLevel = int(gun_.scope()), h.scopeLevels = int(gun_.def().scopes.size());
    h.charge = gun_.charge();
    if (lockOn_ != kNoEntity && lock_ > 0)
        for (const Target* t : targets_)
            if (t->entity() == lockOn_) {
                const GameView v = view();
                const Vec3 d = t->middle() - v.eye;
                h.lock = std::min(1.0f, lock_);
                h.lockYaw = std::remainder(std::atan2(d.y, d.x) - v.yaw, 2 * kPi);
                h.lockPitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - v.pitch;
            }
    h.reloading = gun_.reloading(), h.crouching = crouching_;
    h.hitMark = hitMark_, h.killMark = killMark_;
    h.hurt = hurt_, h.hurtYaw = hurtYaw_, h.hurtShown = senses_.showsHits() && !driving();
    h.objective = !objective_.empty() || storyWaits_.empty() ? objective_ : "To go on with the story, choose “Copy more of the game” in the menu";
    for (const auto& p : parts_)
        if (std::string note = p->note(); !note.empty()) h.objective = std::move(note);
    h.prompt = prompt_, h.title = title_, h.text = text_;
    // Whoever comes to a level sees it out of the black: the gun comes up, the picture gets sharp, and a film that begins
    // at once does so a few steps later.
    constexpr float kBlack = 0.35f, kArrives = 0.5f;
    const float arrives = options_.story ? clampf((kBlack + kArrives - float(ticks_ - uint64_t(options_.clock) * kTicksPerSecond) * kStep) / kArrives, 0, 1) : 0;
    h.fade = director_ ? view().fade : std::max(fade_, arrives);
    h.dead = !playerAlive();
    h.seated = seated(), h.hangs = riding();
    h.complete = phase_ == Phase::Complete;
    h.kills = kills_;
    const auto name = [&](const std::string& item) { return itemName(item); };
    h.weapon = name(inventory_.heldName()), h.fists = gun_.def().melee, h.aims = gun_.def().zoomFov > 0 && !climbing_, h.rumble = gun_.def().rumble, h.weapons = int(inventory_.weapons().size());
    h.ammo = h.fists ? "" : name(gun_.def().ammo);
    if (const std::string t = inventory_.throwable(); !t.empty()) h.throwable = name(t).empty() ? t : name(t), h.throwables = inventory_.count(t);
    h.money = inventory_.count("inventory/currency/currency_unit");
    for (const auto& [item, n] : inventory_.state().items) h.throwableKinds += n > 0 && isThrowable(item);
    for (const WeaponDef::Load& l : gun_.def().loads)
        h.ammoKinds += l.clipSize > 0 && (sameName(l.ammo, gun_.def().ammo) || inventory_.count(l.ammo) > 0);
    if (people_) {
        Subtitle s = people_->subtitle();
        h.speaker = std::move(s.speaker), h.subtitle = std::move(s.text);
        if (const JobOffer* o = director_ ? nullptr : people_->offer()) h.offer = true, h.offerTitle = o->title, h.offerText = lacking(o->job) + (lacking(o->job).empty() || o->summary.empty() ? "" : "\n\n") + o->summary, h.offerGiver = o->giver;
    }
    if (h.film = director_ || film_.running; director_)
        if (std::string said = director_->subtitle(assets_.strings); !said.empty()) h.speaker.clear(), h.subtitle = std::move(said);
    if (h.way = wayKnown_ && !h.film; h.way) {
        const GameView v = view();
        const Vec3 d = way_ - v.eye;
        h.wayYaw = std::remainder(std::atan2(d.y, d.x) - v.yaw, 2 * kPi);
        h.wayMeters = length(wayTo_ - motion_.feet) / kUnitsPerMeter;
        const Bandit* const man = wayMan();
        if (wayToCar_) h.wayName = "Your vehicle";
        else if (wayFoe_) h.wayName = "Enemy";
        // The arrow only turns to the sides, and he may stand on a gallery.
        else if (man) h.wayName = whereIs(*man);
        h.wayWaits = !driving() && std::any_of(bandits_.begin(), bandits_.end(), [&](const auto& b) {
            const Entity* e = b.get() == man || b->dead() || !b->threatens() ? nullptr : world_->get(b->entity());
            return e && e->present() && length(b->feet() - motion_.feet) < kFightNear;
        });
    }
    if (h.driving = driving(); h.driving) {
        h.speed = std::fabs(car_->vehicle.speed()) / kUnitsPerMeter * 3.6f, h.boost = car_->vehicle.boostLeft();
        h.stuck = car_->vehicle.stuck();
        h.aim = 1;
    }
    for (const auto& p : parts_) p->hud(*this, h);
    return h;
}

const char* Game::whereIs(const Bandit& man) const {
    const float up = man.feet().z - motion_.feet.z;
    return std::fabs(up) < kOtherFloor ? "Enemy" : up > 0 ? "Enemy above" : "Enemy below";
}

const Bandit* Game::wayMan() const {
    const EntityId id = driving() || wayToCar_ || !wayKnown_ ? kNoEntity : wayOpener_ != kNoEntity ? wayOpener_ : wayFor_;
    if (id == kNoEntity) return nullptr;
    const auto b = std::find_if(bandits_.begin(), bandits_.end(), [&](const auto& b) { return b->entity() == id; });
    const Entity* const e = world_->get(id);
    return b != bandits_.end() && !(*b)->dead() && !(*b)->friendly() && e && e->present() ? b->get() : nullptr;
}

// A light over his head, in the colour of the way there, as there may be none to walk.
void Game::markMan(DynamicFrame& frame) const {
    const Bandit* const man = wayMan();
    if (!man || assets_.effects.glow == kNone) return;
    const Vec3 at = man->eye() + Vec3{0, 0, 45}, to = normalize(view().eye - at, {1, 0, 0}), side = normalize(Vec3{-to.y, to.x, 0}, {0, 1, 0}), up = cross(to, side);
    const float wave = 0.5f + 0.5f * std::sin(waveSeconds() * 5), size = clampf(length(view().eye - at) * 0.05f, 14, 90) * (0.85f + 0.3f * wave);
    Mat4 m = Mat4::translation(at);
    m.m[0] = to.x, m.m[1] = to.y, m.m[2] = to.z;
    m.m[4] = side.x * size, m.m[5] = side.y * size, m.m[6] = side.z * size;
    m.m[8] = up.x * size, m.m[9] = up.y * size, m.m[10] = up.z * size;
    frame.add(assets_.effects.glow, m).tint = {0.03f, 0.5f, 1.6f, 0.6f + 0.4f * wave};
}

float Game::goesOff() {
    constexpr double kRow = 1.3, kTogether = 0.05;
    if (seconds() >= rowUntil_) rowFrom_ = seconds();
    rowUntil_ = seconds() + kRow;
    return calm_ || seconds() > rowFrom_ + kTogether ? 0.6f : 1.0f;
}

void Game::draw(DynamicFrame& frame) {
    drawAll(frame);
    if (!frame.bends.empty()) {
        const GameView v = picture();
        showBends(frame.bends, viewMatrix(v), v.eye, v.fovY, [&](Vec3 at) { return solids_->sees(v.eye, at); }, frame.screen);
    }
    // See goesOff(). The first of a row shines as it should. Three a second would be more than people with photosensitive epilepsy can stand.
    constexpr double kFirst = 0.12;
    if (!world_ || !(calm_ || (seconds() > rowFrom_ + kFirst && seconds() < rowUntil_))) return;
    const GameView v = picture();
    calmGlow_.apply(frame, assets_.effects.glow, v.eye, forwardFromAngles(v.yaw, v.pitch), v.fovY, seconds());
}

void Game::drawAll(DynamicFrame& frame) {
    frame.clear();
    if (!world_) return;
    const float wide = gun_.def().handsFov;
    frame.viewModelFovY = verticalFov(radians(kHipFov) * (wide + (std::min(wide, kBlowFov) - wide) * blowSeen_));
    for (const std::vector<std::string>& layers : assets_.lookLayers)
        frame.areasThere.push_back(layers.empty() || std::any_of(layers.begin(), layers.end(), [&](const std::string& l) { return world_->layerOn(l); }));
    for (const std::string& name : assets_.thrownLights) {
        const Entity* const e = world_->find(name);
        frame.lightsThere.push_back(e && e->present());
    }
    for (const ShotLight& l : shotLights_) {
        frame.shines.push_back(l.shine);
        frame.shines.back().color = l.shine.color * clampf(1 - (l.age + ahead_ * kStep) / kShotLightFor, 0, 1);
    }
    for (const auto& [id, object] : objects_) {
        const Entity& e = world_->entities()[size_t(id)];
        // There are hundreds of those panels.
        if (!e.present() || (e.className == "idRegimeTile" && !e.fields.boolean("damageable") && lengthSq(e.origin - motion_.feet) > kPanelsSeen * kPanelsSeen)) continue;
        DynamicInstance& drawn = frame.add(object.mesh, matrix(e.origin, e.axis, object.scale));
        drawn.scenery = object.scenery, drawn.ownLamps = object.ownLamps;
        Vec4& tint = drawn.tint;
        tint = object.tint;
        if (object.flared >= 0) {
            const float t = float(seconds() - object.flared), k = t < 3 ? 1 + 4 * t / 3 : std::max(0.0f, 5 * (4 - t));
            tint = {tint.x * k, tint.y * k, tint.z * k, tint.w};
        }
        if (object.blinks && !(e.logic && e.logic->idle())) {
            const float glow = 0.5f + 0.5f * std::sin(float(std::fmod(seconds(), 60.0)) * 2 * kPi);
            tint = {tint.x * (0.4f + 2.6f * glow), tint.y * (0.4f + 1.8f * glow), tint.z * (0.4f + 0.6f * glow), tint.w};
        }
    }
    // The dead come first: they lie anywhere, and have no shadow under where they stood.
    size_t standing = 0;
    for (const bool dead : {true, false}) {
        standing = dead ? 0 : frame.world.size();
        for (const std::unique_ptr<Bandit>& b : bandits_) {
            const Entity* e = world_->get(b->entity());
            if (b->dead() == dead && e && e->present()) b->draw(frame, *this, ahead_);
        }
    }

    const Vec3 eye = view().eye;
    if (people_) people_->draw(frame, [this](const std::string& def) {
        if (const auto tool = assets_.props.find(def); tool != assets_.props.end()) return tool->second;
        const CharacterModel* m = assets_.model(def);
        return m ? m->mesh : kNone;
    }, &eye);
    const size_t people = frame.world.size();
    if (car_) {
        car_->kind->model.draw(car_->vehicle, ahead_, car_->driven, frame);
        if (assets_.effects.glow != kNone) car_->trail.draw(car_->kind->model, car_->vehicle, ahead_, view().eye, assets_.effects.glow, frame);
    }

    for (const Parked& p : parked_)
        if (p.there && (!car_ || p.entity != car_->entity) && lengthSq(p.car->vehicle.position() - view().eye) < kParkedSeen * kParkedSeen) p.car->kind->model.draw(p.car->vehicle, 1, false, frame);

    if (wayKnown_ && !director_ && !film_.running && playerAlive() && !(people_ && people_->offer())) guide_.draw(frame, assets_.effects.glow, view().eye, waveSeconds()), markMan(frame);
    for (const Projectile& p : flying_) {
        p.draw(frame, assets_, ahead_);
        if (p.smokes()) p.drawTrail(trails_, frame, ahead_);
    }
    trails_.drawSmoke(view().eye, ahead_ * kStep, frame, sun());
    for (const auto& p : parts_) p->draw(*this, frame, ahead_);
    drawShadows(frame, standing, people);
    const size_t before = frame.sprites.size();
    show_.draw(frame, sun(), calm_);
    const GameView seen = picture();
    limitCover(frame.sprites, before, seen.eye, forwardFromAngles(seen.yaw, seen.pitch), seen.fovY, kMostCover);

    const GameView v = picture();
    senses_.draw(frame.screen, v.eye, v.yaw, v.pitch, v.fovY);

    const EffectMeshes& m = assets_.effects;
    auto sprite = [&](Vec3 at, float size, Vec4 tint, DynamicFrame::Layer layer = DynamicFrame::World) {
        const Axis a = along(v.eye - at);
        frame.add(m.glow, matrix(at, a, {1, size, size}), layer).tint = tint;
    };
    if (m.glow != kNone) {
        for (const Projectile& p : flying_)
            if (p.def().lightSize > 0 && !(p.smokes() && trails_.has(p.def().fxDecl))) sprite(p.drawnAt(ahead_), p.def().lightSize, p.def().light), sprite(p.drawnAt(ahead_), p.def().lightSize * 0.45f, {1, 1, 1, p.def().light.w});
        for (const Effect& e : marks_) frame.add(m.mark, matrix(e.at, along(e.to), {1, e.size, e.size}));
        for (const Effect& e : effects_) {
            const float t = clampf(e.age / std::max(0.01f, e.life), 0, 1);
            switch (e.kind) {
            case Effect::Kind::Flash: sprite(e.at, e.size, {1, 0.75f, 0.35f, 1}), sprite(e.at, e.size * 0.5f, {1, 1, 0.8f, 1}); break;
            case Effect::Kind::Spark: sprite(e.at, e.size, {1, 0.8f, 0.4f, 1 - t}); break;
            case Effect::Kind::Dust: sprite(e.at + e.to * t, e.size * (0.5f + t), {0.42f, 0.36f, 0.3f, 0.6f * (1 - t)}); break;
            case Effect::Kind::Blood: sprite(e.at + e.to * t - Vec3{0, 0, 60 * t * t}, e.size * (0.6f + t), {0.25f, 0.01f, 0.01f, 0.85f * (1 - t)}); break;
            case Effect::Kind::Tracer: {
                const Vec3 d = e.to - e.at;
                const float l = length(d), at = std::min(l, e.age * 9000), tail = std::max(0.0f, at - 260);
                frame.add(m.streak, matrix(e.at + d * (tail / l), along(d), {at - tail, e.size, e.size})).tint = e.tint;
                break;
            }
            case Effect::Kind::Glow: sprite(e.at, e.size * (0.8f + 0.4f * t), {e.tint.x, e.tint.y, e.tint.z, e.tint.w * (1 - t)}); break;
            case Effect::Kind::Puff: sprite(e.at + e.to * (e.age), e.size * (0.5f + t), {e.tint.x, e.tint.y, e.tint.z, e.tint.w * (1 - t)}); break;
            case Effect::Kind::Mark: break;
            }
        }
    }

    // The player's own hands and gun, held in front of the eye.
    if (!hands_ || hands_->mesh == kNone || film_.running || director_ || seat_ || lens_.share > 0.4f || driving() || !playerAlive() || !ride_.empty() || handsDown() || lowered_ >= 1 || throughScope()) return;
    Axis look;
    look.x = forwardFromAngles(v.yaw, v.pitch), look.y = -rightFromYaw(v.yaw), look.z = cross(look.x, look.y);
    const float moving = handsMove_ * (1 - 0.8f * gun_.zoom()), phase = stride_ * kPi;
    const Vec3 sway{0, std::sin(phase) * 0.3f * moving, (std::cos(2 * phase) - 1) * 0.1f * moving};
    const Vec3 down{0, 0, -gun_.def().handsLow * (1 - gun_.zoom()) * (1 - blowSeen_) - kHandsDown * lowered_ * lowered_ * (3 - 2 * lowered_)};
    const Mat4 at = matrix(v.eye + look.toWorld(hands_->model.def.offset + sway + down), look);
    const Skeleton& s = hands_->model.skeleton;
    handsPlayer_.pose(s, pose_);
    modelMatrices(s, pose_, joints_);
    skinningPalette(s, joints_, palette_);
    frame.pose(frame.add(hands_->mesh, at, DynamicFrame::ViewModel), palette_.data(), palette_.size());
    // What is about to be thrown, in the left hand.
    if (const JointTag* palm = spare_ ? hands_->model.def.tag(spare_->def, "LeftHand") : nullptr; palm && spare_->mesh != kNone) {
        const Mat4 there = at * toMat4(toMatrix(tagTransform(*palm, s, joints_)));
        std::vector<JointMatrix> own;
        modelMatrices(spare_->model.skeleton, spare_->model.skeleton.bind, own);
        skinningPalette(spare_->model.skeleton, own, palette_);
        frame.pose(frame.add(spare_->mesh, there, DynamicFrame::ViewModel), palette_.data(), palette_.size());
    }
    const JointTag* grip = held_ ? hands_->model.def.tag(held_->def, "RightHand") : nullptr;
    if (!grip || held_->mesh == kNone) return;
    const Mat4 held = at * toMat4(toMatrix(tagTransform(*grip, s, joints_)));
    heldPlayer_.pose(held_->model.skeleton, pose_);
    if (const int barrel = gun_.def().barrel.empty() ? -1 : held_->model.skeleton.find(gun_.def().barrel); barrel >= 0 && size_t(barrel) < pose_.size())
        pose_[size_t(barrel)].rotation = pose_[size_t(barrel)].rotation * axisAngle({1, 0, 0}, barrelAt_);
    modelMatrices(held_->model.skeleton, pose_, joints_);
    skinningPalette(held_->model.skeleton, joints_, palette_);
    frame.pose(frame.add(held_->mesh, held, DynamicFrame::ViewModel), palette_.data(), palette_.size());
    const WeaponDef& gun = gun_.def();
    if (!gun.casing.empty())
        // One with two barrels throws them out on both sides in turn. They leave along the tag's own x.
        for (const char* name : {"shelleject_left", "shelleject_right"})
            if (const JointTag* t = held_->model.def.tag("_info", name); t && (*(name + 11) == 'l' || shots_ % 2)) {
                const Mat4 there = held * toMat4(toMatrix(tagTransform(*t, held_->model.skeleton, joints_)));
                ejector_.at = look.toLocal(transformPoint(there, {}) - v.eye), ejector_.way = look.toLocal(normalize(transformPoint(there, {1, 0, 0}) - transformPoint(there, {}), look.y * -1.0f));
            }
    const auto listed = [](const std::vector<std::string>& names, const std::string& n) { return std::find(names.begin(), names.end(), n) != names.end(); };
    const bool loaded = gun_.clip() > 0 || (gun_.reloading() && gun_.reserve() > 0);
    for (const CharacterModel::Piece& p : held_->pieces)
        if (p.mesh != kNone && !listed(gun.hiddenParts, p.surface) && (loaded || !listed(gun.loadedParts, p.surface)))
            frame.pose(frame.add(p.mesh, held, DynamicFrame::ViewModel), palette_.data(), palette_.size());
    if (gun.chargeSeconds > 0 && gun_.charge() > 0 && m.glow != kNone)
        if (const JointTag* muzzle = held_->model.def.tag("_info", "muzzle")) {
            const Vec3 tip = transformPoint(held, tagTransform(*muzzle, held_->model.skeleton, joints_).translation);
            sprite(tip, 3 + 9 * gun_.charge(), {0.45f, 1, 0.75f, 0.9f}, DynamicFrame::ViewModel), sprite(tip, 2 + 4 * gun_.charge(), {1, 1, 1, 1}, DynamicFrame::ViewModel);
        }
    if (upgraded_.laser && m.glow != kNone && !gun_.reloading())
        if (const JointTag* muzzle = held_->model.def.tag("_info", "muzzle")) {
            const Vec3 tip = transformPoint(held, tagTransform(*muzzle, held_->model.skeleton, joints_).translation), way = forwardFromAngles(v.yaw, v.pitch);
            TraceHit wall;
            Vec3 end = v.eye + way * reach(gun);
            if (solids_->trace(v.eye, end, kShotContents, wall)) end = wall.position - way * 2;
            for (const std::unique_ptr<Bandit>& b : bandits_) {
                // On somebody it is closer; near enough is good enough for a dot.
                const float along = dot(b->chest() - v.eye, way);
                if (along > 0 && along < length(end - v.eye) && !b->dead() && length(v.eye + way * along - b->chest()) < 20) end = v.eye + way * (along - 12);
            }
            const Vec3 d = end - tip;
            if (const float l = length(d); l > 1) frame.add(m.streak, matrix(tip, along(d), {l, 0.35f, 0.35f})).tint = {1, 0.12f, 0.08f, 0.35f};
            sprite(end, clampf(length(end - v.eye) * 0.004f, 1.2f, 8), {1, 0.15f, 0.1f, 1}, DynamicFrame::World);
        }
    if (muzzleFlash_ > 0 && gun.shine != WeaponDef::Shine::None)
        if (const JointTag* muzzle = held_->model.def.tag("_info", "muzzle")) {
            const Vec3 tip = transformPoint(held, tagTransform(*muzzle, held_->model.skeleton, joints_).translation);
            if (gun.shine != WeaponDef::Shine::Plasma && drawOwnFlash(tip, look.x, frame)) return;
            // As large in the picture whatever the angle the hands are seen under: see drawOwnFlash.
            const float lens = std::tan(frame.viewModelFovY * 0.5f) / std::tan(radians(kFlashLens * 0.5f));
            if (m.glow != kNone) sprite(tip, 9 * lens, gun.shine == WeaponDef::Shine::Plasma ? Vec4{0.35f, 0.7f, 1, 1} : Vec4{1, 0.7f, 0.3f, 1}, DynamicFrame::ViewModel);
            sprite(tip, 4.5f * lens, {1, 1, 0.85f, 1}, DynamicFrame::ViewModel);
        }
}

}  // namespace rage::game
