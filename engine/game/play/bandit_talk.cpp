// What bandits and enforcers call to each other in a fight. Which occasions there are, how often each may come and whether
// a man says it alone is in the data; when an occasion is there (distances, seconds) is not, and chosen here.
#include <algorithm>
#include <climits>
#include <cmath>

#include "engine/game/play/game.h"

namespace rage::game {

namespace {
constexpr float kLook = 0.4f;          // seconds between two looks at what there is to say
constexpr float kEarshot = 900;        // for a comrade
constexpr float kHeard = 2500;         // from the player on nobody talks: he would not hear it
constexpr float kFinds = 700;          // sees a body
constexpr float kOften = 0.35f;        // for what there is to say nearly all the time
constexpr float kAnswers = 1.7f;       // after what was called
constexpr double kSpotAgain = 15;       // seconds until the same is said of a place again
constexpr float kLine = 1.6f;          // seconds, where the length of a line is not known

float flatLength(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float yawOf(Vec3 v) { return std::atan2(v.y, v.x); }
}  // namespace

Bandit* Bandit::comrade(Game& game, float within, bool blind) const {
    Bandit* best = nullptr;
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        if (b.get() == this || b->dead() || b->sits_ || b->friendly_ != friendly_ || b->traits_.clan != traits_.clan) continue;
        const Entity* e = game.world().get(b->entity());
        if (!e || !e->present() || (blind && (!b->fighting() || b->sees_))) continue;
        if (const float d = length(b->feet() - motion_.feet); d < within) within = d, best = b.get();
    }
    return best;
}

// A place that has its own words, "idVolume_LocationCalling", if the player stands there. Some are only for one group.
const Entity* Bandit::spot(Game& game) const {
    const Vec3 at = game.playerFeet();
    const Aabb body{at + Vec3{-10, -10, 10}, at + Vec3{10, 10, 60}};
    for (const Entity& e : game.world().entities()) {
        if (e.className != "idVolume_LocationCalling" || !e.present() || !e.clip || !e.clipBounds.overlaps(body) || !e.clip->touches(e.origin, e.axis, body)) continue;
        const std::string group = e.fields.text("groupName"), sound = e.fields.text("locationSs");
        if (!sound.empty() && (group.empty() || sameName(group, group_)) && game.talk().free(traits_.clan, sound, game.seconds(), INT_MAX)) return &e;
    }
    return nullptr;
}

// A line that belongs to a clip. What a friend says is meant for the player.
void Bandit::saysByClip(Game& game, const std::string& voiceOver) {
    if (!friendly_) return game.voice(voiceOver, eye(), uint64_t(entity_));
    const Entity* self = game.world().get(entity_);
    const float length = game.tell(voiceOver, eye(), uint64_t(entity_), false, self ? self->fields.text("npcName", self->fields.text("subtitleName")) : "");
    speaking_ = game.seconds() + double(length > 0 ? length : 2), speakingPriority_ = 1000;
}

bool Bandit::say(Game& game, const char* event, float chance, bool where) {
    const auto line = traits_.lines.find(event);
    if (line == traits_.lines.end()) return false;
    const BanditTraits::Line& l = line->second;
    const double now = game.seconds();
    // One thing at a time, unless it matters more. Cries come over everything.
    const bool cry = std::string_view(event).compare(0, 13, "painAndDeath.") == 0, own = l.own || cry || mutant_;
    if (!cry && speaking_ > now && l.priority <= speakingPriority_) return false;
    if (const auto next = said_.find(event); !cry && own && next != said_.end() && now < next->second) return false;
    if (!own && !game.talk().free(traits_.clan, event, now, l.priority)) return false;
    if (!l.alone && !mutant_ && fighting() && !comrade(game, 2 * kEarshot)) return false;
    const double wait = l.waitMost > l.wait ? double(game.random(l.wait, l.waitMost)) : double(l.wait);
    if (chance * l.chance < 1 && game.random(0, 1) > chance * l.chance) {
        // Whoever keeps it to himself has let the moment pass.
        if (!own) game.talk().said(traits_.clan, event, now, 0, wait, 0);
        return false;
    }
    // In place of the general words, so that nobody talks more than otherwise.
    const Entity* const there = where && !own ? spot(game) : nullptr;
    const bool over = !there && !l.voiceOver.empty();
    const std::string name = there ? there->fields.text("locationSs") : over ? l.voiceOver : l.sound;
    double lasts = own ? 0 : game.world().soundSeconds(name, over);
    lasts = lasts > 0 ? std::min(lasts, 6.0) : double(kLine);
    if (own) said_[event] = now + wait;
    else game.talk().said(traits_.clan, event, now, lasts, wait, l.priority);
    if (there) game.talk().said(traits_.clan, name, now, 0, kSpotAgain, 0);
    speaking_ = now + lasts, speakingPriority_ = l.priority;
    if (!cry) game.log("says " + std::to_string(entity_) + " " + event + (there ? " by " + there->name : ""));
    if (over) game.voice(name, eye(), uint64_t(entity_));
    else game.sound(name, eye(), uint64_t(entity_), "voice");
    return true;
}

void Bandit::remark(Game& game, float dt) {
    if (mutant_ || kind_ || friendly_ || traits_.lines.empty() || (remarkWait_ -= dt) > 0) return;
    remarkWait_ = kLook;
    if (game.phase() == Game::Phase::Cinematic || length(game.playerFeet() - motion_.feet) > kHeard) return;
    if (const char* answer = game.talk().answer(entity_, traits_.clan, game.seconds())) return void(say(game, answer));
    // Calls out, and the nearest of them answers.
    const auto order = [&](const char* what, const char* answer) {
        Bandit* to = comrade(game, kEarshot);
        if (!to || !say(game, what)) return false;
        game.talk().ask(to->entity_, answer, game.seconds() + double(kAnswers));
        return true;
    };
    if (mourns(game)) return;
    if (!fighting()) {
        comes_ = 0;
        // One of several sends the others, whoever is alone tells himself.
        if (state_ == State::Search && inState_ > 1.5f && inState_ < 4) comrade(game, kEarshot) ? void(order("squadOrders.orderSearch", "squadResponses.respondPositive")) : void(say(game, "searching.startSearch"));
        return;
    }
    if (limps_ && !calledLimp_) {
        calledLimp_ = true;
        if (say(game, "painAndDeath.injured")) return;
    }
    if (!charging_) calledCharge_ = false;
    if (charging_ && !calledCharge_) {
        calledCharge_ = true;
        if (order("squadOrders.orderCharge", "squadResponses.respondPositive")) return;
    }
    if (reload_ > 0 && order("squadOrders.orderCoveringFire", "squadResponses.respondCovering")) return;
    if (!foe_.alive || foe_.spot) return;
    if (foe_.machine) {
        if (const char* what = foe_.machine->calledOut(); what && sees_) say(game, what);
        return;
    }
    if (!foe_.isPlayer) return;
    const Vec3 to = foe_.feet - motion_.feet;
    const float distance = flatLength(to);
    // How the player moves, seen from here.
    const float nearer = distance > 1 ? -(foe_.velocity.x * to.x + foe_.velocity.y * to.y) / distance : 0;
    if (!sees_ || std::fabs(nearer) < 150) comes_ = 0;
    else comes_ = nearer > 0 ? std::max(comes_, 0.0f) + kLook : std::min(comes_, 0.0f) - kLook;
    if (sees_) {
        if (comes_ > 1 && distance < 500 && say(game, "squadEnemyTracking.enemyCharging")) return;
        if (comes_ > 1.5f && distance < 1200 && say(game, "squadEnemyTracking.enemyAdvancing")) return;
        if (comes_ < -1.5f && say(game, distance > 900 ? "squadEnemyTracking.enemyRetreating" : "squadEnemyTracking.enemyFallingBack")) return;
        // Tells one who does not see him where he is, from where that one stands.
        if (const Bandit* b = comrade(game, kEarshot, true)) {
            const Vec3 d = foe_.feet - b->motion_.feet;
            const float a = std::remainder(yawOf(d) - b->yaw_, 2 * kPi), side = std::fabs(a);
            const char* where = d.z > 120 ? "enemyUpThere" : d.z < -120 ? "enemyDownThere" : side > 2.2f ? "enemyBehind" : side > 0.9f ? (a > 0 ? "enemyOnLeft" : "enemyOnRight") : "enemyOverHere";
            if (say(game, (std::string("squadEnemyTracking.") + where).c_str(), kOften, true)) return;
        }
    } else if (sinceSeen_ > 1 && sinceSeen_ < 3 && say(game, "squadEnemyTracking.enemyInCover", kOften, true)) {
        return;
    }
    const Entity* player = game.world().get(game.world().player());
    if (player && player->actor && player->actor->health < 30 && sees_ && say(game, "misc.winningBattle")) return;
    if (!calledFew_ && felled_ >= 2 && !comrade(game, 2 * kEarshot)) {
        calledFew_ = true;
        if (say(game, "misc.losingBattle")) return;
    }
    if (state_ == State::Chase && flatLength(wish_) > 100) say(game, sees_ ? "individualActions.advancing" : "individualActions.chasing", 0.15f);
}

// Somebody who comes upon a dead comrade goes there and searches about him.
bool Bandit::mourns(Game& game) {
    if (!traits_.minds || sits_ || told_.on || errand_ || gate_ != kNoEntity || !motion_.grounded || (state_ != State::Idle && state_ != State::Search)) return false;
    if (corner_.body && corner_.there > 0) corner_.body = false, say(game, "misc.investigateBody");
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        if (!b->dead() || b->gone_ || b->traits_.clan != traits_.clan || length(b->motion_.feet - motion_.feet) > kFinds) continue;
        const Vec3 to = b->motion_.feet - motion_.feet;
        if (std::fabs(std::remainder(yawOf(to) - yaw_, 2 * kPi)) > halfView_ || std::find(bodies_.begin(), bodies_.end(), b->entity_) != bodies_.end()) continue;
        if (!game.solids().sees(eye(), b->motion_.feet + Vec3{0, 0, 20})) continue;
        bodies_.push_back(b->entity_);
        game.log("finds " + std::to_string(entity_) + " " + std::to_string(b->entity_));
        say(game, "misc.findDeadBody");
        if (!searching(game)) return true;
        lastKnown_ = b->motion_.feet;
        if (state_ == State::Idle) enter(game, State::Search);
        looked_ = true;
        corner_ = {b->entity_, b->motion_.feet, yawOf(to), 0.8f, 0, 0, true};
        path_.points.clear(), repath_ = 0;
        return true;
    }
    return false;
}

}  // namespace rage::game
