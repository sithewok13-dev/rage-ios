// Shops, workbench, upgrades and the games of the towns, with made-up goods.
#include <algorithm>
#include <array>

#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/town/town_part.h"
#include "engine/game/world/entities.h"

using namespace rage;
using namespace rage::game;

namespace {

struct Bag {
    std::map<std::string, int> things;
    int room = 1000000;
    Purse purse() {
        Purse p;
        p.count = [this](const std::string& i) { return things.count(i) ? things[i] : 0; };
        p.give = [this](const std::string& i, int n) {
            n = std::clamp(room - things[i], 0, n);
            things[i] += n;
            return n;
        };
        p.take = [this](const std::string& i, int n) {
            if (n < 0 || things[i] < n) return false;
            things[i] -= n;
            return true;
        };
        p.items = [this] {
            std::vector<std::string> v;
            for (const auto& [i, n] : things)
                if (n > 0) v.push_back(i);
            return v;
        };
        return p;
    }
};

using Files = std::map<std::string, std::string>;

Files goods() {
    Files f;
    f["ammo/ammo/plain"] = "{ edit = { displayName = \"#plain\"; buyCount = 12; sellPrice = 3; maxCount = 100; } }";
    f["ammo/ammo/fine"] = "{ edit = { displayName = \"#fine\"; buyCount = 10; price = 25; sellPrice = 11; } }";
    f["inventoryitem/inventory/ingredients/rag"] = "{ edit = { displayName = \"#rag\"; price = 4; } }";
    f["inventoryitem/inventory/ingredients/wire"] = "{ edit = { displayName = \"#wire\"; price = 5; sellPrice = 4; } }";
    f["inventoryitem/inventory/ingredients/pliers"] = "{ edit = { displayName = \"#pliers\"; price = 5; sellPrice = 4; } }";
    f["inventoryitem/inventory/recipes/thing"] =
        "{ edit = { displayName = \"#plan\"; price = 50; sellPrice = 40; singular = true; playerCanSell = false; recipe = \"thing\"; giveItemsOnReceive = { num = 2; item[0] = \"inventory/ingredients/rag\"; "
        "item[1] = \"inventory/ingredients/wire\"; } } }";
    f["recipe/thing"] =
        "{ edit = { produces = \"deployable/thing\"; boostMinCount = 2; boostMaxCount = 2; ingredients = { num = 3; item[0] = { inventoryDecl = \"inventory/ingredients/rag\"; count = 2; } item[1] = { inventoryDecl = "
        "\"inventory/ingredients/wire\"; } item[2] = { inventoryDecl = \"inventory/ingredients/pliers\"; remove = false; } } } }";
    f["inventoryitem/deployable/thing"] = "{ edit = { displayName = \"#thing\"; maxCount = 3; price = 60; entityDef = \"gun\"; } }";
    f["entitydef/gun"] =
        "{ class = \"idTurret\"; edit = { health = 100; maxTurnAngle = 90; initTime = 500; weapon = { decl = \"weapon/deployable/gun\"; } } }";
    f["weapon/weapon/deployable/gun"] = "{ edit = { initialAmmoDecl = \"ammo/gun\"; firingInterval = 100; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/gun\"; clipSize = 1000; } } } }";
    f["ammo/ammo/gun"] = "{ edit = { projectileDecl = \"a\"; } }";
    f["weapon/weapon/pistol"] = "{ edit = { displayName = \"#pistol\"; price = 100; sellPrice = 25; } }";
    f["weaponupgrade/weaponupgrades/pistol_clip"] = "{ edit = { displayName = \"#clip\"; price = 200; weaponToUpgrade = \"pi_stol\"; upgradeMagazine = true; } }";
    f["playerarmor/playerarmor/fitter"] = "{ edit = { displayName = \"#fitter\"; protectionPercent = 5; engineerBoost = true; } }";
    f["playerarmor/playerarmor/local"] = "{ edit = { displayName = \"#local\"; charmValue = 10; } }";
    f["playerarmorupgrade/playerarmorupgrade/one"] = "{ edit = { price = 250; itemUse = \"INVENTORY_USE_BUYABLE\"; protectionPercent = 5; } }";
    f["playerarmorupgrade/playerarmorupgrade/two"] = "{ edit = { price = 500; itemUse = \"INVENTORY_USE_BUYABLE\"; protectionPercent = 10; } }";
    f["vehicleupgrade/inventory/vehicleupgrades/gun"] =
        "{ edit = { displayName = \"#cargun\"; price = 10; giveItemsOnRecieveWithCount = { num = 1; item[0] = { item = \"ammo/plain\"; count = 40; } } } }";
    f["vehicleupgrade/inventory/vehicleupgrades/paint"] = "{ edit = { displayName = \"#paint\"; } }";
    f["inventoryitem/inventory/jobitems/letter"] = "{ edit = { displayName = \"#letter\"; sellPrice = 9; itemUse = \"INVENTORY_USE_JOB\"; } }";
    f["job/jobs/errand"] = "{ edit = { jobNameId = \"#errand\"; } }";
    return f;
}
DeclLibrary library(Files files) {
    return DeclLibrary([files = std::move(files)](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    });
}

const char* const kMerchant =
    "aiEditable = { interactions = { conditionalMerchantInventory = { num = 4;"
    " item[0] = { description = \"base\"; merchantInventoryList = { num = 4; item[0] = \"ammo/plain\"; item[1] = \"weapon/pistol\"; item[2] = \"inventory/ingredients/wire\"; item[3] = \"inventory/recipes/thing\"; } }"
    " item[1] = { merchantTestCondition = { condition = \"MERCHANTCONDITION_PLAYERINVENTORY\"; testInventory = \"weapon/pistol\"; } additionalMerchantConditions = { num = 1; item[0] = { condition = "
    "\"MERCHANTCONDITION_JOB_READY\"; jobDecl = \"jobs/errand\"; } } merchantInventoryList = { num = 2; item[0] = \"ammo/fine\"; item[1] = \"ammo/plain\"; } }"
    " item[2] = { merchantTestCondition = { condition = \"MERCHANTCONDITION_NOTININVENTORY\"; testInventory = \"weapon/pistol\"; } merchantInventoryList = { num = 2; item[0] = \"inventory/vehicleupgrades/gun\"; item[1] = \"inventory/vehicleupgrades/paint\"; } }"
    " item[3] = { merchantTestCondition = { condition = \"MERCHANTCONDITION_SOMETHING_ELSE\"; } merchantInventoryList = { num = 1; item[0] = \"playerarmorupgrade/one\"; } } } } }\n";

Merchant merchant() {
    DeclLibrary d = library({{"entitydef/m", std::string("{ edit = { ") + kMerchant + " } }"}});
    const Field* def = d.entityDef("m");
    CHECK(def != nullptr);
    return readMerchant(*def->find("edit"));
}
const Offer* offerOf(const std::vector<Offer>& all, const std::string& item) {
    for (const Offer& o : all)
        if (o.goods.item == item) return &o;
    return nullptr;
}

std::string show(const std::string& key) { return key.empty() ? key : key.substr(1); }
const ScreenSize kPhone{874, 402, 62, 0, 62, 21};

}  // namespace

