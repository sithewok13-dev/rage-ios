// What somebody has to say and to offer: an "aiplayerinteraction" decl.
#pragma once
#include <set>
#include <string>
#include <vector>

#include "engine/game/world/jobs.h"

namespace rage::game {

struct Interaction {
    struct Condition {
        enum class Kind : uint8_t { Job, Item, GameState, Always, Never } kind = Kind::Never;
        std::string decl;
        JobState need = JobState::Completed;  // for jobs: that far at least
        bool holds(const JobLog& jobs, const PlayerQuery& player) const;
    };
    std::string name;
    std::string approachVo;  // voiceover decls, as are the other ...Vo; often empty
    std::string messageVo;
    bool messageOnce = true;  // the message is over once it has been heard
    std::string job;          // offered, followed and paid here
    bool late = false;        // still paid when the time in which it is offered is over, see markElsewhere
    bool elsewhere = false;   // but paid by somebody else, see markElsewhere
    std::string offerVo, endVo, byeVo, progressVo, completeVo;
    std::string trigger;      // entity to activate after the message
    std::string gameState;    // a gamestateint that is 1 from then on
    bool noShop = false;      // a merchant does not trade now
    bool finishes = false;    // says it to the end also when the player goes away
    // Things to choose one of, for nothing; then `outfitJob` is ready to be turned in.
    struct Outfit {
        std::string item, responseVo;
    };
    std::vector<Outfit> outfits;
    std::string outfitJob;
    std::vector<std::string> circuits;  // racecircuit decls: he has races
    std::vector<std::string> errands;   // jobs, offered one after the other like those on a board
    std::vector<std::string> again;     // jobs that can be had from him once more after they are done, such as a show
    std::vector<Condition> available, expired;
    bool expiredOnAny = false;
};

struct Interactions {
    float approachRadius = 150, departureRadius = 256;  // guesses where the decl has none
    std::vector<Interaction> list;
};
Interactions readInteractions(const Field& decl);
// Finds the jobs that somebody of this name (a text key) hands out for others: they name another who completes them, and
// he has no line for it.
void markElsewhere(Interactions& all, DeclLibrary& decls, const std::string& npcName);

// Whether the time for it has come and is not over.
bool isOpen(const Interaction& i, JobLog& jobs, const PlayerQuery& player);

// What talking to somebody would come to now.
struct TalkChoice {
    enum class What : uint8_t { Nothing, Message, Offer, Progress, Complete, Outfits } what = What::Nothing;
    const Interaction* item = nullptr;
};
// The first item that has something. `heard` holds the names of messages that are over.
// A job that is given and over as soon as the player comes near whoever has it.
bool byApproach(DeclLibrary& decls, const std::string& job);
TalkChoice chooseTalk(const Interactions& all, JobLog& jobs, const PlayerQuery& player, const std::set<std::string>& heard);

}  // namespace rage::game
