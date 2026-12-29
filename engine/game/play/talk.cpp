#include "engine/game/play/talk.h"

#include <algorithm>

namespace rage::game {

namespace {
constexpr double kStale = 3;       // an answer that nobody waits for any more
constexpr size_t kAnswers = 8;
}  // namespace

bool Talk::free(const std::string& clan, const std::string& event, double now, int priority) const {
    const auto c = clans_.find(clan);
    if (c == clans_.end()) return true;
    if (c->second.until > now && priority <= c->second.priority) return false;
    const auto next = c->second.next.find(event);
    return next == c->second.next.end() || now >= next->second;
}

void Talk::said(const std::string& clan, const std::string& event, double now, double lasts, double wait, int priority) {
    Clan& c = clans_[clan];
    if (lasts > 0) c.until = now + lasts, c.priority = priority;
    c.next[event] = now + wait;
}

void Talk::ask(EntityId whom, const char* answer, double at) {
    if (answers_.size() < kAnswers) answers_.push_back({whom, answer, at});
}

const char* Talk::answer(EntityId who, const std::string& clan, double now) {
    answers_.erase(std::remove_if(answers_.begin(), answers_.end(), [&](const Answer& a) { return now > a.at + kStale; }), answers_.end());
    if (const auto c = clans_.find(clan); c != clans_.end() && c->second.until > now) return nullptr;
    const auto a = std::find_if(answers_.begin(), answers_.end(), [&](const Answer& x) { return x.whom == who && now >= x.at; });
    if (a == answers_.end()) return nullptr;
    const char* event = a->event;
    answers_.erase(a);
    return event;
}

}  // namespace rage::game
