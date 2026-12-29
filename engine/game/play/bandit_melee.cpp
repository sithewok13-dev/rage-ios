// Blows, leaps and what else a Bandit does with its whole body in a fight. When a swing is dangerous, with what, and
// how far a leap carries are in the events of the clips.
#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

constexpr float kStrikeReach = 105;    // of blows whose clips do not say what they hit with
constexpr float kStopShort = 40;       // where a leap or lunge comes to an end
// Guesses. The large ones lash out with one arm after the other, and as wide as they hit here, one step could catch
// all of them at once: more than anybody survives.
constexpr float kPasses = 60;           // how near a shot has to go past to scare somebody; a guess
// Each can be turned off by itself: dives aside from the player's aim, takes cover when too many comrades die, and one
// of several comes round to the player's side.
constexpr bool kDodgesAim = true, kLosesHeart = true, kComesRound = true;
constexpr float kFear = 0.9f;                       // two comrades who die within a few seconds; a guess
constexpr float kAimedAt = 0.35f, kAimNear = 30;  // how long and how near to his chest the player has to aim; guesses
constexpr float kLarge = 100, kBetweenBlows = 0.4f;
constexpr float kPush = 0.15f, kPushUp = 110;  // guesses: inches per second for each unit of the data
constexpr float kBlowWidth = 32;       // of the player and what hits him together; as generous as it has to be to feel fair
constexpr float kStepIn = 58, kStepInSpeed = 150;  // gets this close while it swings
constexpr float kMovingBlow = 110;     // lunges from further away than this

float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
bool starts(const std::string& s, std::string_view with) { return s.compare(0, with.size(), with) == 0; }

}  // namespace

// Picks a blow for this distance. False if there is none to reach the player with.
bool Bandit::startStrike(Game& game, float distance) {
    std::vector<std::string> can;
    const auto offer = [&](const char* what) {
        if (const std::string& a = named(game, what); !a.empty()) can.push_back(a);
    };
    float damage = weapon_.name.empty() ? std::max(traits_.punch, traits_.kick) : weapon_.damage;
    bool moves = false;
    leaps_ = false;
    if (distance <= traits_.closeMelee) {
        if (strikeWait_ > 0) return false;
        if (ranged()) {
            // With the butt of the gun, a fist or a foot.
            if (traits_.kick > 0) offer("combat/meleekick");
            if (traits_.punch > 0) offer("combat/meleepunch");
            if (can.empty()) offer("combat/meleeforward");
            if (can.empty()) return false;
            damage = std::max(traits_.punch, traits_.kick) > 0 ? std::max(traits_.punch, traits_.kick) : 15;
        } else {
            // To where the player is, for those who have a blow for each side.
            const float a = std::remainder(yawTo(motion_.feet, foe_.feet) - yaw_, 2 * kPi);
            if (mutant_ && std::fabs(a) > 0.8f) offer(std::fabs(a) > 2.35f ? "combat/meleeback" : a > 0 ? "combat/meleeleft" : "combat/meleeright");
            if (can.empty())
                for (const char* w : {"combat/meleeforward", "combat/meleeforward2", "combat/meleeforward3"}) offer(w);
            if (mutant_ && can.size() < 2) offer("combat/melee_kick");
        }
    } else if (!ranged() && distance <= traits_.longMelee && strikeWait_ <= 0) {
        offer(distance <= traits_.mediumMelee ? "combat/meleemedium" : "combat/meleelong");
        if (can.empty()) return false;
    } else if (!ranged() && leapWait_ <= 0 && distance >= traits_.leapMin && distance <= traits_.leapMax) {
        leapWait_ = game.random(traits_.leapWaitMin, traits_.leapWaitMax);
        if (game.random(0, 1) > traits_.leapChance) return false;
        for (const char* a : {"combat/meleeforward_jump_slice", "combat/leapattack", "combat/charge"})
            if (can.empty()) offer(a);
        moves = leaps_ = true;
    } else if (!ranged() && distance <= traits_.movingMelee && distance > kMovingBlow) {
        if (strikeWait_ > 0) return false;
        for (const char* a : {"combat/meleeforward_medium", "combat/melee_moving"}) offer(a);
        moves = true;
    } else {
        return false;
    }
    if (can.empty() && (moves || distance > traits_.closeMelee)) return false;
    enter(game, State::Strike);
    strikeAlias_ = can.empty() ? "" : can[game.rng()() % can.size()];
    strikeDamage_ = damage;
    strikeScale_ = 1;
    if (const std::shared_ptr<const AnimClip> c = clip(game, strikeAlias_)) {
        const float whole = flat(c->endRoot().translation);
        if (moves) strikeScale_ = whole > 1 ? clampf((distance - kStopShort) / whole, 0, 1.5f) : 0;
        else moves = mutant_ && whole > 20;
    }
    strikeMoves_ = moves;
    return true;
}

