#include "engine/game/play/heavy_brute.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

Brute::Brute(const char* name, BruteTable table, ClipSeconds clips) : name_(name), table_(std::move(table)), clips_(std::move(clips)) {
    // Only what the model can show.
    auto drop = [&](std::string& clip) {
        if (!clip.empty() && clips_(clip) <= 0) clip.clear();
    };
    auto& a = table_.attacks;
    a.erase(std::remove_if(a.begin(), a.end(), [&](const BruteTable::Attack& x) { return clips_(x.clip) <= 0; }), a.end());
    auto& r = table_.rages;
    r.erase(std::remove_if(r.begin(), r.end(), [&](const std::string& x) { return clips_(x) <= 0; }), r.end());
    for (std::string* s : {&table_.shoot, &table_.into, &table_.cycle, &table_.out, &table_.dodgeLeft, &table_.dodgeRight}) drop(*s);
    turnRate = table_.turnRate, order_.late = table_.late;
}

void Brute::calm() {
    doing_ = Doing::Nothing, awake_ = false;
    pain_ = 0, stagger_.clear();
    order_.what = KindOrder::Do::AsUsual, order_.fire = false;
}

void Brute::hurt(float damage, bool front, const std::string& part, bool blast) {
    pain_ += damage * (blast ? 1.5f : 1);
    if (pain_ < table_.staggerShare || staggerWait_ > 0 || doing_ == Doing::Stagger) return;
    const std::string& before = front ? table_.staggerFront : table_.staggerBack;
    if (before.empty()) return;
    // The parts of a machine or a mutant have names of their own; the head will do for any.
    for (const std::string& p : {part, std::string("gut"), std::string("head")})
        if (!p.empty() && clips_(before + p) > 0) return void(stagger_ = before + p);
}

void Brute::perform(Doing what, const std::string& clip, bool travels, float turn, bool loop) {
    doing_ = what, in_ = 0, shot_ = false;
    ++order_.serial;
    order_.what = KindOrder::Do::Perform, order_.clip = clip, order_.loop = loop, order_.travels = travels, order_.turn = turn;
    order_.blow = order_.reach = 0;
}

const KindOrder& Brute::decide(const KindSight& s, std::mt19937& rng) {
    order_.fire = false, order_.spread = 0;
    if (!awake_) {
        // Nothing heavy in the first moment, and the rage is saved for later.
        awake_ = true;
        rageWait_ = between(table_.rageLeast, table_.rageMost, rng);
        fireWait_ = between(0.4f, 1, rng);
        for (BruteTable::Attack& a : table_.attacks) a.wait = std::min(a.waitLeast, 1.5f);
    }
    in_ += s.dt;
    for (float* w : {&fireWait_, &rageWait_, &staggerWait_, &dodgeWait_, &breath_, &sideFor_}) *w = std::max(0.0f, *w - s.dt);
    for (BruteTable::Attack& a : table_.attacks) a.wait = std::max(0.0f, a.wait - s.dt);

    if (!stagger_.empty()) {
        perform(Doing::Stagger, stagger_, true, 0);
        stagger_.clear(), pain_ = 0, staggerWait_ = table_.staggerWait;
        fireWait_ = std::max(fireWait_, 0.5f);
        return order_;
    }
    switch (doing_) {
    case Doing::Nothing: break;
    case Doing::Shoot:
        order_.turn = shot_ ? 0.2f : 1;
        if (!shot_ && (s.shots > 0 || in_ >= table_.shootAt)) order_.fire = shot_ = true, order_.spread = table_.narrow;
        if (!s.done) return order_;
        fireWait_ = between(table_.restLeast, table_.restMost, rng);
        break;
    case Doing::Into:
        if (!s.done) return order_;
        perform(Doing::Cycle, table_.cycle, false, 0.6f, true);
        burstFor_ = between(table_.burstLeast, table_.burstMost, rng), sinceShot_ = table_.interval;
        return order_;
    case Doing::Cycle:
        burst(s);
        if (in_ < burstFor_ && s.unseen < 0.8f) return order_;
        order_.fire = false;
        fireWait_ = between(table_.restLeast, table_.restMost, rng);
        if (table_.out.empty()) break;
        perform(Doing::Out, table_.out, true, 0.5f);
        return order_;
    default:
        if (!s.done) return order_;
        if (doing_ == Doing::Attack) breath_ = between(table_.breathLeast, table_.breathMost, rng);
    }
    if (doing_ != Doing::Nothing && doing_ != Doing::Cycle) in_ = 0;
    doing_ = Doing::Nothing;
    order_.blow = order_.reach = 0, order_.loop = order_.travels = false, order_.turn = 1;

    if (attack(s, rng)) return order_;
    if (!table_.rages.empty() && rageWait_ <= 0 && s.sees && s.distance > 250) {
        rageWait_ = between(table_.rageLeast, table_.rageMost, rng);
        perform(Doing::Rage, table_.rages[rng() % table_.rages.size()], false, 0.3f);
        return order_;
    }
    const bool aims = s.sees && s.mayFire && s.distance <= table_.range && s.distance >= table_.least && std::fabs(s.angle) < 0.3f;
    if (aims && fireWait_ <= 0) {
        if (!table_.shoot.empty())
            return perform(Doing::Shoot, table_.shoot, false, 1), order_;
        if (!table_.cycle.empty() && !table_.into.empty())
            return perform(Doing::Into, table_.into, true, 1), order_;
        if (!table_.cycle.empty()) {
            perform(Doing::Cycle, table_.cycle, false, 0.6f, true);
            burstFor_ = between(table_.burstLeast, table_.burstMost, rng), sinceShot_ = table_.interval;
            return order_;
        }
    }
    move(s, rng);
    // One that fires on its feet does so whatever it does with them.
    if (table_.range > 0 && table_.shoot.empty() && table_.cycle.empty()) {
        if (burstFor_ > 0) {
            burst(s);
            if (in_ >= burstFor_ || s.unseen > 0.8f) burstFor_ = 0, fireWait_ = between(table_.restLeast, table_.restMost, rng);
        } else if (aims && fireWait_ <= 0) {
            burstFor_ = between(table_.burstLeast, table_.burstMost, rng), in_ = 0, sinceShot_ = table_.interval;
        }
    }
    return order_;
}

