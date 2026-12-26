#include "engine/game/cards/card_match.h"

#include <algorithm>
#include <utility>

namespace rage::game {

using Attack = CardDef::Attack;
using Special = CardDef::Special;

CardMatch::CardMatch(std::vector<CardDef> mine, std::vector<CardDef> theirs, uint32_t seed, int first)
    : decks_{std::move(mine), std::move(theirs)}, rng_(seed), first_(first == kMe || first == kThem ? first : int(rng_() >> 31)) {
    // Not std::shuffle: that differs from one library to the next.
    for (auto& d : decks_)
        for (size_t i = d.size(); i > 1; --i) std::swap(d[i - 1], d[rng_() % i]);
    for (const int side : {first_, 1 - first_}) {
        // Explosives would find nobody yet, so those that would be dealt now come right after.
        auto& d = decks_[size_t(side)];
        std::vector<CardDef> opening;
        for (size_t i = d.size(); i-- > 0 && opening.size() < size_t(kCardPlaces);)
            if (!d[i].explosive()) opening.push_back(std::move(d[i])), d.erase(d.begin() + std::ptrdiff_t(i));
        for (size_t i = 0; i < opening.size(); ++i) {
            put(side, int(i), std::move(opening[i]));
            table_[size_t(side)][i]->covered = side != first_;
        }
    }
    if (!finished()) begin(first_);
}

int CardMatch::boost(int side, int place, bool health) const {
    const Side& s = table_[size_t(side)];
    int sum = 0;
    for (int i = 0; i < kCardPlaces; ++i) {
        if (i == place || !s[size_t(i)] || !s[size_t(place)]) continue;
        const CardDef& by = s[size_t(i)]->def;
        if (by.special != Special::BoostBoth && by.special != (health ? Special::BoostHealth : Special::BoostDamage)) continue;
        if (by.boosted == s[size_t(place)]->def.faction) sum += by.value;
    }
    return sum;
}

int CardMatch::damageOf(int side, int place) const {
    const auto& c = at(side, place);
    return c && c->def.attack != Attack::None ? c->def.damage + boost(side, place, false) : 0;
}

void CardMatch::settle() {
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kCardPlaces; ++i) {
            auto& c = table_[size_t(side)][size_t(i)];
            if (!c) continue;
            const int most = c->def.health + boost(side, i, true);
            if (most > c->most) c->health += most - c->most;
            c->most = most;
            c->health = std::min(c->health, most);
        }
}

void CardMatch::bury() {
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kCardPlaces; ++i) {
            auto& c = table_[size_t(side)][size_t(i)];
            if (!c || c->health > 0) continue;
            tell(Event::Type::Died, side, i);
            c.reset();
        }
    settle();
}

void CardMatch::hurt(int side, int place, int damage, bool mayDodge) {
    auto& c = table_[size_t(side)][size_t(place)];
    if (!c || c->health <= 0 || damage <= 0) return;
    if (mayDodge && c->def.special == Special::Dodge && chance(kDodgePercent)) return tell(Event::Type::Dodged, side, place);
    if (c->def.special == Special::Armor) damage -= c->def.value;
    if (c->covered) damage = (damage + 1) / 2;
    damage = std::clamp(damage, 0, c->health);
    c->health -= damage;
    if (damage > 0) quiet_ = 0;
    tell(Event::Type::Hurt, side, place, -1, damage);
}

void CardMatch::heal(int side, int place, int by) {
    auto& c = table_[size_t(side)][size_t(place)];
    if (!c || c->health <= 0) return;
    by = std::min(by, c->most - c->health);
    if (by <= 0) return;
    c->health += by;
    tell(Event::Type::Healed, side, place, -1, by);
}

void CardMatch::put(int side, int place, CardDef def) {
    Card c;
    c.health = c.most = def.health;
    c.def = std::move(def);
    table_[size_t(side)][size_t(place)] = std::move(c);
    tell(Event::Type::Laid, side, place);
    events_.back().card = table_[size_t(side)][size_t(place)]->def.name;
    settle();
}

void CardMatch::lay(int side) {
    auto& deck = decks_[size_t(side)];
    for (int i = 0; i < kCardPlaces; ++i) {
        auto& slot = table_[size_t(side)][size_t(i)];
        while (!slot && !deck.empty()) {
            CardDef card = std::move(deck.back());
            deck.pop_back();
            put(side, i, std::move(card));
            if (!slot->def.explosive()) break;
            const CardDef def = slot->def;
            tell(Event::Type::Exploded, side, i);
            for (int t = 0; t < kCardPlaces; ++t) {
                const auto& other = at(1 - side, t);
                if (!other || (def.special == Special::ExplodeVehicles && !other->def.vehicle()) || (def.special == Special::ExplodeMachines && !other->def.machine)) continue;
                hurt(1 - side, t, def.value, false);
            }
            slot->health = 0;
            bury();
        }
    }
}

bool CardMatch::finished() {
    if (result_ != Result::Running) return true;
    const auto out = [&](int side) {
        return decks_[size_t(side)].empty() && std::none_of(table_[size_t(side)].begin(), table_[size_t(side)].end(), [](const auto& c) { return c.has_value(); });
    };
    const bool me = out(kMe), them = out(kThem);
    if (me || them) result_ = me && them ? Result::Tied : them ? Result::Won : Result::Lost;
    else if (quiet_ > kIdleRounds || round_ > kMostRounds) result_ = Result::Tied;
    if (result_ == Result::Running) return false;
    tell(Event::Type::Over, 0, 0);
    return true;
}

