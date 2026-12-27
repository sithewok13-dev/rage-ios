// Somebody who buys and sells. What he has comes from lists on his entity, each with conditions on jobs and belongings.
#pragma once
#include <string>
#include <vector>

#include "engine/game/town/goods.h"
#include "engine/game/world/jobs.h"

namespace rage::game {

struct Merchant {
    struct Condition {
        enum class Kind : uint8_t { Always, Job, Has, HasNot, Never } kind = Kind::Always;
        std::string decl;
        JobState need = JobState::Completed;  // that far at least
    };
    struct List {
        std::vector<Condition> conditions;  // all of them
        std::vector<std::string> items;
    };
    std::vector<List> lists;
    bool vehicles = false;  // a garage: parts for vehicles
    float discount = 0;     // share off, for everybody
    bool empty() const { return lists.empty(); }
};
Merchant readMerchant(const Field& entity);

// What he offers now, in the order of his lists, nothing twice.
std::vector<std::string> stockOf(const Merchant& m, const JobLog& jobs, const Purse& purse);

// One line of a shop's list.
struct Offer {
    Goods goods;
    int count = 1;       // that change hands at once
    int cost = 0;        // or what the player gets
    int have = 0;
    int rounds = 0;      // that he carries for this gun, without having it
    std::string money;   // the item it is paid with
    enum class State : uint8_t { Ok, Owned, Full, TooDear } state = State::Ok;
};

class Shop {
public:
    Shop(DeclLibrary& decls, const JobLog& jobs, Merchant merchant, Purse purse) : decls_(decls), jobs_(jobs), merchant_(std::move(merchant)), purse_(std::move(purse)) {}

    std::vector<Offer> buying() const;
    std::vector<Offer> selling() const;
    // False, and nothing changes, if that is not possible now.
    bool buy(const std::string& item);
    bool sell(const std::string& item, bool all = false);
    int money(const char* kind = kDollars) const { return purse_.count(kind); }
    bool vehicles() const { return merchant_.vehicles; }

private:
    Offer offer(const Goods& g) const;
    Offer bid(const Goods& g) const;
    int worth(const Goods& g, int count) const;
    double share() const;  // of the price in dollars that the player pays
    DeclLibrary& decls_;
    const JobLog& jobs_;
    Merchant merchant_;
    Purse purse_;
};

}  // namespace rage::game
