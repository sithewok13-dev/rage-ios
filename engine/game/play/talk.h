// What fighters call to each other: whose turn it is, how long until a line comes again, and who is to answer.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

class Talk {
public:
    // Whether a line of a clan may be said now. `clan` is the declaration of its voices.
    bool free(const std::string& clan, const std::string& event, double now, int priority) const;
    void said(const std::string& clan, const std::string& event, double now, double lasts, double wait, int priority);
    // Somebody is spoken to and answers after a moment.
    void ask(EntityId whom, const char* answer, double at);
    // The answer that is due from him, or null; not while somebody of his clan speaks.
    const char* answer(EntityId who, const std::string& clan, double now);
    void clear() { *this = {}; }

private:
    struct Clan {
        double until = 0;  // somebody speaks
        int priority = 0;
        std::map<std::string, double> next;  // when a line may come again
    };
    struct Answer {
        EntityId whom;
        const char* event;
        double at;
    };
    std::map<std::string, Clan> clans_;
    std::vector<Answer> answers_;
};

}  // namespace rage::game