// The first shots of a burst go wide: time to get out of the way.
void Brute::burst(const KindSight& s) {
    order_.spread = table_.wide + (table_.narrow - table_.wide) * std::min(1.0f, in_ / std::max(0.01f, table_.settle));
    // Twenty rounds a second that all hit would be the end within one: from close by it sprays.
    if (table_.stray > 0) order_.spread = std::max(order_.spread, std::atan2(table_.stray, std::max(1.0f, s.distance)) * 180 / kPi);
    sinceShot_ += s.dt;
    if (sinceShot_ + 1e-4f < table_.interval) return;
    sinceShot_ = std::min(sinceShot_ - table_.interval, table_.interval);
    order_.fire = s.unseen < 0.5f && std::fabs(s.angle) < 0.5f;
}

bool Brute::attack(const KindSight& s, std::mt19937& rng) {
    if (std::fabs(s.rise) > 100 || s.unseen > 1) return false;
    if (dodgeWait_ <= 0 && table_.dodgeChance > 0 && s.sees && s.distance < 700) {
        dodgeWait_ = between(table_.dodgeLeastWait, table_.dodgeMostWait, rng);
        const std::string& clip = rng() % 2 ? table_.dodgeLeft : table_.dodgeRight;
        if (!clip.empty() && between(0, 1, rng) < table_.dodgeChance) return perform(Doing::Dodge, clip, true, 1), true;
    }
    if (breath_ > 0) return false;
    float all = 0;
    auto fits = [&](const BruteTable::Attack& a) {
        return a.wait <= 0 && s.distance >= a.least && s.distance <= a.most && s.angle >= a.from && s.angle <= a.to && (!a.straight || s.straight);
    };
    for (const BruteTable::Attack& a : table_.attacks)
        if (fits(a)) all += a.weight;
    if (all <= 0) return false;
    float pick = between(0, all, rng);
    for (BruteTable::Attack& a : table_.attacks) {
        if (!fits(a) || (pick -= a.weight) > 0) continue;
        a.wait = between(a.waitLeast, a.waitMost, rng);
        perform(Doing::Attack, a.clip, a.travels, a.turn);
        order_.blow = a.damage, order_.reach = a.reach;
        return true;
    }
    return false;
}

void Brute::move(const KindSight& s, std::mt19937& rng) {
    order_.side = 0;
    const float wants = table_.range > 0 ? table_.far_ : 60;
    if (!s.sees || s.distance > wants) {
        order_.what = KindOrder::Do::Approach;
    } else if (table_.backsOff && s.distance < table_.near_) {
        order_.what = KindOrder::Do::BackOff;
    } else if (table_.circles) {
        if (sideFor_ <= 0) sideFor_ = between(1, 2.5f, rng), side_ = rng() % 3 == 0 ? 0 : rng() % 2 ? 1 : -1;
        order_.what = side_ ? KindOrder::Do::Circle : KindOrder::Do::Stand, order_.side = side_;
    } else {
        // Those with a mind to hit keep coming.
        order_.what = table_.near_ < 250 && s.distance > std::max(80.0f, table_.near_) ? KindOrder::Do::Approach : KindOrder::Do::Stand;
    }
}

}  // namespace rage::game
