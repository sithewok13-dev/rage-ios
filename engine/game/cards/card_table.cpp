#include "engine/game/cards/card_table.h"

#include <algorithm>

namespace rage::game {

using Type = CardMatch::Event::Type;
using Kind = CardMatch::Choice::Kind;
using Result = CardMatch::Result;

namespace {

constexpr int kUnknown = -2;
constexpr int kTrials = 100;

// Seconds that an event stays, so that everybody can follow.
float lasts(Type t) {
    switch (t) {
        case Type::Turn: return 0.5f;
        case Type::Laid: return 0.3f;
        case Type::Exploded: return 0.8f;
        case Type::Attacked: return 0.6f;
        case Type::Hurt:
        case Type::Healed: return 0.45f;
        case Type::Dodged:
        case Type::Stunned:
        case Type::Missed: return 0.6f;
        case Type::Covered: return 0.4f;
        case Type::Died: return 0.5f;
        case Type::Over: return 0.8f;
    }
    return 0.5f;
}

}  // namespace

CardTable::CardTable(std::vector<CardDef> owned, std::vector<DeckDef> decks, std::vector<std::vector<CardDef>> theirCards, Purse purse, uint32_t seed, const Decks& saved)
    : owned_(std::move(owned)), opponents_(std::move(decks)), theirs_(std::move(theirCards)), purse_(std::move(purse)), rng_(seed), chances_(opponents_.size(), kUnknown) {
    theirs_.resize(opponents_.size());
    std::stable_sort(owned_.begin(), owned_.end(), [](const CardDef& a, const CardDef& b) { return a.points > b.points; });
    // There is one of each; and what the player no longer has is not in his decks either.
    for (size_t i = owned_.size(); i-- > 0;)
        if (std::any_of(owned_.begin(), owned_.begin() + std::ptrdiff_t(i), [&](const CardDef& c) { return c.name == owned_[i].name; })) owned_.erase(owned_.begin() + std::ptrdiff_t(i));
    for (int d = 0; d < 3; ++d) {
        plans_[size_t(d)] = DeckPlan(deckPoints(d));
        for (const std::string& name : saved[size_t(d)])
            for (const CardDef& c : owned_)
                if (c.name == name) plans_[size_t(d)].add(c);
        if (plans_[size_t(d)].cards().empty()) plans_[size_t(d)].fill(owned_);
    }
}

bool CardTable::affordable(size_t which) const { return which < opponents_.size() && purse_.money && purse_.money() >= opponents_[which].cost; }

bool CardTable::choose(size_t which) {
    if (stage_ != Stage::Opponent || which >= opponents_.size()) return false;
    chosen_ = which;
    stage_ = Stage::Deck;
    return true;
}

int CardTable::chance(size_t which) {
    if (which >= opponents_.size()) return -1;
    int& known = chances_[which];
    if (known != kUnknown) return known;
    const int hard = levelOf(which);
    const std::vector<CardDef>& mine = plans_[size_t(hard)].cards();
    if (mine.empty()) return known = -1;
    int won = 0;
    for (int i = 0; i < kTrials; ++i) {
        // The same games every time: the number must not jump about by itself.
        const uint32_t seed = uint32_t(i) * 7919 + 1;
        CardMatch m(mine, easedDeck(theirs_[which], hard, owned_, mine.size(), seed), seed);
        while (m.result() == Result::Running) m.play(m.advise(m.side() == kMe ? 2 : hard));
        won += m.result() == Result::Won;
    }
    return known = won * 100 / kTrials;
}

void CardTable::changed() {
    for (size_t i = 0; i < opponents_.size(); ++i)
        if (levelOf(i) == difficulty()) chances_[i] = kUnknown;
}

DeckPlan::Refusal CardTable::toggle(size_t card) {
    if (stage_ != Stage::Deck || card >= owned_.size()) return DeckPlan::Refusal::Full;
    DeckPlan& plan = plans_[size_t(difficulty())];
    const CardDef& c = owned_[card];
    if (!plan.remove(c.name)) {
        if (const DeckPlan::Refusal no = plan.check(c); no != DeckPlan::Refusal::None) return no;
        plan.add(c);
    }
    changed();
    return DeckPlan::Refusal::None;
}

void CardTable::fill() {
    if (stage_ == Stage::Deck) plans_[size_t(difficulty())].fill(owned_), changed();
}

void CardTable::clear() {
    if (stage_ == Stage::Deck) plans_[size_t(difficulty())].clear(), changed();
}

CardTable::Trouble CardTable::trouble() const { return deck().cards().empty() ? Trouble::NoCards : !affordable(chosen_) ? Trouble::NoMoney : Trouble::None; }

bool CardTable::deal() {
    if (stage_ != Stage::Deck || opponents_.empty() || trouble() != Trouble::None) return false;
    stake_ = opponent().cost, won_ = 0;
    if (stake_ > 0 && purse_.give) purse_.give(-stake_);
    known_.clear();
    const uint32_t cut = uint32_t(rng_());
    const std::vector<CardDef> theirs = easedDeck(theirs_[chosen_], difficulty(), owned_, deck().cards().size(), cut);
    for (const std::vector<CardDef>* cards : {&deck().cards(), &theirs})
        for (const CardDef& c : *cards) known_[c.name] = c;
    shown_ = {};
    waiting_ = {int(deck().cards().size()), int(theirs.size())};
    coming_.clear(), begun_.clear(), now_.reset();
    round_ = 0;
    match_.emplace(deck().cards(), theirs, uint32_t(rng_()));
    stage_ = Stage::Match;
    collect();
    return true;
}

bool CardTable::back() {
    switch (stage_) {
        case Stage::Opponent: return false;
        case Stage::Match: giveUp(); return true;
        case Stage::Deck:
        case Stage::Over: stage_ = Stage::Opponent; return true;
    }
    return false;
}

CardTable::Decks CardTable::saved() const {
    Decks d;
    for (size_t i = 0; i < d.size(); ++i) d[i] = plans_[i].names();
    return d;
}

int CardTable::acting() const {
    return stage_ == Stage::Match && !now_ && coming_.empty() && match_->result() == Result::Running && match_->side() == kMe ? match_->place() : -1;
}

std::vector<CardMatch::Choice> CardTable::choices() const { return acting() < 0 ? std::vector<CardMatch::Choice>() : match_->choices(); }

bool CardTable::act(const CardMatch::Choice& choice) {
    if (acting() < 0 || !match_->play(choice)) return false;
    collect();
    return true;
}

bool CardTable::point(int side, int place) {
    const int me = acting();
    if (me < 0) return false;
    for (const CardMatch::Choice& c : choices()) {
        const bool that = c.kind == Kind::Attack ? side == kThem && (c.target < 0 ? at(kThem, std::clamp(place, 0, kCardPlaces - 1)).card != nullptr : c.target == place)
                          : c.kind == Kind::Heal ? side == kMe && c.target == place
                                                 : side == kMe && place == me;
        if (that) return act(c);
    }
    return false;
}

void CardTable::giveUp() {
    if (stage_ != Stage::Match) return;
    match_->giveUp();
    coming_.clear(), now_.reset();
    match_->takeEvents();
    finish();
}

bool CardTable::again() {
    if (stage_ != Stage::Over) return false;
    stage_ = Stage::Deck;
    return true;
}

void CardTable::collect() {
    for (CardMatch::Event& e : match_->takeEvents()) coming_.push_back(std::move(e));
}

void CardTable::show(const CardMatch::Event& e) {
    Shown& s = shown_[size_t(e.side)][size_t(e.place)];
    switch (e.type) {
        case Type::Turn: round_ = e.value; break;
        case Type::Laid: {
            const auto it = known_.find(e.card);
            if (it == known_.end()) break;
            s = {&it->second, it->second.health, it->second.health, it->second.damage, false, false};
            int& left = waiting_[size_t(e.side)];
            left = std::max(0, left - 1);
            break;
        }
        case Type::Hurt: s.health = std::max(0, s.health - e.value); break;
        case Type::Healed: s.health = std::min(s.most, s.health + e.value); break;
        case Type::Stunned: s.stunned = true; break;
        case Type::Missed: s.stunned = false; break;
        case Type::Attacked: s.covered = false; break;
        case Type::Covered: s.covered = true; break;
        case Type::Died: s = {}; break;
        case Type::Exploded:
        case Type::Dodged:
        case Type::Over: break;
    }
}

void CardTable::agree() {
    for (int side = 0; side < 2; ++side) {
        waiting_[size_t(side)] = match_->waiting(side);
        for (int i = 0; i < kCardPlaces; ++i) {
            Shown& s = shown_[size_t(side)][size_t(i)];
            s = {};
            const auto& c = match_->at(side, i);
            const auto it = c ? known_.find(c->def.name) : known_.end();
            if (it != known_.end()) s = {&it->second, c->health, c->most, match_->damageOf(side, i), c->covered, c->stunned};
        }
    }
}

void CardTable::finish() {
    agree();
    won_ = match_->result() == Result::Won ? 2 * stake_ : match_->result() == Result::Tied ? stake_ : 0;
    if (won_ > 0 && purse_.give) purse_.give(won_);
    stage_ = Stage::Over;
}

void CardTable::step(float seconds) {
    if (stage_ != Stage::Match) return;
    if (now_ && (left_ -= seconds) > 0) return;
    now_.reset();
    if (coming_.empty()) {
        if (match_->result() != Result::Running) return finish();
        agree();
        if (match_->side() == kMe) return;
        match_->play(match_->advise(difficulty()));
        collect();
    }
    if (coming_.empty()) return;
    now_ = std::move(coming_.front());
    coming_.pop_front();
    left_ = length_ = lasts(now_->type);
    show(*now_);
    begun_.push_back(*now_);
}

std::string CardTable::attackKind(int side, int place) const {
    if (side < 0 || side > 1 || place < 0 || place >= kCardPlaces) return {};
    const CardDef* c = at(side, place).card;
    return c ? c->kind : std::string();
}

}  // namespace rage::game