// What the clip now playing says about it.
void Bandit::readBlows(Game& game) {
    blows_.clear();
    stretchFrom_ = stretchTo_ = -1, stretching_ = false;
    const AnimEvents* list = player_.clip() && model_ ? model_->model.def.eventsOf(player_.clip()->name()) : nullptr;
    if (!list) return;
    const Skeleton& skeleton = model_->model.skeleton;
    for (const AnimEvent& e : list->events) {
        const auto parameter = [&](size_t i) { return i < e.parameters.size() ? lowerName(e.parameters[i].second) : std::string(); };
        if (e.type == "ae_deltaScaleToTarget") {
            stretchFrom_ = float(e.frame);
            const float least = float(std::atof(parameter(0).c_str())), most = float(std::atof(parameter(1).c_str()));
            if (least >= 0 && most >= least && most > 0) stretchLeast_ = least, stretchMost_ = std::min(most, 3.0f);
        } else if (e.type == "ae_deltaScaleStrikeFrame") {
            stretchTo_ = float(e.frame);
        }
        const bool trace = starts(e.type, "ae_startMeleeTrace"), punch = e.type == "ae_meleePunch", kick = e.type == "ae_meleeKick";
        if (!trace && !punch && !kick) continue;
        Blow b;
        b.from = float(e.frame);
        b.until = b.from + 4;  // until the end that belongs to it, or for a moment
        if (trace)
            for (const AnimEvent& end : list->events)
                if (end.type == "ae_endMeleeTrace" && end.frame > e.frame) {
                    b.until = float(end.frame);
                    break;
                }
        if (starts(e.type, "ae_startMeleeTraceTag")) {
            b.tag = parameter(0);
            b.left = parameter(1) == "weapon_left", b.right = parameter(1) == "weapon_right";
        } else {
            b.with = Blow::With::Joints;
            b.a = skeleton.find(parameter(0)), b.b = parameter(1).empty() ? -1 : skeleton.find(parameter(1));
            // A bare fist or foot.
            b.blunt = punch || kick;
            if (punch) b.damage = traits_.punch, b.push = traits_.punchPush;
            if (kick) b.damage = traits_.kick, b.push = traits_.kickPush;
        }
        for (const auto& p : e.parameters)
            if (starts(lowerName(p.second), "damage/"))
                if (const float d = damageOf(*game.assets().decls, p.second); d > 0) b.damage = d, b.push = pushOf(*game.assets().decls, p.second), b.how = p.second;
        blows_.push_back(std::move(b));
    }
    if (stretchTo_ <= stretchFrom_) stretchFrom_ = stretchTo_ = -1;
}