void CardMatch::begin(int side) {
    side_ = side;
    place_ = -1;
    if (side == first_) ++round_, ++quiet_;
    if (finished()) return;
    tell(Event::Type::Turn, side, 0, -1, round_);
    lay(side);
    if (!finished()) next();
}

void CardMatch::next() {
    // A side whose cards are all stunned or gone passes, so this may go around more than once; begin() counts the
    // rounds, which ends it.
    for (int i = place_ + 1; i < kCardPlaces; ++i) {
        auto& c = table_[size_t(side_)][size_t(i)];
        if (!c) continue;
        c->covered = false;
        if (c->stunned) {
            c->stunned = false;
            tell(Event::Type::Missed, side_, i);
            continue;
        }
        place_ = i;
        return;
    }
    begin(1 - side_);
}

std::vector<CardMatch::Choice> CardMatch::choices() const {
    std::vector<Choice> out;
    if (result_ != Result::Running || place_ < 0) return out;
    const auto& me = at(side_, place_);
    if (!me) return out;
    const int other = 1 - side_;
    bool any = false, vehicles = false;
    for (int i = 0; i < kCardPlaces; ++i)
        if (at(other, i)) any = true, vehicles |= at(other, i)->def.vehicle();
    if (me->def.attack == Attack::Across && at(other, place_)) out.push_back({Choice::Kind::Attack, place_});
    if (me->def.attack == Attack::All && any) out.push_back({Choice::Kind::Attack, -1});
    for (int i = 0; i < kCardPlaces; ++i) {
        if (me->def.attack == Attack::Choose && at(other, i) && (!vehicles || at(other, i)->def.vehicle())) out.push_back({Choice::Kind::Attack, i});
        const auto& friendly = at(side_, i);
        if (me->def.heal > 0 && i != place_ && friendly && friendly->def.heal == 0 && friendly->health < friendly->most) out.push_back({Choice::Kind::Heal, i});
    }
    // The explanation lets healers take cover at any time.
    if (out.empty() || me->def.heal > 0) out.push_back({Choice::Kind::Cover, -1});
    return out;
}

bool CardMatch::play(const Choice& choice) {
    const std::vector<Choice> all = choices();
    if (std::find(all.begin(), all.end(), choice) == all.end()) return false;
    Card& me = *table_[size_t(side_)][size_t(place_)];
    const int other = 1 - side_;
    switch (choice.kind) {
        case Choice::Kind::Cover:
            me.covered = true;
            tell(Event::Type::Covered, side_, place_);
            break;
        case Choice::Kind::Heal:
            heal(side_, choice.target, me.def.heal);
            break;
        case Choice::Kind::Attack: {
            const int damage = damageOf(side_, place_);
            tell(Event::Type::Attacked, side_, place_, choice.target);
            for (int i = 0; i < kCardPlaces; ++i) {
                if (!at(other, i) || (choice.target >= 0 && i != choice.target)) continue;
                const int before = at(other, i)->health;
                hurt(other, i, damage, true);
                auto& hit = table_[size_t(other)][size_t(i)];
                if (me.def.special == Special::Stun && hit->health > 0 && hit->health < before && !hit->stunned && chance(kStunPercent)) {
                    hit->stunned = true;
                    tell(Event::Type::Stunned, other, i);
                }
            }
            if (me.def.special == Special::Splash)
                for (const int i : {choice.target - 1, choice.target + 1})
                    if (i >= 0 && i < kCardPlaces) hurt(other, i, me.def.value, false);
            if (me.def.special == Special::HealAll)
                for (int i = 0; i < kCardPlaces; ++i) heal(side_, i, me.def.value);
            break;
        }
    }
    bury();
    if (!finished()) next();
    return true;
}

void CardMatch::giveUp() {
    if (result_ != Result::Running) return;
    result_ = Result::Lost;
    tell(Event::Type::Over, 0, 0);
}

CardMatch::Choice CardMatch::advise(int difficulty) {
    const std::vector<Choice> all = choices();
    if (all.empty()) return {};
    const auto any = [&] { return all[rng_() % all.size()]; };
    // Guesses: how often the easier opponents do not think, and that targetRandom means just that.
    if (at(side_, place_)->def.careless && difficulty < 2) return any();
    if (chance(difficulty <= 0 ? 50 : difficulty == 1 ? 20 : 0)) return any();
    const int damage = damageOf(side_, place_), other = 1 - side_;
    // What a card does in a turn, roughly in points of health.
    const auto threat = [&](int side, int place) {
        const Card& c = *at(side, place);
        const auto& foes = table_[size_t(1 - side)];
        const int hits = c.def.attack == Attack::All ? int(std::count_if(foes.begin(), foes.end(), [](const auto& f) { return f.has_value(); })) : 1;
        return 1 + damageOf(side, place) * hits + c.def.heal + (c.def.boosted.empty() ? 0 : 2 * c.def.value);
    };
    const auto worth = [&](const Choice& c) {
        if (c.kind == Choice::Kind::Cover) return 0;
        if (c.kind == Choice::Kind::Heal) return threat(side_, c.target) * std::min(at(side_, place_)->def.heal, at(side_, c.target)->most - at(side_, c.target)->health);
        if (c.target < 0) return 1;  // it has nothing else to choose
        const Card& t = *at(other, c.target);
        // The sooner something dangerous is gone the better.
        const int blow = std::max(1, (std::max(0, damage - (t.def.special == Special::Armor ? t.def.value : 0)) + (t.covered ? 1 : 0)) / (t.covered ? 2 : 1));
        return threat(other, c.target) * 100 / ((t.health + blow - 1) / blow) + 1;
    };
    return *std::max_element(all.begin(), all.end(), [&](const Choice& a, const Choice& b) { return worth(a) < worth(b); });
}

}  // namespace rage::game