TEST(town_goods_have_prices) {
    DeclLibrary d = library(goods());
    Goods g;
    CHECK(readGoods(d, "AMMO/Plain", g));
    CHECK(g.price == 6 && g.bundle == 12 && g.sellPrice == 3 && g.sellBundle == 12 && g.most == 100 && !g.once);
    CHECK(readGoods(d, "ammo/fine", g) && g.price == 25);
    CHECK(readGoods(d, "weapon/pistol", g) && g.once && g.sellPrice == 0);
    CHECK(readGoods(d, "inventory/recipes/thing", g) && g.once && g.sellPrice == 0 && g.kind == Goods::Kind::Recipe);
    CHECK(readGoods(d, "inventory/jobitems/letter", g) && g.sellPrice == 0);
    CHECK(readGoods(d, "inventory/ingredients/rag", g) && g.sellPrice == 0);
    CHECK(!readGoods(d, "inventory/none", g) && !readGoods(d, "", g) && !readGoods(d, "rubbish", g));
}

TEST(town_shop_stock_follows_jobs_and_things) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    const Merchant m = merchant();
    CHECK(m.lists.size() == 4 && !m.vehicles);
    const auto stock = [&] { return stockOf(m, jobs, bag.purse()); };
    CHECK(stock().size() == 6 && stock()[4] == "inventory/vehicleupgrades/gun");
    bag.things["weapon/pistol"] = 1;
    CHECK(stock().size() == 4);
    jobs.restore({{"jobs/errand", JobState::Accepted}}, {});
    CHECK(stock().size() == 4);
    jobs.restore({{"jobs/errand", JobState::Completed}}, {});
    CHECK(stock().size() == 5 && stock().back() == "ammo/fine");
}

TEST(town_somebody_sells_a_few_things_for_less) {
    DeclLibrary d = library(goods());
    DeclLibrary e = library({{"entitydef/m", "{ edit = { aiEditable = { interactions = { specialDynamicMerchantInventory = { discount = 0.5; itemList = { num = 2; item[0] = \"AMMO/plain\"; item[1] = \"nothing\"; } } } } } }"}});
    const Merchant m = readMerchant(*e.entityDef("m")->find("edit"));
    CHECK(m.lists.size() == 1 && !m.vehicles && m.discount == 0.5f);
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 3;
    Shop shop(d, jobs, m, bag.purse());
    CHECK(shop.buying().size() == 1 && shop.buying()[0].cost == 3);  // instead of 6
    CHECK(shop.buy("ammo/plain") && bag.things["ammo/plain"] == 12);
    CHECK(shop.selling().size() == 1 && shop.selling()[0].cost <= 3);
}

TEST(town_shop_buys_and_sells) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 100;
    Shop shop(d, jobs, merchant(), bag.purse());
    CHECK(shop.buy("ammo/plain") && bag.things["ammo/plain"] == 12 && bag.things[kDollars] == 94);
    // The last ones by the piece.
    bag.things["ammo/plain"] = 95;
    CHECK(offerOf(shop.buying(), "ammo/plain")->count == 5 && offerOf(shop.buying(), "ammo/plain")->cost == 3);
    CHECK(shop.buy("ammo/plain") && bag.things["ammo/plain"] == 100 && bag.things[kDollars] == 91);
    CHECK(offerOf(shop.buying(), "ammo/plain")->state == Offer::State::Full && !shop.buy("ammo/plain"));
    CHECK(offerOf(shop.buying(), "weapon/pistol")->state == Offer::State::TooDear && !shop.buy("weapon/pistol"));
    CHECK(!shop.buy("ammo/fine") && !shop.buy("inventory/jobitems/letter"));  // not his
    // A plan comes with parts, once.
    CHECK(shop.buy("inventory/recipes/thing") && bag.things["inventory/ingredients/rag"] == 1 && bag.things["inventory/ingredients/wire"] == 1 && bag.things[kDollars] == 41);
    CHECK(!shop.buy("inventory/recipes/thing"));
    // Parts for vehicles cost certificates.
    CHECK(offerOf(shop.buying(), "inventory/vehicleupgrades/gun")->money == kCertificates && !shop.buy("inventory/vehicleupgrades/gun"));
    // Another paint has no price in the data, and costs nothing.
    CHECK(offerOf(shop.buying(), "inventory/vehicleupgrades/paint")->cost == 0 && shop.buy("inventory/vehicleupgrades/paint") && bag.things[kCertificates] == 0 && bag.things[kDollars] == 41);
    CHECK(!shop.buy("inventory/vehicleupgrades/paint"));  // once
    bag.things[kCertificates] = 12;
    bag.things["ammo/plain"] = 0;
    CHECK(shop.buy("inventory/vehicleupgrades/gun") && bag.things[kCertificates] == 2 && bag.things["ammo/plain"] == 40 && bag.things[kDollars] == 41);

    CHECK(shop.sell("ammo/plain") && bag.things["ammo/plain"] == 28 && bag.things[kDollars] == 44);
    CHECK(shop.sell("ammo/plain", true) && bag.things["ammo/plain"] == 0 && bag.things[kDollars] == 51);
    CHECK(!shop.sell("ammo/plain") && !shop.sell("inventory/recipes/thing") && !shop.sell(kDollars) && !shop.sell("inventory/ingredients/rag"));
    bag.things["ammo/plain"] = 1;
    CHECK(!offerOf(shop.selling(), "ammo/plain") && !shop.sell("ammo/plain"));  // worth nothing alone
    // What is charming saves.
    bag.things["playerarmor/local"] = 1, bag.things[kDollars] = 90;
    CHECK(offerOf(shop.buying(), "weapon/pistol")->cost == 90 && shop.buy("weapon/pistol") && bag.things[kDollars] == 0);
}

TEST(town_shop_is_no_way_to_make_money) {
    Files f = goods();
    f["ammo/ammo/plain"] = "{ edit = { displayName = \"#plain\"; buyCount = 12; price = 10; sellPrice = 10; } }";
    DeclLibrary d = library(std::move(f));
    JobLog jobs(d);
    Bag bag;
    bag.things["playerarmor/local"] = 1, bag.things[kDollars] = 100, bag.things["ammo/plain"] = 24;
    Shop shop(d, jobs, merchant(), bag.purse());
    CHECK(offerOf(shop.selling(), "ammo/plain")->cost == 9);
    for (int i = 0; i < 5; ++i) CHECK(shop.buy("ammo/plain") && shop.sell("ammo/plain"));
    CHECK(bag.things[kDollars] <= 100 && bag.things["ammo/plain"] == 24);
    CHECK(shop.sell("ammo/plain", true) && bag.things[kDollars] <= 118);
}

TEST(town_shop_gives_money_back_without_room) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 100;
    Purse p = bag.purse();
    const auto give = p.give;
    p.give = [give](const std::string& i, int n) { return i == kDollars ? give(i, n) : 0; };
    Shop shop(d, jobs, merchant(), p);
    CHECK(!shop.buy("ammo/plain") && bag.things[kDollars] == 100);
}

TEST(town_workbench) {
    DeclLibrary d = library(goods());
    Bag bag;
    Workbench bench(d, bag.purse());
    CHECK(bench.recipes().empty());
    bag.things["inventory/recipes/thing"] = 1;
    CHECK(bench.recipes().size() == 1);
    const Recipe r = bench.recipes()[0];
    CHECK(r.makes == "deployable/thing" && r.parts.size() == 3 && r.yields == 1 && r.yieldsMore == 2);
    CHECK(bench.times(r) == 0 && !bench.make(r));
    bag.things["inventory/ingredients/rag"] = 5, bag.things["inventory/ingredients/wire"] = 9;
    CHECK(bench.times(r) == 0);
    bag.things["inventory/ingredients/pliers"] = 1;
    CHECK(bench.times(r) == 2 && bench.make(r));
    CHECK(bag.things["deployable/thing"] == 1 && bag.things["inventory/ingredients/rag"] == 3 && bag.things["inventory/ingredients/pliers"] == 1);
    bag.things["playerarmor/fitter"] = 1;
    CHECK(bench.yields(r) == 2 && bench.make(r) && bag.things["deployable/thing"] == 3 && bench.full(r) && !bench.make(r));
}