// Both ends of what hits, in the world.
bool Bandit::blowPlace(const Blow& blow, bool left, Vec3& from, Vec3& to) {
    pose();
    const Skeleton& skeleton = model_->model.skeleton;
    const auto joint = [&](int j) { return transformPoint(joints_[size_t(j)], {}); };
    if (blow.with == Blow::With::Joints) {
        if (left || blow.a < 0) return false;
        to = joint(blow.a), from = blow.b >= 0 ? joint(blow.b) : to;
    } else {
        if ((left && blow.right) || (!left && blow.left)) return false;
        const JointTag* hand = left ? left_ : hand_;
        const CharacterModel* held = left ? second_ : gun_;
        if (!hand) {
            const int j = skeleton.find(left ? "lefthand" : "righthand");
            if (left || j < 0) return false;
            from = to = joint(j);
        } else {
            const RigidTransform at = tagTransform(*hand, skeleton, joints_);
            from = to = at.translation;
            if (const JointTag* tip = held ? held->model.def.tag("_info", blow.tag) : nullptr) {
                std::vector<JointMatrix> own;
                modelMatrices(held->model.skeleton, held->model.skeleton.bind, own);
                to = (at * tagTransform(*tip, held->model.skeleton, own)).translation;
            }
        }
    }
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    for (Vec3* p : {&from, &to}) *p = motion_.feet + Vec3{p->x * c - p->y * s, p->x * s + p->y * c, p->z + hop_};
    return true;
}

// Whether it meets the one it fights in this step. Counts once for each blow.
bool Bandit::lands(Game& game, Blow& blow, const HitBox*& box) {
    bool met = false;
    const Vec3 d = foe_.feet - motion_.feet;
    const float width = kBlowWidth * clampf(eyeHeight_ / 80, 1, 2.5f);  // the large ones hit as wide as they are
    for (int hand = 0; hand < 2; ++hand) {
        Vec3 from, to;
        if (!blowPlace(blow, hand == 1, from, to)) continue;
        const Vec3 last = blow.swung ? blow.last[hand] : to;
        blow.last[hand] = to;
        // Along itself, and along the way it came.
        met |= meets(game, length(to - from) > 1 ? from : from - Vec3{0, 0, 1}, to, width, nullptr, &box);
        met |= length(to - last) > 1 && meets(game, last, to, width, nullptr, &box);
        if (blow.blunt) met |= flat(d) < std::max(kStrikeReach, flat(to - motion_.feet) + kBlowWidth) && std::fabs(d.z) < 70 && std::cos(std::remainder(yawTo({}, d) - yaw_, 2 * kPi)) > 0.5f;
    }
    blow.swung = true;
    const Vec3 chest = foe_.feet + (foe_.eye - foe_.feet) * 0.7f;
    // What stops a bullet, such as bars, stops a blow.
    const auto open = [&](Vec3 p) { return game.solids().sees(eye(), p) && game.solids().shootsPast(eye(), p); };
    return met && (open(chest) || open(foe_.eye));
}

