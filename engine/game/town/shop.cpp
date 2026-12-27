#include "engine/game/town/shop.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "engine/game/play/weapon.h"

namespace rage::game {
namespace {

Merchant::Condition readCondition(const Field& f) {
    using Kind = Merchant::Condition::Kind;
    Merchant::Condition c;
    const std::string kind = f.text("condition"), job = lowerName(f.text("jobDecl")), item = lowerName(f.text("testInventory"));
    const auto of = [&](JobState s) { c.kind = job.empty() ? Kind::Never : Kind::Job, c.decl = job, c.need = s; };
    if (kind == "MERCHANTCONDITION_JOB_ACCEPTED") of(JobState::Accepted);
    else if (kind == "MERCHANTCONDITION_JOB_READY") of(JobState::ReadyToTurnIn);
    else if (kind == "MERCHANTCONDITION_JOB_COMPLETE") of(JobState::Completed);
    else if (kind == "MERCHANTCONDITION_PLAYERINVENTORY") c.kind = item.empty() ? Kind::Never : Kind::Has, c.decl = item;
    else if (kind == "MERCHANTCONDITION_NOTININVENTORY") c.kind = item.empty() ? Kind::Always : Kind::HasNot, c.decl = item;
    else if (!kind.empty()) c.kind = Kind::Never;
    return c;
}

bool holds(const Merchant::Condition& c, const JobLog& jobs, const Purse& purse) {
    using Kind = Merchant::Condition::Kind;
    switch (c.kind) {
    case Kind::Always: return true;
    case Kind::Job: return jobs.state(c.decl) != JobState::Failed && jobs.state(c.decl) >= c.need;
    case Kind::Has: return purse.count(c.decl) > 0;
    case Kind::HasNot: return purse.count(c.decl) == 0;
    case Kind::Never: break;
    }
    return false;
}

}  // namespace

Merchant readMerchant(const Field& entity) {
    Merchant m;
    const Field* all = entity.find("aiEditable.interactions");
    if (!all) return m;
    m.vehicles = all->boolean("vehicleMerchant");
    for (const Field* f : all->list("conditionalMerchantInventory")) {
        Merchant::List list;
        for (std::string& item : f->names("merchantInventoryList")) list.items.push_back(lowerName(item));
        if (list.items.empty()) continue;
        if (const Field* c = f->find("merchantTestCondition")) list.conditions.push_back(readCondition(*c));
        for (const Field* c : f->list("additionalMerchantConditions")) list.conditions.push_back(readCondition(*c));
        m.lists.push_back(std::move(list));
    }
    // One of them has no lists with conditions, but a few things for less than anywhere else.
    if (const Field* special = all->find("specialDynamicMerchantInventory"); special && m.empty()) {
        Merchant::List list;
        for (const std::string& item : special->names("itemList")) list.items.push_back(lowerName(item));
        if (!list.items.empty()) m.lists.push_back(std::move(list)), m.discount = clampf(float(special->number("discount")), 0, 0.9f);
    }
    return m;
}

std::vector<std::string> stockOf(const Merchant& m, const JobLog& jobs, const Purse& purse) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const Merchant::List& l : m.lists)
        if (std::all_of(l.conditions.begin(), l.conditions.end(), [&](const Merchant::Condition& c) { return holds(c, jobs, purse); }))
            for (const std::string& i : l.items)
                if (seen.insert(i).second) out.push_back(i);
    return out;
}

double Shop::share() const { return (1 - double(clothesOf(decls_, purse_.items()).discount)) * (1 - double(merchant_.discount)); }

Offer Shop::offer(const Goods& g) const {
    Offer o;
    o.goods = g;
    o.have = purse_.count(g.item);
    o.count = std::max(1, std::min(g.bundle, g.most - o.have));  // the last few cost less
    // Parts are for certificates; what is used up on the road is for dollars.
    const bool part = g.item.rfind("inventory/vehicleupgrades/", 0) == 0;
    o.money = part ? kCertificates : kDollars;
    o.cost = std::max(1, int(std::ceil(double(g.price) * o.count / g.bundle * (part ? 1 : share()) - 1e-4)));
    using State = Offer::State;
    WeaponDef gun;
    if (g.kind == Goods::Kind::Weapon && o.have == 0 && readWeapon(decls_, g.item, gun)) o.rounds = roundsFor(gun, purse_.count);
    if (g.once && o.have > 0) o.state = State::Owned;
    else if (o.have >= g.most) o.state = State::Full;
    else if (purse_.count(o.money) < o.cost) o.state = State::TooDear;
    return o;
}

// Never more than they cost him, or his discount would be a way to make money out of nothing.
int Shop::worth(const Goods& g, int count) const {
    double each = double(g.sellPrice) / g.sellBundle;
    if (g.price > 0) each = std::min(each, double(g.price) * share() / g.bundle);
    return int(std::min(each * count + 1e-6, 1e9));
}

Offer Shop::bid(const Goods& g) const {
    Offer o;
    o.goods = g;
    o.have = purse_.count(g.item);
    o.count = std::min(g.sellBundle, o.have);
    o.money = kDollars;
    // Less than a bundle brings its share.
    o.cost = worth(g, o.count);
    return o;
}

std::vector<Offer> Shop::buying() const {
    std::vector<Offer> out;
    Goods g;
    for (const std::string& i : stockOf(merchant_, jobs_, purse_))
        if (readGoods(decls_, i, g) && g.price > 0 && !g.name.empty()) {
            Offer o = offer(g);
            // Nobody can win enough for it as long as the races are closed; see Campaign::makeStory.
            if (o.state == Offer::State::TooDear && o.money == kCertificates && i.find("/weapons_rocket_launchers") != std::string::npos) continue;
            out.push_back(std::move(o));
        }
    return out;
}

std::vector<Offer> Shop::selling() const {
    std::vector<Offer> out;
    Goods g;
    for (const std::string& i : purse_.items())
        if (readGoods(decls_, i, g) && g.sellPrice > 0 && !g.name.empty() && purse_.count(i) > 0) {
            Offer o = bid(g);
            if (o.cost > 0) out.push_back(std::move(o));
        }
    return out;
}

bool Shop::buy(const std::string& item) {
    for (const Offer& o : buying()) {
        if (!sameName(o.goods.item, item)) continue;
        if (o.state != Offer::State::Ok || !purse_.take(o.money, o.cost)) return false;
        const int got = receive(decls_, purse_, o.goods.item, o.count);
        if (got <= 0) purse_.give(o.money, o.cost);
        return got > 0;
    }
    return false;
}

bool Shop::sell(const std::string& item, bool all) {
    Goods g;
    if (!readGoods(decls_, item, g) || g.sellPrice <= 0) return false;
    Offer o = bid(g);
    if (all) o.count = o.have, o.cost = worth(g, o.have);
    if (o.count <= 0 || o.cost <= 0 || !purse_.take(g.item, o.count)) return false;
    purse_.give(kDollars, o.cost);
    return true;
}

}  // namespace rage::game