TEST(town_clothes_and_plates) {
    DeclLibrary d = library(goods());
    const Clothes c = clothesOf(d, {"playerarmor/fitter", "playerarmorupgrade/one", "playerarmorupgrade/two", "weapon/pistol"});
    CHECK_NEAR(c.protection, 1 - 0.95f * 0.9f, 1e-5f);
    CHECK(c.engineer && c.discount == 0);
}

TEST(town_dice_odds) {
    std::mt19937 rng(7);
    int64_t in = 0, out = 0;
    std::array<int, 4> ended{};  // won after so many rolls; at last: lost
    for (int i = 0; i < 40000; ++i) {
        Tombstones t;
        t.start();
        int before = 4;
        while (t.phase() == Tombstones::Phase::Playing) {
            t.roll(rng);
            // All four are thrown every time, also for those who are down already.
            int hits = 0;
            for (int d = 0; d < Tombstones::kDice; ++d) CHECK(t.face(d) != Tombstones::Face::None), hits += t.face(d) == Tombstones::Face::Hit;
            CHECK(hits == t.hits() && t.standing() == std::max(0, before - hits) && t.rolls() <= 3);
            for (int m = 0; m < Tombstones::kMutants; ++m) CHECK(t.down(m) == (m < 4 - t.standing()));
            before = t.standing();
        }
        in += 5, out += t.payout(5), ++ended[size_t(t.payout(5) ? t.rolls() - 1 : 3)];
        CHECK(t.payout(5) == (t.standing() > 0 ? 0 : t.rolls() == 1 ? 50 : t.rolls() == 2 ? 20 : 5));
    }
    static constexpr double kOdds[] = {0.0123, 0.2463, 0.3483, 0.3931};
    for (size_t i = 0; i < 4; ++i) CHECK_NEAR(double(ended[i]) / 40000, kOdds[i], 0.01);
    CHECK_NEAR(double(out) / double(in), 1.457, 0.06);
    Tombstones idle;
    idle.roll(rng);
    CHECK(idle.rolls() == 0 && idle.payout(5) == 0);
}

TEST(town_fillet_by_a_perfect_player) {
    std::mt19937 rng(3);
    Fillet f;
    f.start(rng);
    CHECK(f.pot(10) == 10);
    int64_t before = 10;
    for (int i = 0; i < 60 * 600 && f.phase() != Fillet::Phase::Won; ++i) {
        CHECK(f.step(1 / 60.0f, rng) == Fillet::Hit::None);  // never too slow
        CHECK(f.knife() >= 0 && f.knife() <= Fillet::kSpaces - 1);
        if (f.phase() == Fillet::Phase::Playing && std::fabs(f.knife() - float(f.marked())) < 0.2f) CHECK(f.stab(rng) != Fillet::Hit::Finger);
        if (f.phase() == Fillet::Phase::Choice) CHECK(f.next(10) > f.pot(10) && f.pot(10) > before), before = f.pot(10), f.ride(rng);
    }
    CHECK(f.phase() == Fillet::Phase::Won && f.round() == Fillet::kRounds && f.pot(10) == 70);
}

TEST(town_fillet_rounds_can_be_learned) {
    // What is marked, in the order in which it is stabbed, for two games with other dice.
    const auto play = [](uint32_t seed, float& longest) {
        std::mt19937 rng(seed);
        Fillet f;
        f.start(rng);
        std::vector<std::vector<int>> out(1);
        float time = 0;
        for (int i = 0; i < 60 * 600 && f.phase() != Fillet::Phase::Won; ++i, time += 1 / 60.0f) {
            f.step(1 / 60.0f, rng);
            const int m = f.marked();
            if (f.phase() == Fillet::Phase::Playing && std::fabs(f.knife() - float(m)) < 0.2f) f.stab(rng), out.back().push_back(m), CHECK(m >= 0 && m < Fillet::kSpaces);
            if (f.phase() == Fillet::Phase::Choice) f.ride(rng), out.emplace_back(), longest = std::max(longest, time), time = 0;
        }
        longest = std::max(longest, time);
        return out;
    };
    float longest = 0;
    const auto a = play(3, longest), b = play(4, longest);
    CHECK(a.size() == size_t(Fillet::kRounds) && b.size() == a.size());
    for (size_t r = 0; r < std::min(a.size(), b.size()); ++r) {
        CHECK(int(a[r].size()) == Fillet::kStabs[r] && b[r].size() == a[r].size());
        CHECK((a[r] == b[r]) == (r + 1 < a.size()));  // only the last is by chance
        for (size_t i = 1; i < a[r].size(); ++i) CHECK(std::abs(a[r][i] - a[r][i - 1]) >= 2);
    }
    CHECK(longest < 45);
    // A strike does not move the mark on.
    std::mt19937 rng(3);
    Fillet f;
    f.start(rng);
    while (f.phase() == Fillet::Phase::Warmup) f.step(1 / 60.0f, rng);
    const int m = f.marked();
    CHECK(f.stab(rng) == Fillet::Hit::Finger && f.marked() == m && f.toGo() == Fillet::kStabs[0]);
}
TEST(town_fillet_strikes_and_waiting) {
    std::mt19937 rng(3);
    Fillet f;
    f.start(rng);
    CHECK(f.stab(rng) == Fillet::Hit::None);  // not yet
    int strikes = 0;
    for (int i = 0; i < 60 * 60 && f.phase() != Fillet::Phase::Lost; ++i) strikes += f.step(1 / 60.0f, rng) == Fillet::Hit::Finger;
    CHECK(strikes == 3 && f.phase() == Fillet::Phase::Lost && f.pot(10) == 0);
}

TEST(town_strum_by_somebody_who_listens) {
    std::mt19937 rng(3);
    Strum g;
    CHECK(g.pot(10) == 0 && g.play(0) == Strum::Hit::None);
    g.start(rng);
    CHECK(g.pot(10) == 10 && g.next(10) == 14);
    int64_t before = 10;
    std::vector<int> tune;  // of the round before
    for (int round = 1; round <= Strum::kRounds; ++round) {
        std::vector<int> heard;
        for (int i = 0; i < 60 * 30 && g.phase() == Strum::Phase::Listening; ++i) {
            CHECK(g.play(0) == Strum::Hit::None);  // it is not our turn
            if (const int n = g.step(1 / 60.0f); n >= 0) heard.push_back(n), CHECK(g.sounding() == n);
        }
        CHECK(g.phase() == Strum::Phase::Playing && int(heard.size()) == g.length() && g.length() == 1 + 3 * round);
        CHECK(heard.size() > tune.size() && std::equal(tune.begin(), tune.end(), heard.begin()));  // the same, and more
        tune = heard;
        for (size_t i = 0; i < heard.size(); ++i) CHECK(g.next() == heard[i] && g.play(heard[i]) == (i + 1 < heard.size() ? Strum::Hit::Right : Strum::Hit::RoundOver));
        CHECK(g.pot(10) > before), before = g.pot(10);
        g.ride(rng);
    }
    CHECK(g.phase() == Strum::Phase::Won && g.pot(10) == 70);
}