void Bandit::strike(Game& game, float dt) {
    if (strikeFor_ == 0) {
        play(game, strikeAlias_, false, 0.1f);
        readBlows(game);
        lastBlow_ = -1;
        say(game, "individualActions.charging", 0.3f);
    }
    const Vec3 d = foe_.feet - motion_.feet;
    const float now = player_.frame();
    // Whoever has jumped off cannot change his mind.
    if (stretchFrom_ < 0 || now < stretchFrom_) turnTo(yawTo({}, d), dt * (mutant_ ? 1.0f : 0.6f));
    strikeFor_ += dt;
    const auto hit = [&](float damage, const HitBox* box, const std::string& how) {
        struck_ = true;
        wound(game, damage, eye(), box, how);
        if (!foe_.alive) say(game, "misc.enemyKilled");
    };
    if (!blows_.empty()) {
        float last = 0;
        for (Blow& b : blows_) {
            last = std::max(last, b.until);
            if (b.landed || now < b.from || now > b.until || !foe_.alive) continue;
            if (eyeHeight_ > kLarge && lastBlow_ >= 0 && (leaps_ || strikeFor_ - lastBlow_ < kBetweenBlows)) continue;  // and a leap lands once
            const HitBox* box = nullptr;
            if (!lands(game, b, box)) continue;
            b.landed = true, lastBlow_ = strikeFor_;
            hit(b.damage > 0 ? b.damage : strikeDamage_, box, b.how);
            // The large ones throw him back, out of the way of what comes next.
            if (eyeHeight_ > kLarge && b.push > 0 && foe_.isPlayer && !foe_.spot)
                game.knock((flat(d) > 1 ? Vec3{d.x, d.y, 0} * (1 / flat(d)) : Vec3{std::cos(yaw_), std::sin(yaw_), 0}) * std::min(b.push * kPush, 600.0f) + Vec3{0, 0, kPushUp});
        }
        if (mutant_ && !strikeMoves_ && now < last && flat(d) > kStepIn && std::fabs(d.z) < 60 && traits_.closeMelee > flat(d)) wish_ = Vec3{d.x, d.y, 0} * (kStepInSpeed / flat(d));
    } else if (!struck_ && strikeFor_ > (player_.clip() ? 0.4f * player_.clip()->seconds() : 0.3f)) {
        const bool ahead = std::cos(std::remainder(yawTo({}, d) - yaw_, 2 * kPi)) > 0.5f;
        if (flat(d) < kStrikeReach && std::fabs(d.z) < 70 && ahead && foe_.alive) hit(strikeDamage_, nullptr, {});
    }
    if (player_.clip() ? !player_.finished() : strikeFor_ <= 1) return;
    strikeWait_ = game.random(traits_.meleeWaitMin, traits_.meleeWaitMax);
    const float chance = !struck_ ? 0 : foe_.alive ? traits_.tauntsHit : traits_.tauntsKill;
    if (mutant_ && game.random(0, 1) < chance && react(game, {"combat/ragetaunt", "combat/ragetaunt2", "combat/rage", "combat/rage2", "combat/rage3", "combat/rage4"})) return void(say(game, "chatter.tauntChatter"));
    enter(game, State::Chase);
}

// A leap is stretched or shortened so that it arrives where the player is, or will be.
float Bandit::strikeScale() {
    if (stretchFrom_ < 0 || !player_.clip()) return strikeScale_;
    const float now = player_.frame();
    if (now < stretchFrom_ || now >= stretchTo_) return 1;
    if (!stretching_) {
        stretching_ = true;
        const float seconds = (stretchTo_ - now) / float(std::max(1, player_.clip()->framesPerSecond()));
        const Vec3 there = foe_.feet + foe_.velocity * (leaps_ ? traits_.leapLead * seconds : 0);
        const float whole = flat(player_.clip()->root(stretchTo_).translation - player_.clip()->root(now).translation);
        strikeScale_ = whole > 1 ? clampf((flat(there - motion_.feet) - kStopShort) / whole, stretchLeast_, stretchMost_) : 1;
    }
    return strikeScale_;
}

bool Bandit::react(Game& game, std::initializer_list<const char*> what) {
    std::vector<std::string> can;
    for (const char* w : what)
        if (const std::string& a = named(game, w); !a.empty()) can.push_back(a);
    if (can.empty()) return false;
    react_ = can[game.rng()() % can.size()];
    const std::shared_ptr<const AnimClip> c = clip(game, react_);
    if (!c || c->seconds() < 0.1f) return false;
    enter(game, State::React);
    reactMoves_ = flat(c->endRoot().translation) > 5;
    if (const Entity* e = game.world().get(entity_)) game.log("react " + e->name + " " + react_);
    play(game, react_, false, 0.1f);
    return true;
}

// Under fire and still far away.
bool Bandit::dive(Game& game) {
    if (!mutant_ || state_ != State::Chase || diveWait_ > 0 || !motion_.grounded || gate_ != kNoEntity) return false;
    diveWait_ = game.random(1.5f, 3);
    const float distance = flat(foe_.feet - motion_.feet);
    if (distance < 420 || game.random(0, 1) >= traits_.dives) return false;
    const Vec3 ahead = Vec3{std::cos(yaw_), std::sin(yaw_), 0} * 300.0f;
    if (!nav(game).empty() && !nav(game).walkStraight(motion_.feet, motion_.feet + ahead).reached) return false;
    return react(game, {"combat/diveforward"});
}

