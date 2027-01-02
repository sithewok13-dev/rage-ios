#include "engine/game/play/legend.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

void LegendRules::read(const Field* scoring, const Field* challenge) {
    const auto number = [&](const char* key, double otherwise, double most) { return scoring ? std::clamp(scoring->number(key, otherwise), 0.0, most) : otherwise; };
    int i = 0;
    for (const char* key : {"edit.events.doubleKill", "edit.events.tripleKill", "edit.events.quadKill", "edit.events.killingSpree"}) several[i] = int(number(key, several[i], 1e5)), ++i;
    covert = float(number("edit.multiplier.covertPoints", double(covert), 1e5)), brutal = float(number("edit.multiplier.brutalPoints", double(brutal), 1e5));
    harm = float(number("edit.multiplier.takenNormalDamageScale", double(harm), 1e3));
    if (scoring) fall = float(std::clamp(-scoring->number("edit.multiplier.incapacitatePoints", -double(fall)), 0.0, 1e6));
    perLevel = std::max(1.0f, float(number("edit.multiplierPointsPerLevel", double(perLevel), 1e6)));
    most = float(number("edit.maxMultiplierPoints", double(most), 1e6));
    if (scoring)
        if (const std::vector<const Field*> table = scoring->list("edit.multiplier.takenDamageTable"); !table.empty()) {
            hits.clear();
            for (const Field* f : table) hits.push_back({int(std::clamp(f->number("numTimesHit"), 0.0, 1e6)), float(std::clamp(f->number("multiplier"), 0.0, 1e3))});
            std::stable_sort(hits.begin(), hits.end(), [](const Hits& a, const Hits& b) { return a.times < b.times; });
        }
    if (challenge) {
        ranks.clear();
        for (const Field* f : challenge->list("scoreRating")) ranks.push_back({int(std::clamp(f->number("points"), 0.0, 1e9)), f->text("rating")});
        std::stable_sort(ranks.begin(), ranks.end(), [](const Rank& a, const Rank& b) { return a.points < b.points; });
    }
}

int LegendScore::factor() const { return 1 + int(pushed_ / rules_.perLevel); }

void LegendScore::push(float points) {
    const int before = factor();
    pushed_ = std::clamp(pushed_ + points, 0.0f, rules_.most);
    if (factor() != before) deeds_.push_back(factor() > before ? Deed::Up : Deed::Down);
}

void LegendScore::tick(float seconds) { since_ = std::min(since_ + std::max(0.0f, seconds), 1e6f); }

void LegendScore::killed(const Kill& kill) {
    row_ = since_ <= rules_.within ? row_ + 1 : 1;
    since_ = 0, hits_ = 0, ++kills_;
    int worth = kill.boss ? rules_.boss : kill.head ? rules_.head : rules_.kill;
    if (kill.head) ++heads_, deeds_.push_back(Deed::Head);
    if (row_ > 1) {
        const int step = std::min(row_, 5) - 2;
        if (row_ == 2) ++several_;
        // Each of them adds to the one before, and after the fifth there is nothing more to add.
        if (row_ <= 5) worth += rules_.several[step], deeds_.push_back(Deed(int(Deed::Double) + step));
    }
    points_ = int(std::min(int64_t(points_) + int64_t(worth) * factor(), int64_t(1000000000)));
    if (kill.covert) deeds_.push_back(Deed::Covert);
    if (kill.brutal) deeds_.push_back(Deed::Brutal);
    push(float(worth) + (kill.covert ? rules_.covert : 0) + (kill.brutal ? rules_.brutal : 0));
}

void LegendScore::hurt(float damage) {
    if (!(damage > 0)) return;
    ++hits_;
    float factor = rules_.hits.empty() ? 1 : 0;
    for (const LegendRules::Hits& h : rules_.hits)
        if (hits_ >= h.times) factor = h.factor;
    push(-std::min(damage, 1e4f) * rules_.harm * factor);
}

void LegendScore::fell() { ++falls_, row_ = 0, push(-rules_.fall); }

const LegendRules::Rank* LegendScore::rank() const {
    const LegendRules::Rank* best = nullptr;
    for (const LegendRules::Rank& r : rules_.ranks)
        if (points_ >= r.points) best = &r;
    return best;
}

std::string clockText(double seconds) {
    const int64_t s = seconds > 0 ? int64_t(std::ceil(std::min(seconds, 1e6))) : 0;
    const std::string rest = std::to_string(s % 60);
    return std::to_string(s / 60) + (rest.size() < 2 ? ":0" : ":") + rest;
}

}  // namespace rage::game