TEST(town_strum_can_be_lost) {
    std::mt19937 rng(3);
    Strum g;
    const auto listen = [&] {
        g.start(rng);
        while (g.phase() == Strum::Phase::Listening) g.step(1 / 60.0f);
    };
    listen();
    CHECK(g.play(9) == Strum::Hit::None && g.play((g.next() + 1) % Strum::kNotes) == Strum::Hit::Wrong && g.phase() == Strum::Phase::Lost && g.pot(10) == 0);
    listen();
    for (int i = 0; i < 60 * 11; ++i) g.step(1 / 60.0f);
    CHECK(g.phase() == Strum::Phase::Lost);
}

// ---- Screens.

namespace {

// Nothing off the screen, on top of each other, or too small for a thumb.
void checkPage(const Page& p, const ScreenSize& s) {
    using Kind = Widget::Kind;
    for (const Widget& w : p.widgets) {
        if (w.scrolls) {
            CHECK(w.at.x >= 0 && w.at.right() <= p.list.w + 0.1f && w.at.bottom() <= p.listHeight + 0.1f);
        } else {
            CHECK(w.at.x >= s.left - 0.1f && w.at.right() <= s.width - s.right + 0.1f && w.at.y >= s.top - 0.1f && w.at.bottom() <= s.height - s.bottom + 0.1f);
        }
        CHECK(w.at.w > 0 && w.at.h > 0);
        const bool touch = w.kind == Kind::Button || w.kind == Kind::Row || w.kind == Kind::Tab;
        if (touch) CHECK(w.at.w >= 44 && w.at.h >= 44);
        for (const Widget& o : p.widgets) {
            const bool same = &o == &w || o.scrolls != w.scrolls || o.kind == Kind::Card || w.kind == Kind::Card;
            if (same) continue;
            CHECK(!(touch && w.at.x < o.at.right() - 0.1f && o.at.x < w.at.right() - 0.1f && w.at.y < o.at.bottom() - 0.1f && o.at.y < w.at.bottom() - 0.1f));
            CHECK(o.id != w.id);
        }
    }
    if (!p.focus.empty()) CHECK(p.find(p.focus) != nullptr);
}

const ScreenSize kSizes[] = {kPhone, {667, 375, 0, 0, 0, 0}, {568, 320, 0, 0, 0, 0}, {956, 440, 62, 0, 62, 21}, {1024, 768, 0, 24, 0, 20}};

}  // namespace

TEST(who_sells_what_somebody_asks_for_later_is_told) {
    auto files = goods();
    files["job/jobs/wasteland1/wellspring/findingfeltrite"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/ingredients/wire\"; count = 20; } } } }";
    DeclLibrary d = library(files);
    JobLog jobs(d);
    Bag bag;
    bag.things["inventory/ingredients/wire"] = 3, bag.things["ammo/plain"] = 5;
    const auto s = makeShopScreen(d, jobs, merchant(), bag.purse(), show, "");
    s->page(kPhone), s->press("sell"), s->page(kPhone), s->press("inventory/ingredients/wire");
    Page p = s->page(kPhone);
    CHECK(p.find("note") && p.find("note")->text == "Someone may ask you for 20 of these later" && p.find("do sell")->enabled);
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->page(kPhone), s->press("ammo/plain");
    p = s->page(kPhone);
    CHECK(p.find("do sell") && !p.find("note"));
    // Once he has them there is no more to say.
    jobs.restore({{"jobs/wasteland1/wellspring/findingfeltrite", JobState::Completed}}, {});
    s->press("inventory/ingredients/wire");
    CHECK(!s->page(kPhone).find("note"));

    // The same for a flower that one job asks for: nothing brings back the few that grow.
    files["job/jobs/wasteland2/subwaytown/comet_bloom"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/ingredients/wire\"; } } } }";
    DeclLibrary both = library(files);
    const auto f = makeShopScreen(both, jobs, merchant(), bag.purse(), show, "");
    f->page(kPhone), f->press("sell"), f->page(kPhone), f->press("inventory/ingredients/wire");
    p = f->page(kPhone);
    CHECK(p.find("note") && p.find("note")->text == "Someone may ask you for one of these later");
}

TEST(town_shop_screen) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 100, bag.things["inventory/ingredients/wire"] = 3;
    const auto s = makeShopScreen(d, jobs, merchant(), bag.purse(), show, "Somebody");
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    Page p = s->page(kPhone);
    CHECK(p.find("title")->text == "Somebody" && p.find("money")->text == "$100" && p.find("buy")->chosen);
    CHECK(p.focus == "weapon/pistol" && p.find("weapon/pistol")->chosen && p.find("do buy")->enabled);
    // By touch: choose, then buy.
    s->press("ammo/plain");
    p = s->page(kPhone);
    CHECK(p.find("ammo/plain")->chosen && p.find("do buy")->text == "Buy 12 for $6" && bag.things["ammo/plain"] == 0);
    s->press("do buy");
    CHECK(bag.things["ammo/plain"] == 12 && !s->takeSounds().empty());
    // By controller: up and down go along the list and choose, A buys, right leads to the button and left back.
    p = s->page(kPhone);
    s->key(PadKey::Left);
    p = s->page(kPhone);
    CHECK(p.focus == "ammo/plain");
    s->key(PadKey::A);
    CHECK(bag.things["ammo/plain"] == 24);
    p = s->page(kPhone);
    s->key(PadKey::Up);
    p = s->page(kPhone);
    CHECK(p.focus == "weapon/pistol" && p.find("weapon/pistol")->chosen);
    s->key(PadKey::Right);
    CHECK(s->focus() == "weapon/pistol");  // the button is off: too dear
    s->key(PadKey::A);
    CHECK(bag.things.count("weapon/pistol") == 0 || bag.things["weapon/pistol"] == 0);
    s->key(PadKey::R);
    p = s->page(kPhone);
    CHECK(p.find("sell")->chosen && p.find("ammo/plain"));
    checkPage(p, kPhone);
    s->press("inventory/ingredients/wire");
    p = s->page(kPhone);
    CHECK(p.find("do all"));
    s->key(PadKey::X);
    CHECK(bag.things["inventory/ingredients/wire"] == 0 && bag.things[kDollars] == 100);
    p = s->page(kPhone);
    CHECK(!p.find("inventory/ingredients/wire") && p.focus == "ammo/plain");
    s->press("no such thing");
    CHECK(!s->closed());
    s->key(PadKey::B);
    CHECK(s->closed());
}

// Whoever has rounds for a gun but not the gun reads that first.
TEST(town_shop_tells_of_the_rounds_for_a_gun) {
    Files f = goods();
    f["weapon/weapon/rifle"] = "{ edit = { displayName = \"#rifle\"; price = 90; initialAmmoDecl = \"ammo/fine\"; validAmmoClips = { num = 2; item[0] = { validAmmoDecl = \"ammo/fine\"; clipSize = 20; }"
                               " item[1] = { validAmmoDecl = \"ammo/plain\"; clipSize = 20; } } } }";
    DeclLibrary d = library(std::move(f));
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 200;
    Merchant m = merchant();
    m.lists[0].items.push_back("weapon/rifle");
    const auto s = makeShopScreen(d, jobs, m, bag.purse(), show, "Somebody");
    CHECK(s->page(kPhone).focus == "weapon/pistol");
    bag.things["ammo/fine"] = 100, bag.things["ammo/plain"] = 20;
    const auto again = makeShopScreen(d, jobs, m, bag.purse(), show, "Somebody");
    CHECK(again->page(kPhone).focus == "weapon/rifle");
    checkPage(again->page(kPhone), kPhone);
    Shop shop(d, jobs, m, bag.purse());
    CHECK(offerOf(shop.buying(), "weapon/rifle")->rounds == 120 && offerOf(shop.buying(), "weapon/pistol")->rounds == 0);
    CHECK(shop.buy("weapon/rifle") && offerOf(shop.buying(), "weapon/rifle")->rounds == 0);
}

// What he has already can still be read about, and does not leave the button on something else.
TEST(town_shop_tells_about_what_one_has) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    bag.things[kDollars] = 1000, bag.things["weapon/pistol"] = 1;
    const auto s = makeShopScreen(d, jobs, merchant(), bag.purse(), show, "");
    s->page(kPhone);
    s->press("ammo/plain");
    CHECK(s->page(kPhone).find("do buy")->enabled);
    s->press("weapon/pistol");
    const Page p = s->page(kPhone);
    CHECK(p.find("weapon/pistol")->chosen && !p.find("weapon/pistol")->enabled && p.find("note") && !p.find("do buy")->enabled);
    s->press("do buy");
    CHECK(bag.things[kDollars] == 1000 && bag.things["ammo/plain"] == 0);
    // And what comes along with it.
    bag.things.erase("weapon/pistol");
    const auto fresh = makeShopScreen(d, jobs, merchant(), bag.purse(), show, "");
    const auto told = [&](const char* item, const char* what) {
        fresh->page(kPhone);
        fresh->press(item);
        const Page q = fresh->page(kPhone);
        return std::any_of(q.widgets.begin(), q.widgets.end(), [&](const Widget& w) { return w.text.find(what) != std::string::npos || w.detail.find(what) != std::string::npos; });
    };
    CHECK(told("inventory/vehicleupgrades/gun", "Comes with") && !told("ammo/plain", "Comes with"));
}