bool Bandit::evades(Game& game, float ahead, float aside) {
    if (mutant_ || kind_ || turret_ || friendly_ || marksman() || !model_ || errand_ || diveWait_ > 0 || !motion_.grounded || gate_ != kNoEntity || game.stand()) return false;
    if (!sees_ || (state_ != State::Chase && state_ != State::Shoot)) return false;
    const bool runs = state_ == State::Chase && actual_ > 130;
    const float chance = runs ? ahead : aside;
    if (chance <= 0) return false;
    diveWait_ = game.random(traits_.dodgeMin, traits_.dodgeMax);
    if (game.random(0, 1) >= chance || (runs && flat(foe_.feet - motion_.feet) < 420)) return false;
    const auto room = [&](float turn) {
        return nav(game).empty() || nav(game).walkStraight(motion_.feet, motion_.feet + Vec3{std::cos(yaw_ + turn), std::sin(yaw_ + turn), 0} * 220.0f).reached;
    };
    if (runs) return room(0) && react(game, {"combat/diveforward"});
    const bool left = game.random(0, 1) < 0.5f;
    for (const bool l : {left, !left})
        if (room(l ? kPi / 2 : -kPi / 2) && react(game, {l ? "combat/diveleft" : "combat/diveright"})) return true;
    return false;
}

void Bandit::missed(Game& game, Vec3 from, Vec3 to) {
    if (dead() || mutant_ || !fighting()) return;
    const Vec3 way = to - from, off = chest() - from;
    const float l = lengthSq(way), t = l > 1 ? clampf(dot(off, way) / l, 0, 1) : 0;
    if (length(off - way * t) > kPasses) return;
    if (traits_.flinches > 0 && game.random(0, 1) < traits_.flinches) aimTime_ = 0, pause_ = std::max(pause_, 0.35f);
    fear_ += 0.03f;
    answers_ = kAnswersFor;
    evades(game, traits_.dives, traits_.divesAside);
}

void Bandit::minds(Game& game, float dt) {
    // Fear passes, whoever the enemy is by then.
    afraid_ -= dt;
    fear_ = std::max(0.0f, fear_ - dt / 40);
    if (mutant_ || kind_ || friendly_ || !fighting() || !foe_.isPlayer) return void(aimedAt_ = 0);
    if (kDodgesAim) {
        const Vec3 to = chest() - game.playerEye(), way = forwardFromAngles(game.yaw(), game.pitch());
        const float along = dot(to, way);
        aimedAt_ = sees_ && along > 0 && length(to - way * along) < kAimNear ? aimedAt_ + dt : 0;
        if (aimedAt_ > kAimedAt && evades(game, traits_.aimedDives, traits_.aimedAside)) aimedAt_ = 0, game.log("dodges the aim");
    }
    if (!kLosesHeart || !traits_.fears) return;
    const float near = flat(foe_.feet - motion_.feet) < 350 && sees_ ? 0.15f * traits_.fearsNear : 0;
    if (afraid_ > -12 || fear_ + near < kFear) return;
    afraid_ = 6, fear_ = 0, coverWait_ = 0, flank_.reset();
    game.log("loses heart");
    if (say(game, "misc.intimidated"))
        if (Bandit* b = comrade(game, 900)) game.talk().ask(b->entity_, "squadResponses.respondIntimidated", game.seconds() + 1.7);
    if (state_ == State::Chase || state_ == State::Shoot) findCover(game);
}

// Out of the player's sight to a place from where it comes at him from the side.
bool Bandit::comesRound(Game& game, float dt) {
    if (!kComesRound || !traits_.flanks || mutant_ || kind_ || friendly_ || charging_ || stays_ || guards_ || holds() || marksman() || !ranged() || game.stand() || !foe_.isPlayer || nav(game).empty()) return false;
    flankWait_ -= dt;
    const float distance = flat(foe_.feet - motion_.feet);
    if (flank_) {
        flankFor_ += dt;
        if (flat(*flank_ - motion_.feet) < 60 || flankFor_ > 12 || distance < 300 || flat(*flankOf_ - foe_.feet) > 350 || (flankFor_ > 1 && flat(wish_) < 1 && flat(motion_.velocity) < 5)) return flank_.reset(), false;
        follow(game, dt, *flank_, run_);
        return true;
    }
    if (flankWait_ > 0 || distance < 450 || distance > 1600) return false;
    flankWait_ = game.random(8, 16);
    // One of three at most, and not alone.
    int others = 0, round = 0;
    for (const std::unique_ptr<Bandit>& b : game.bandits())
        if (b.get() != this && !b->dead() && b->fighting() && b->traits_.clan == traits_.clan && length(b->motion_.feet - foe_.feet) < 1800) ++others, round += b->flank_.has_value();
    if (others < 2 || (round + 1) * 3 > others + 1) return false;
    thread_local NavScratch scratch;
    NavPath path;
    const float a = yawTo(foe_.feet, motion_.feet), side = game.random(0, 1) < 0.5f ? 1.0f : -1.0f;
    for (const float turn : {1.4f * side, -1.4f * side}) {
        const NavHit to = nav(game).nearest(foe_.feet + Vec3{std::cos(a + turn), std::sin(a + turn), 0} * 600.0f, 150);
        if (!to || !nav(game).findPath(motion_.feet, to.position, ways(game), scratch, path) || !path.complete || path.length() > 2.2f * distance + 400) continue;
        bool close = false;
        for (const NavPoint& p : path.points) close |= flat(p.position - foe_.feet) < 350;
        // Nor where the player could not follow him.
        NavOptions his;
        his.maxDrop = 60, his.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
        his.obstacles = game.solids().obstacles(Mover::Player).data(), his.obstacleCount = game.solids().obstacles(Mover::Player).size();
        if (close || !game.assets().nav.findPath(foe_.feet, to.position, his, scratch, path)) continue;
        flank_ = to.position, flankOf_ = foe_.feet, flankFor_ = 0;
        path_.points.clear(), repath_ = 0;
        game.log("comes round");
        if (Bandit* b = comrade(game, 900); b && b->say(game, "squadOrders.orderFlank")) game.talk().ask(entity_, "squadResponses.respondIllDoIt", game.seconds() + 1.7);
        return true;
    }
    return false;
}

bool Bandit::shuns(Game& game) {
    if (traits_.shuns <= 0 || shunWait_ > 0 || game.flying().empty() || mutant_ || kind_ || turret_ || !model_ || !motion_.grounded || gate_ != kNoEntity) return false;
    if (state_ != State::Chase && state_ != State::Notice && state_ != State::Shoot && state_ != State::Search && state_ != State::Cover && state_ != State::Idle) return false;
    const Vec3 middle = motion_.feet + Vec3{0, 0, 40};
    for (const Projectile& p : game.flying()) {
        const ProjectileDef& d = p.def();
        const Vec3 off = motion_.feet - p.position();
        // Those of his own side do not hurt him.
        if (d.kind != ProjectileDef::Kind::Grenade || d.blast <= 0 || p.thrower() == entity_ || (d.sparesFriends && p.thrower() != game.world().player())) continue;
        if (length(off) > d.blastRadius || !game.solids().sees(p.position() + Vec3{0, 0, 8}, middle)) continue;
        shunWait_ = 0.4f;  // looks again; a guess, as is that nobody sees one before it is within reach
        if (game.random(0, 1) >= traits_.shuns) return shunWait_ = 3, false;
        // The way that leads furthest from it, if there is floor.
        const Vec3 away = flat(off) > 1 ? normalize(Vec3{off.x, off.y, 0}) : Vec3{-std::cos(yaw_), -std::sin(yaw_), 0};
        const struct { const char* clip; float turn; } ways[] = {{"combat/diveforward", 0}, {"combat/diveleft", kPi / 2}, {"combat/diveback", kPi}, {"combat/diveright", -kPi / 2}};
        const char* best = nullptr;
        float most = 0.3f;
        for (const auto& w : ways) {
            const Vec3 to{std::cos(yaw_ + w.turn), std::sin(yaw_ + w.turn), 0};
            if (dot(to, away) <= most || (!nav(game).empty() && !nav(game).walkStraight(motion_.feet, motion_.feet + to * 200.0f).reached)) continue;
            most = dot(to, away), best = w.clip;
        }
        if (!best && traits_.cowers && kLosesHeart && react(game, {"combat/cower"})) return shunWait_ = 3, true;
        if (!best || !react(game, {best})) return false;
        say(game, "avoidance.avoidEnemyGrenade");
        return shunWait_ = 3, true;
    }
    return false;
}