TEST(town_empty_shop_screen) {
    DeclLibrary d = library(goods());
    JobLog jobs(d);
    Bag bag;
    const auto s = makeShopScreen(d, jobs, Merchant(), bag.purse(), show, "");
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    for (int k = 0; k <= int(PadKey::R); ++k)
        if (PadKey(k) != PadKey::B) s->key(PadKey(k)), s->page(kPhone);
    CHECK(!s->closed());
}

TEST(town_work_screen) {
    DeclLibrary d = library(goods());
    Bag bag;
    bag.things["inventory/recipes/thing"] = 1, bag.things["inventory/ingredients/rag"] = 2, bag.things["inventory/ingredients/wire"] = 1, bag.things["inventory/ingredients/pliers"] = 1;
    Uses u;
    u.usable = [](const std::string& i) { return i == "deployable/thing" ? "Set it up" : ""; };
    std::string used;
    u.use = [&](const std::string& i) { return used = i, true; };
    const auto s = makeWorkScreen(d, bag.purse(), show, u);
    CHECK(s->pauses());
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->key(PadKey::A);
    CHECK(bag.things["deployable/thing"] == 1);
    CHECK(!s->page(kPhone).find("do make")->enabled);
    s->press("use");
    checkPage(s->page(kPhone), kPhone);
    s->key(PadKey::A);
    CHECK(used == "deployable/thing" && s->closed());
}

namespace {
// A page on which a controller gets to some of it only.
struct Corners : Screen {
    std::string hint;
    Page page(const ScreenSize&) override {
        Page p;
        p.widgets = {buttonAt("a", {0, 0, 40, 40}, "A"), buttonAt("b", {0, 100, 40, 40}, "B"), buttonAt("far", {0, 1000, 40, 40}, "Far", hint.c_str()), buttonAt("off", {0, 300, 40, 40}, "Off", "", false)};
        p.widgets[2].scrolls = true;  // straight below, but a list is only entered from the side
        return finish(std::move(p), "a");
    }
    void pressed(const std::string&) override {}
};
}  // namespace

TEST(town_what_a_controller_cannot_reach_is_found) {
    const ScreenSize size{667, 375, 0, 0, 0, 0};
    Corners c;
    CHECK((outOfReach(c, size) == std::vector<std::string>{"far"}));
    c.hint = "Y";
    CHECK(outOfReach(c, size).empty());
}

TEST(town_tables_are_played_with_a_controller_alone) {
    for (const ScreenSize& size : kSizes) {
        Bag bag;
        bag.things[kDollars] = 100;
        for (const auto& s : {makeDiceScreen(bag.purse(), {50, 5}, 5), makeFilletScreen(bag.purse(), {50, 5}, 5), makeStrumScreen(bag.purse(), {50, 5}, {{"one", "two", "three", "four"}, "miss", "round"}, 5)}) {
            CHECK(outOfReach(*s, size).empty());  // the bet
            while (s->page(size).focus != "begin" && !s->page(size).focus.empty()) s->key(PadKey::Right), s->key(PadKey::Down);
            const int had = bag.things[kDollars];
            s->key(PadKey::A);
            CHECK(bag.things[kDollars] < had && !s->closable());
            CHECK(outOfReach(*s, size).empty());  // and the game
        }
    }
}

TEST(town_dice_screen) {
    Bag bag;
    bag.things[kDollars] = 12;
    const auto s = makeDiceScreen(bag.purse(), {50, 5}, 5);
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    Page p = s->page(kPhone);
    CHECK(p.find("bet")->text == "$5" && !p.find("less")->enabled && p.focus == "begin");
    s->key(PadKey::Right), s->key(PadKey::Right), s->key(PadKey::Right);
    CHECK(s->page(kPhone).find("bet")->text == "$10");
    s->key(PadKey::A);
    CHECK(bag.things[kDollars] == 2 && !s->closable());
    p = s->page(kPhone);
    CHECK(p.focus == "roll");
    s->key(PadKey::B);
    CHECK(!s->closed());  // the bet is on the table
    int rolls = 0;
    while (!s->closable() && rolls < 4) {
        s->key(PadKey::A), ++rolls;
        s->key(PadKey::A);  // while they roll
        CHECK(s->moving());
        checkPage(s->page(kPhone), kPhone);
        for (int i = 0; i < 90; ++i) s->step(1 / 60.0f);
        for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    }
    CHECK(rolls >= 1 && rolls <= 3 && s->closable());
    CHECK(bag.things[kDollars] == 2 || bag.things[kDollars] == 12 || bag.things[kDollars] == 42 || bag.things[kDollars] == 102);
    // Nobody bets more than $25.
    bag.things[kDollars] = 1000;
    for (int i = 0; i < 12; ++i) s->page(kPhone), s->press("more");
    CHECK(s->page(kPhone).find("bet")->text == "$25" && !s->page(kPhone).find("more")->enabled);
    // Whoever is broke cannot play.
    bag.things[kDollars] = 3;
    p = s->page(kPhone);
    CHECK(!p.find("begin")->enabled);
    s->press("begin");
    CHECK(s->closable() && bag.things[kDollars] == 3);
}

TEST(town_fillet_screen) {
    Bag bag;
    bag.things[kDollars] = 100;
    const auto s = makeFilletScreen(bag.purse(), {50, 5}, 5);
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->press("begin");
    CHECK(bag.things[kDollars] == 95);
    // A player who watches the picture wins the first round and takes the money.
    for (int i = 0; i < 60 * 120; ++i) {
        s->step(1 / 60.0f);
        const Page p = s->page(kPhone);
        if (i % 50 == 0) checkPage(p, kPhone);
        if (p.find("take")) break;
        const Widget* knife = p.find("knife");
        if (!knife || !p.find("stab")->enabled) continue;
        for (const Widget& w : p.widgets)
            if (w.picture == "target" && std::fabs(w.at.x + w.at.w / 2 - knife->at.x - knife->at.w / 2) < 12) {
                s->key(PadKey::A);
                break;
            }
    }
    const Page p = s->page(kPhone);
    CHECK(p.find("take") && p.find("ride") && !s->closable());
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->key(PadKey::X);
    CHECK(bag.things[kDollars] == 102 && s->closable());
}