bool Bandit::reels(Game& game, const HitBox* where, Vec3 from) {
    if (mutant_ || kind_ || errand_ || turret_ || !model_ || reactWait_ > 0 || !motion_.grounded || gate_ != kNoEntity) return false;
    if (state_ != State::Chase && state_ != State::Notice && state_ != State::Shoot && !(state_ == State::Strike && !leaps_)) return false;
    const bool runs = actual_ > 130;
    const float least = traits_.staggers[runs ? 2 : actual_ > 25 ? 1 : 0];
    if (least >= 1 || felt_ < least) return false;
    const float a = std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi);
    const std::string front = std::cos(a) >= 0 ? "front/" : "back/", side = std::fabs(a) < 0.8f ? "front/" : std::fabs(a) > 2.35f ? "back/" : a > 0 ? "left/" : "right/";
    std::string part = where && where->painGroup.compare(0, 5, "pain_") == 0 ? where->painGroup.substr(5) : "chest";
    part.erase(std::remove(part.begin(), part.end(), '_'), part.end());
    const bool leg = part.find("leg") != std::string::npos;
    // Those with a pipe have the arms the other way about, and for some sides there is only an upper and a lower half.
    const std::string turned = part == "leftarm" ? "armleft" : part == "rightarm" ? "armright" : part;
    const std::string prefix = lowerName(weapon_.animPrefix) + "/pain/";
    for (const std::string& way : {prefix + (runs ? "moving/" + side : "stagger/" + front), prefix + (runs ? "moving/" : "stagger/") + front, prefix + "stagger/" + front})
        for (const std::string& what : {part, turned, std::string(leg ? "lower" : "upper"), std::string("chest"), std::string("gut")})
            if (react(game, {(way + what).c_str()})) return reactWait_ = traits_.staggerWait >= 0 ? player_.clip()->seconds() + traits_.staggerWait : game.random(1.5f, 3), true;
    return false;
}

bool Bandit::stagger(Game& game, bool front) {
    if (!mutant_ || !model_ || reactWait_ > 0 || !motion_.grounded || (state_ != State::Chase && state_ != State::Notice && !(state_ == State::Strike && !leaps_))) return false;
    reactWait_ = game.random(1.5f, 3);
    const std::string where = std::string("pain/stagger/") + (front ? "front/" : "back/");
    std::vector<std::string> can;
    for (const std::string& set : {lowerName(weapon_.animPrefix) + "/" + where, where}) {
        for (const AnimAlias& a : model_->model.def.aliases)
            if (starts(lowerName(a.name), set)) can.push_back(a.name);
        if (!can.empty()) break;
    }
    if (can.empty()) return false;
    const std::string& a = can[game.rng()() % can.size()];
    return react(game, {a.c_str()});
}

}  // namespace rage::game