TEST(town_tables_have_their_own_times_and_sounds) {
    const auto heard = [](Screen& s, const std::string& name) {
        const std::vector<std::string> all = s.takeSounds();
        return std::count(all.begin(), all.end(), name);
    };
    Bag bag;
    bag.things[kDollars] = 100;
    TableRules rules{50, 5};
    rules.shake = 2.5f, rules.roll = 0.75f, rules.shakeSound = "shake";
    const auto s = makeDiceScreen(bag.purse(), rules, 5);
    s->page(kPhone), s->press("begin"), s->takeSounds();
    s->page(kPhone), s->key(PadKey::A);
    std::vector<std::string> all = s->takeSounds();
    CHECK(std::count(all.begin(), all.end(), "shake") == 1 && std::count(all.begin(), all.end(), "games/dicegame/roll") == 0);
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    CHECK(s->page(kPhone).find("roll")->enabled);
    for (int i = 0; i < 140; ++i) s->step(1 / 60.0f);
    CHECK(heard(*s, "games/dicegame/roll") == 0);
    for (int i = 0; i < 15; ++i) s->step(1 / 60.0f);
    CHECK(heard(*s, "games/dicegame/roll") == 1 && s->moving() && !s->page(kPhone).find("roll")->enabled);
    for (int i = 0; i < 60; ++i) s->step(1 / 60.0f);
    // Whoever does not want to wait throws at once.
    if (!s->closable()) {
        s->page(kPhone), s->key(PadKey::A), s->takeSounds();
        s->page(kPhone), s->key(PadKey::A);
        CHECK(heard(*s, "games/dicegame/roll") == 1);
    }

    TableRules knife{50, 5};
    knife.count = "tick", knife.go = "go", knife.cry = "cry", knife.lost = "lost";
    const auto f = makeFilletScreen(bag.purse(), knife, 5);
    f->page(kPhone), f->press("begin");
    int ticks = 0, go = 0, cries = 0, lost = 0;
    for (int i = 0; i < 60 * 60 && !f->closable(); ++i) {
        f->step(1 / 60.0f);
        for (const std::string& n : f->takeSounds()) ticks += n == "tick", go += n == "go", cries += n == "cry", lost += n == "lost";
    }
    CHECK(ticks >= 2 && go == 1 && cries == 3 && lost == 1);
}

TEST(town_strum_screen) {
    Bag bag;
    bag.things[kDollars] = 100;
    const auto s = makeStrumScreen(bag.purse(), {50, 5}, {{"one", "two", "three", "four"}, "miss", "round"}, 5);
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->press("begin");
    CHECK(bag.things[kDollars] == 95 && !s->closable());
    s->takeSounds();
    // By the picture alone, and by the sound alone: both say the same.
    static constexpr PadKey kPad[] = {PadKey::X, PadKey::Y, PadKey::A, PadKey::B};
    std::vector<int> seen;
    std::vector<std::string> heard;
    int before = -1;
    for (int i = 0; i < 60 * 30 && s->page(kPhone).find("say")->text != "Your turn"; ++i) {
        s->step(1 / 60.0f);
        const Page p = s->page(kPhone);
        if (i % 20 == 0) checkPage(p, kPhone);
        int lit = -1;
        for (int n = 0; n < Strum::kNotes; ++n)
            if (p.find("note " + std::to_string(n))->tone == Widget::Tone::Accent) lit = n;
        if (lit >= 0 && lit != before) seen.push_back(lit);
        before = lit;
        for (const std::string& h : s->takeSounds()) heard.push_back(h);
    }
    CHECK(seen.size() == 4 && heard.size() == 4);
    static constexpr const char* kNames[] = {"one", "two", "three", "four"};
    for (size_t i = 0; i < std::min(seen.size(), heard.size()); ++i) CHECK(heard[i] == kNames[seen[i]]);
    for (size_t i = 0; i < seen.size(); ++i) {
        if (i % 2) s->key(kPad[seen[i]]);
        else s->press("note " + std::to_string(seen[i]));
        s->page(kPhone);
    }
    const Page p = s->page(kPhone);
    CHECK(p.find("take") && p.find("ride") && !s->closable());
    for (const ScreenSize& size : kSizes) checkPage(s->page(size), size);
    s->key(PadKey::X);
    CHECK(bag.things[kDollars] == 102 && s->closable());
}

// ---- In a level.

namespace {

struct Town : rig::Rig {
    std::unique_ptr<Story> story;
    explicit Town(std::vector<rig::Box> level = {}) : Rig(std::move(level)) {
        for (auto& [k, v] : goods()) files.emplace(k, v);
        story = std::make_unique<Story>(*assets.decls);
        story->newGame("game/test", "start");
    }
    bool begin(const std::string& entities) {
        GameOptions o;
        o.story = story.get();
        return start(entities, o);
    }
    void use() {
        GameInput in;
        in.use = true;
        run(1 / 60.0, in);
        run(1 / 60.0);
    }
};
std::string settler(const std::string& name, int x, int y, const std::string& more) {
    return rig::entity(name, "idAI2", rig::at(x, y, 0) + "npcName = \"#keeper\"; faction = { myFaction = \"faction/friendly\"; }\n" + more);
}

// Somebody who talks and sells.
std::string keeps(const std::string& talk) {
    std::string m = kMerchant;
    const std::string at = "interactions = { ";
    return m.insert(m.find(at) + at.size(), "playerInteraction = \"" + talk + "\"; ");
}

}  // namespace

TEST(town_merchant_opens_his_shop) {
    Town t;
    t.files["aiplayerinteraction/talk"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"hello\"; messageVO = \"vo/hello\"; messageExpiresInteraction = false; interactionGameStateIntDecl = \"gamestateint/seen\"; } } } }";
    CHECK(t.begin(settler("keeper", 100, 0, keeps("talk"))));
    t.run(0.5);
    if (!t.game->people() || t.game->people()->all().empty()) return CHECK(!"no settler");
    CHECK(t.game->people()->usable() != kNoEntity);
    CHECK(!t.game->screen());
    t.use();
    CHECK(t.game->screen() != nullptr);
    if (!t.game->screen()) return;
    t.game->give(kDollars, 50, true);
    t.game->screen()->page(kPhone);
    t.game->screen()->press("ammo/plain");
    t.game->screen()->page(kPhone);
    t.game->screen()->press("do buy");
    CHECK(t.game->inventory().count("ammo/plain") == 12 && t.game->inventory().count(kDollars) == 44);
    t.game->screen()->close();
    t.run(0.1);
    CHECK(!t.game->screen() && t.story->gameState("gamestateint/seen") == 1);
    t.use();
    CHECK(t.game->screen() != nullptr);
}

// Whoever has work under way for the player still sells: the work may be to buy something. And he may only come later.
TEST(town_merchant_with_work_under_way) {
    Town t;
    t.files["job/errand"] = "{ edit = { jobName = \"#errand\"; } }";
    t.files["aiplayerinteraction/talk"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"work\"; interactionJob = \"errand\"; interactionJobVO = { jobInProgressVO = \"vo/well\"; } } } } }";
    CHECK(t.begin(settler("keeper", 100, 0, keeps("talk"))));
    t.game->world().applyJob("errand", JobState::Accepted);
    Entity* keeper = t.game->world().get(t.game->world().find("keeper")->id);
    ++keeper->life;  // as when his layer goes off and on
    t.run(0.5);
    t.use();
    CHECK(t.game->screen() != nullptr);
}

TEST(town_table_opens_a_game) {
    Town t;
    CHECK(t.begin(rig::entity("dice", "idMiniGameVolume_Dice", rig::at(90, 0, 60) + "tableLimit = 20; betIncrement = 10;") +
                  rig::entity("knife", "idMiniGameVolume_TripleF", rig::at(-90, 0, 60) + "playerUsable = false;") +
                  rig::entity("banjo", "idMiniGameVolume_Twitch", rig::at(-900, 0, 60) + "playerUsable = false; notes = { item[0] = \"a\"; item[1] = \"b\"; }")));
    t.run(0.2);
    CHECK(t.game->hud().prompt == "Play Tombstones");
    t.use();
    CHECK(t.game->screen() && t.game->screen()->page(kPhone).find("title")->text == "Tombstones");
    if (!t.game->screen()) return;
    t.game->screen()->close();
    t.run(0.1);
    t.game->world().activateByName("knife", t.game->world().player());
    t.run(0.1);
    CHECK(t.game->screen() && t.game->screen()->page(kPhone).find("title")->text == "Five Finger Fillet");
    if (!t.game->screen()) return;
    t.game->screen()->close();
    t.game->placePlayer({-990, 0, 0}, 0);
    t.run(0.2);
    CHECK(t.game->hud().prompt == "Play Strum");
    t.use();
    CHECK(t.game->screen() && t.game->screen()->page(kPhone).find("title")->text == "Strum");
}

// The app may be gone in the middle of a game.
TEST(town_a_bet_comes_back_when_the_game_is_gone) {
    const std::vector<std::string> kinds = {"idMiniGameVolume_Dice", "idMiniGameVolume_TripleF", "idMiniGameVolume_Twitch"};
    for (const std::string& kind : kinds) {
        const std::string table = rig::entity("table", kind, rig::at(90, 0, 60) + "tableLimit = 20; betIncrement = 10; notes = { item[0] = \"a\"; item[1] = \"b\"; }");
        Town t;
        CHECK(t.begin(table));
        const auto money = [](Town& at) { return at.game->inventory().count(kDollars); };
        t.game->give(kDollars, 100 - money(t));
        t.run(0.2);
        t.use();
        CHECK(t.game->screen());
        if (!t.game->screen()) return;
        t.game->screen()->page(kPhone);
        t.game->screen()->press("begin");
        CHECK(money(t) == 90 && t.game->screen()->onTable() == 10);
        t.game->store();
        std::vector<uint8_t> bytes = t.game->story()->save(t.game->world());
        std::string error;
        for (int i = 0; i < 3; ++i) {  // once, however often he comes back
            Town back;
            CHECK(back.story->load(bytes, error) && back.begin(table));
            CHECK(money(back) == 100);
            back.run(0.2);
            CHECK(back.logged("the bet comes back") == (i == 0));
            back.game->store();
            bytes = back.game->story()->save(back.game->world());
        }
        // Whoever falls while he plays has lost it.
        t.game->world().damage(t.game->world().player(), 100000, kNoEntity);
        t.run(0.1);
        CHECK(!t.game->screen());
        t.game->store();
        bytes = t.game->story()->save(t.game->world());
        Town after;
        CHECK(after.story->load(bytes, error) && after.begin(table) && money(after) == 90);
    }
}

// What was won or lost is told of the game that was played, and not of the next bet.
TEST(town_dice_tell_of_the_bet_that_was_played) {
    bool won = false, lost = false;
    for (unsigned seed = 1; seed < 60 && !(won && lost); ++seed) {
        Bag bag;
        bag.things[kDollars] = 100;
        const auto s = makeDiceScreen(bag.purse(), {50, 5}, seed);
        s->page(kPhone), s->press("begin");
        CHECK(s->onTable() == 5);
        while (!s->closable()) {
            s->page(kPhone), s->press("roll");
            for (int i = 0; i < 90; ++i) s->step(1 / 60.0f);
        }
        const int has = bag.things[kDollars];
        const std::string said = s->page(kPhone).find("say")->text;
        CHECK(s->onTable() == 0 && said.find("$" + std::to_string(has > 95 ? has - 95 : 5)) != std::string::npos);
        (has > 95 ? won : lost) = true;
        s->press("more");
        CHECK(s->page(kPhone).find("bet")->text == "$10" && s->page(kPhone).find("say")->text == said && bag.things[kDollars] == has);
    }
    CHECK(won && lost);
}

// A lock that hangs beside the middle of its door, as they do: whoever faces the door still gets to it.
TEST(town_lock_before_its_door) {
    Town t;
    CHECK(t.begin(rig::entity("lock", "idProp_LockGrinder", rig::at(100, 25, 40) + "requiredInvDecl = \"inventory/lockgrinder\";") +
                  rig::entity("door", "idDoor_Parametric", rig::at(120, 0, 0) + "locked = true; renderModelInfo = { model = \"test/leaf\"; }")));
    t.run(0.2);
    CHECK(t.game->hud().prompt == "Grind the lock open");
}

// The model of some doors is only the frame around them, or one that is nowhere to be found. What holds him is the leaf.
TEST(town_door_is_its_leaf) {
    for (const bool shut : {true, false}) {
        Town t;
        CHECK(t.begin(rig::entity("door", "idDoor_Parametric", rig::at(120, shut ? -30 : 400, 0) + rig::facing(0, 1) + "locked = true; door = \"test/leaf\"; renderModelInfo = { model = \"test/frame\"; }")));
        t.game->placePlayer({0, 0, 0}, 0);
        GameInput in;
        in.forward = 1;
        t.run(2, in);
        CHECK((t.game->playerFeet().x < 120) == shut);
    }
}

TEST(town_lock_grinder) {
    Town t;
    CHECK(t.begin(rig::entity("lock", "idProp_LockGrinder", rig::at(70, 0, 60) + "requiredInvDecl = \"inventory/lockgrinder\";" + rig::target("bell")) +
                  rig::entity("door", "idDoor_Parametric", rig::at(120, 0, 0) + "locked = true; renderModelInfo = { model = \"test/leaf\"; }") + rig::entity("bell", "idTarget_Relay", rig::at(0, 900, 0))));
    t.run(0.2);
    CHECK(t.game->hud().prompt == "Grind the lock open");
    t.use();
    CHECK(!t.game->hud().text.empty() && t.game->hud().text.find("(bag)") == std::string::npos);  // it is the same for a controller
    t.run(3);
    CHECK(doorOf(t.game->world().find("door"))->locked());
    t.game->give("inventory/lockgrinder", 1, true);
    t.use();
    CHECK(t.game->inventory().count("inventory/lockgrinder") == 0);
    t.run(1);
    CHECK(doorOf(t.game->world().find("door"))->locked());
    t.run(1.5);
    CHECK(!doorOf(t.game->world().find("door"))->locked() && doorOf(t.game->world().find("door"))->state() != DoorLogic::State::Closed);
    const Entity* lock = t.game->world().find("lock");
    CHECK(!lock || !lock->present());
    CHECK(t.logged("bell") > 0);
}

// Two leaves with one lock between them, in a wall that nothing leads round. The arrow only counts on them for whoever has
// something to grind it open with, or the plan and the parts for it, and leads to the lock then.
TEST(town_arrow_knows_the_lock) {
    enum { Nothing, PlanOnly, Parts, Grinder };
    for (const int bag : {Nothing, PlanOnly, Parts, Grinder}) {
        const bool leads = bag >= Parts;
        Town t({{{292, -300, 0}, {308, -50, 300}}, {{292, 50, 0}, {308, 300, 300}}, {{-200, 300, 0}, {900, 320, 300}}, {{-200, -320, 0}, {900, -300, 300}}, {{-220, -320, 0}, {-200, 320, 300}}, {{900, -320, 0}, {920, 320, 300}}});
        t.files["job/m"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"go\"; } } } }";
        t.files["jobnotes/go"] = "{ edit = { jobDeclReference = \"m\"; hudInformation = \"#str_go\"; waypointEntOverride = \"goal\"; } }";
        t.files["inventoryitem/inventory/recipes/lockgrinder"] = "{ edit = { displayName = \"#plan\"; recipe = \"lockgrinder\"; } }";
        t.files["recipe/lockgrinder"] = "{ edit = { produces = \"inventory/lockgrinder\"; ingredients = { num = 2; item[0] = { inventoryDecl = \"inventory/ingredients/rag\"; } item[1] = { inventoryDecl = \"inventory/ingredients/wire\"; } } } }";
        const auto leaf = [](const std::string& name, int y) { return rig::entity(name, "idDoor_Parametric", rig::at(300, y, 0) + rig::facing(0, y < 0 ? 1 : -1) + "locked = true; renderModelInfo = { model = \"test/leaf\"; }"); };
        CHECK(t.begin(rig::entity("goal", "idInfo", rig::at(700, 0, 0)) + leaf("left", -50) + leaf("right", 50) + rig::entity("lock", "idProp_LockGrinder", rig::at(285, 0, 60) + "requiredInvDecl = \"inventory/lockgrinder\";")));
        const Entity& lock = *t.game->world().find("lock");
        CHECK(Openers::heldBy(t.game->world(), lock).size() == 2);
        if (bag == PlanOnly || bag == Parts) t.game->give("inventory/recipes/lockgrinder", 1, true), t.game->give("inventory/ingredients/rag", 1, true);
        if (bag == Parts) t.game->give("inventory/ingredients/wire", 1, true);
        if (bag == Grinder) t.game->give("inventory/lockgrinder", 1, true);
        CHECK(canMake(*t.game, "inventory/lockgrinder") == (bag == Parts));
        const std::string how = howToMake(*t.game, "inventory/lockgrinder", true);
        CHECK(how.empty() == (bag == Nothing || bag == Grinder));
        CHECK((how.find("The workbench in your inventory makes one") != std::string::npos) == (bag == PlanOnly) && (how.find("[Options]") != std::string::npos) == (bag == Parts));
        t.game->world().applyJob("m", JobState::Accepted);
        t.run(4);
        CHECK((t.game->wayOpener() == lock.id) == leads);
        if (bag != Grinder) continue;
        t.game->placePlayer({225, 0, 1}, 0);
        t.run(0.2);
        t.use();
        t.run(3);
        for (const char* name : {"left", "right"}) CHECK(!doorOf(t.game->world().find(name))->locked());
        CHECK(t.game->wayOpener() == kNoEntity);
    }
}

TEST(town_turret_guards_and_comes_back) {
    Town t;
    t.files["projectile/a"] = "{ edit = { damageDecl = \"a\"; } }";
    CHECK(t.begin(rig::entity("bandit", "idAI2", rig::at(700, 60, 0) + "health = 60;\n" + rig::carries("weapon/club"))));
    t.run(0.3);
    CHECK(!t.game->useItem("deployable/thing"));
    t.game->give("deployable/thing", 1, true);
    CHECK(t.game->usable("deployable/thing") == "Set it up" && t.game->useItem("deployable/thing"));
    CHECK(t.game->inventory().count("deployable/thing") == 0);
    t.run(6);
    CHECK(t.game->bandits().size() == 1);
    if (!t.game->bandits().empty()) CHECK(t.game->bandits()[0]->dead());
    CHECK(t.game->hud().prompt == "Pick it up");
    t.use();
    t.run(0.1);
    CHECK(t.game->inventory().count("deployable/thing") == 1 && t.game->hud().prompt.empty());
}

TEST(town_infusions) {
    Town t;
    t.files["health/inventory/health/rush"] = "{ edit = { adrenalineBoost = 1; adrenalineDuration = 2; } }";
    t.files["health/inventory/health/builder"] = "{ edit = { maxHealthBoost = 10; } }";
    t.files["health/inventory/health/drip"] = "{ edit = { regenAmount = 0.5; regenDuration = 5; } }";
    CHECK(t.begin(""));
    for (const char* i : {"rush", "builder", "drip"}) t.game->give(std::string("inventory/health/") + i, 1, true);
    CHECK(t.game->useItem("inventory/health/builder") && t.game->hud().maxHealth == 110);
    CHECK(t.game->useItem("inventory/health/rush") && t.game->hud().maxHealth == 220 && t.game->hud().health == 220);
    t.run(2.1);
    CHECK(t.game->hud().maxHealth == 110 && t.game->hud().health == 110);
    t.game->hurtPlayer(80, {100, 0, 50}, kNoEntity);
    t.run(1 / 60.0);
    const float low = t.game->hud().health;
    CHECK(t.game->useItem("inventory/health/drip") && !t.game->useItem("inventory/health/drip"));
    t.run(1);
    CHECK_NEAR(t.game->hud().health, low + 10, 0.5f);
    t.run(6);  // it runs out
    // It lasts in the next level.
    t.game->store();
    CHECK(t.begin(""));
    CHECK(t.game->hud().maxHealth == 110);
}

TEST(town_infusions_do_more_for_an_engineer) {
    Town t;
    t.files["health/inventory/health/rush"] = "{ edit = { adrenalineBoost = 1; adrenalineDuration = 2; boostedAdrenalineDuration = 4; } }";
    t.files["health/inventory/health/builder"] = "{ edit = { maxHealthBoost = 10; boostedMaxHealthBoost = 12; } }";
    CHECK(t.begin(""));
    for (const char* i : {"inventory/health/rush", "inventory/health/builder", "playerarmor/fitter"}) t.game->give(i, 1, true);
    CHECK(t.game->useItem("inventory/health/builder") && t.game->hud().maxHealth == 112);
    CHECK(t.game->useItem("inventory/health/rush"));
    t.run(3);
    CHECK(t.game->hud().maxHealth == 224);
    t.run(1.2);
    CHECK(t.game->hud().maxHealth == 112);
}

TEST(town_workbench_stops_the_game) {
    Town t;
    CHECK(t.begin(""));
    t.game->openWorkbench();
    CHECK(t.game->screen() != nullptr);
    const double before = t.game->seconds();
    t.run(1);
    CHECK(t.game->seconds() == before);
    t.game->screen()->close();
    t.run(1);
    CHECK(!t.game->screen() && t.game->seconds() > before);
}

TEST(town_upgrade_is_fitted_at_once) {
    Town t;
    t.files["weapon/weapon/pistol"] =
        "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; upgradedClipSize = 15; } } firingInterval = 200; upgradeDeclList = { num = 1; item[0] = \"weaponupgrades/pistol_clip\"; } } }";
    CHECK(t.begin(""));
    t.game->give("weapon/pistol", 1, true);
    t.game->selectWeapon("weapon/pistol");
    t.run(1.5);
    t.game->refit();
    CHECK(t.game->gun().def().clipSize == 6);
    t.game->give("weaponupgrades/pistol_clip", 1, true);
    t.game->refit();
    CHECK(t.game->gun().def().clipSize == 15);
}
