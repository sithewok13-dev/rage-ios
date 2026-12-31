#include "engine/game/town/town_part.h"

#include <algorithm>
#include <cmath>

#include "engine/game/play/car_gadgets.h"
#include "engine/game/play/gadget.h"
#include "engine/game/play/part.h"
#include "engine/game/play/weapon_upgrades.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr const char* kStateKey = "town";
constexpr const char* kBetKey = "town bet";
constexpr const char* kLockClass = "idProp_LockGrinder";
constexpr const char* kGrindSound = "items/lockbreaker/sequence_2s";
constexpr const char* kErrorSound = "gui/menu/shared/error";
// By feel.
constexpr float kRegen = 20;          // health a second for a regenAmount of 1

// ---- What stands in the level. These only say that they were used; the part below does the rest.

class LockLogic : public EntityLogic {
public:
    const char* prompt(World&, const Entity&) override { return grinding_ ? nullptr : "Grind the lock open"; }
    void use(World& w, Entity& self, EntityId user) override {
        if (!grinding_) w.emit(Event::Type::Signal, self.id, user, "grind");
    }
    void grind(World& w, Entity& self) {
        grinding_ = true;
        // removeDelay is how long the broken one lies about; the sequence itself takes two seconds.
        w.after(self, 2, 0, w.player());
    }
    void timer(World& w, Entity& self, int, EntityId by) override {
        w.emit(Event::Type::Signal, self.id, by, "lock broken");
        w.activateTargets(self, by);
        w.remove(self.id);
    }
    void state(StateIo& io) override { io.io(grinding_); }
    void resumed(World& w, Entity& self) override {
        if (grinding_) grind(w, self);
    }

private:
    bool grinding_ = false;
};

class TableLogic : public EntityLogic {
public:
    TableLogic(const char* what, const char* prompt, bool open = false) : what_(what), prompt_(prompt), open_(open) {}
    // Some tables are only for who is invited: a conversation starts them.
    const char* prompt(World&, const Entity& self) override { return open_ || self.fields.boolean("playerUsable", true) ? prompt_ : nullptr; }
    void use(World& w, Entity& self, EntityId user) override { w.emit(Event::Type::Signal, self.id, user, what_); }
    void activate(World& w, Entity& self, EntityId by) override { use(w, self, by); }

private:
    const char *what_, *prompt_;
    bool open_;
};

class TownPart : public GamePart {
public:
    const char* name() const override { return "town"; }

    void classes(World& w) override {
        w.registerClass(kLockClass, [] { return std::make_unique<LockLogic>(); });
        w.registerClass("idMiniGameVolume_Dice", [] { return std::make_unique<TableLogic>("play dice", "Play Tombstones"); });
        w.registerClass("idMiniGameVolume_TripleF", [] { return std::make_unique<TableLogic>("play fillet", "Play Five Finger Fillet"); });
        // Nobody invites to this one: it is the banjo player himself whom one walks up to.
        w.registerClass("idMiniGameVolume_Twitch", [] { return std::make_unique<TableLogic>("play strum", "Play Strum", true); });
    }

    void begin(Game& g) override {
        story_ = g.story();
        World& w = g.world();
        returnBet(g, kBetKey);
        if (story_)
            if (const auto it = story_->extras().find(kStateKey); it != story_->extras().end()) {
                StateIo io(it->second);
                Body b;
                b.state(io);
                if (!io.failed()) body_ = b;
                else body_.extra = b.extra;  // earlier versions cut the rest off when a cure had just run out
            }
        if (Entity* self = w.get(w.player()); self && self->actor) {
            base_ = self->actor->maxHealth;
            // More than usual was cut off when the player came in.
            const bool whole = self->actor->health >= base_;
            self->actor->maxHealth = most();
            if (whole && body_.health > base_) self->actor->health = std::min(body_.health, most());
        }
        // The hands on the table are for the one who plays; the screen has its own.
        for (const Entity& e : w.entities())
            if (e.className == "idMiniGameVolume_TripleF")
                if (const Entity* hands = w.find(e.fields.text("hands"))) w.setHidden(hands->id, true);
        for (const Entity& e : w.entities()) {
            if (!g.people() || !g.people()->find(e.id)) continue;
            Merchant m = readMerchant(e.fields);
            if (m.empty()) continue;
            g.people()->serve(e.id);
            merchants_.emplace(e.id, std::move(m));
        }
    }

    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }
    void openWorkbench(Game& g) override {
        if (screen() || !g.playerAlive()) return;
        Uses u;
        u.usable = [&g](const std::string& i) { return g.usable(i); };
        u.use = [&g](const std::string& i) { return g.useItem(i); };
        open(g, makeWorkScreen(*g.assets().decls, purseOf(g), texts(g), std::move(u)));
    }

    bool holds(Game& g) override {
        if (!screen_ || !screen_->pauses()) return false;
        tellSounds(g);
        if (screen_->closed()) shut(g);
        return screen_ != nullptr;
    }

    std::string usable(Game& g, const std::string& item) override {
        const Field* e = findGoods(*g.assets().decls, item);
        if (!e || g.inventory().count(item) <= 0) return {};
        return e->number("adrenalineBoost") > 0 || e->number("maxHealthBoost") > 0 || e->number("regenAmount") > 0 ? "Use" : "";
    }

    bool useItem(Game& g, const std::string& item) override {
        if (usable(g, item).empty() || !g.playerAlive() || g.driving()) return false;
        const Field* e = findGoods(*g.assets().decls, item);
        // Some of them do more for an engineer.
        const auto much = [&, better = g.engineer()](const char* key, const char* boosted, double fallback = 0) {
            const double plain = e->number(key, fallback);
            return float(better ? std::max(plain, e->number(boosted, plain)) : plain);
        };
        const auto seconds = [&](const char* key, const char* boosted, float fallback) { return clampf(much(key, boosted, fallback), 1, 600); };
        if (!g.spend(item, 1)) return false;
        Actor& self = *g.world().get(g.world().player())->actor;
        if (const float more = clampf(float(e->number("adrenalineBoost")), 0, 4); more > 0) {
            body_.rush = seconds("adrenalineDuration", "boostedAdrenalineDuration", 60), body_.rushBy = more;
            self.maxHealth = most(), self.health = most();
        }
        if (const float more = clampf(much("maxHealthBoost", "boostedMaxHealthBoost"), 0, 100); more > 0) {
            body_.extra = std::min(body_.extra + more, 500.0f);
            self.maxHealth = most(), self.health = std::min(self.health + more, most());
        }
        if (const float rate = clampf(float(e->number("regenAmount")), 0, 4); rate > 0) body_.heal = seconds("regenDuration", "boostedRegenDuration", 90), body_.healBy = rate;
        g.sound(e->text("useSound"), g.playerEye(), uint64_t(g.world().player()));
        return true;
    }

    void step(Game& g, const GameInput&) override {
        World& w = g.world();
        if (screen_) {
            if (!screen_->pauses()) screen_->step(kDt);
            tellSounds(g);
            if (screen_->closed()) shut(g);
        }
        if (g.people())
            if (const EntityId who = g.people()->takeServed(); who != kNoEntity && !screen_)
                if (const auto it = merchants_.find(who); it != merchants_.end()) {
                    const Person* p = g.people()->find(who);
                    serving_ = who;
                    open(g, makeShopScreen(*g.assets().decls, w.jobs(), it->second, purseOf(g), texts(g), p ? p->name() : ""));
                }
        Entity* self = w.get(w.player());
        if (self && self->actor && !self->actor->dead) {
            body_.rush = std::max(0.0f, body_.rush - kDt);
            if (body_.heal > 0) body_.heal = std::max(0.0f, body_.heal - kDt), self->actor->health += body_.healBy * kRegen * kDt;
            self->actor->maxHealth = most();
            self->actor->health = std::min(self->actor->health, most());
            body_.health = self->actor->health;
        } else if (self && self->actor) {
            body_.rush = body_.heal = 0;
        }
    }

    void event(Game& g, const Event& e) override {
        World& w = g.world();
        if (e.type == Event::Type::Died && e.entity == w.player() && screen_) {
            // A bet that still lies there is lost with him.
            screen_.reset();
            if (story_) keepBet(*story_, kBetKey, nullptr);
            return;
        }
        Entity* self = e.type == Event::Type::Signal ? w.get(e.entity) : nullptr;
        if (!self) return;
        const bool player = e.other == w.player();
        if (e.text == "grind" && player) {
            auto* lock = dynamic_cast<LockLogic*>(self->logic.get());
            const std::string need = lowerName(self->fields.text("requiredInvDecl", "inventory/lockgrinder"));
            if (!lock) return;
            if (!g.spend(need, 1)) {
                g.sound(kErrorSound, g.playerEye());
                std::string how = howToMake(g, need, false);
                if (const size_t at = how.find(" (bag)"); at != std::string::npos) how.erase(at, 6);  // a message is the same for a controller
                g.tell("You need a lock grinder. " + (how.empty() ? "Make one at the workbench in your inventory." : how));
                return;
            }
            lock->grind(w, *self);
            g.sound(kGrindSound, self->origin, uint64_t(self->id));
        } else if (e.text == "lock broken") {
            g.sound(self->fields.text("sound_break"), self->origin, uint64_t(self->id));
            g.flash(self->origin, 60);
            // Both leaves, where there are two.
            for (const EntityId id : Openers::heldBy(w, *self)) {
                Entity* leaf = w.get(id);
                doorOf(leaf)->setLocked(w, *leaf, false);
                doorOf(leaf)->open(w, *leaf, w.player());
            }
        } else if (e.text == "play dice" && !screen_) {
            open(g, makeDiceScreen(purseOf(g), readTable(self->fields), uint32_t(g.rng()())));
        } else if (e.text == "play fillet" && !screen_) {
            open(g, makeFilletScreen(purseOf(g), readTable(self->fields), uint32_t(g.rng()())));
        } else if (e.text == "play strum" && !screen_) {
            open(g, makeStrumScreen(purseOf(g), readTable(self->fields), readStrum(self->fields), uint32_t(g.rng()())));
        }
    }

    // What belongs to the level is with its entities; the player's body goes with him.
    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (io.reading() || !story_) return;
        StateIo own;
        body_.state(own);
        story_->extras()[kStateKey] = std::move(own.bytes());
        keepBet(*story_, kBetKey, screen_.get());
    }

private:
    struct Body {
        float extra = 0;                 // health for good
        float rush = 0, rushBy = 0;      // seconds left of adrenaline, and the share of health it adds
        float heal = 0, healBy = 0;
        float health = 0;
        void state(StateIo& io) {
            uint8_t version = 1;
            io.io(version);
            if (version != 1) return io.fail();
            for (float* f : {&extra, &rush, &rushBy, &heal, &healBy, &health}) {
                if (!io.reading()) *f = std::isfinite(*f) ? clampf(*f, 0, 10000) : 0;
                io.io(*f);
                if (!io.failed() && *f >= 0 && *f <= 10000) continue;
                *f = 0;
                return io.fail();
            }
        }
    };
    float most() const { return (base_ + body_.extra) * (body_.rush > 0 ? 1 + body_.rushBy : 1); }
    TextSource texts(Game& g) const {
        const GameAssets& a = g.assets();
        return [&a](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
    }

    void open(Game& g, std::unique_ptr<Screen> s) {
        had_ = purseOf(g).items();
        screen_ = std::move(s);
        g.log("screen opened");
    }
    void shut(Game& g) {
        screen_.reset();
        if (story_) keepBet(*story_, kBetKey, nullptr);
        if (serving_ != kNoEntity && g.people()) g.people()->cutShort(g.world(), serving_);
        serving_ = kNoEntity;
        // Something new for the weapon in the hands.
        const auto upgrades = [](std::vector<std::string> v) {
            v.erase(std::remove_if(v.begin(), v.end(), [](const std::string& i) { return i.rfind("weaponupgrades/", 0) != 0; }), v.end());
            return v;
        };
        if (upgrades(had_) != upgrades(purseOf(g).items())) g.refit();
        g.log("screen closed");
    }
    void tellSounds(Game& g) {
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
    }

    Story* story_ = nullptr;
    Body body_;
    float base_ = 100;
    std::map<EntityId, Merchant> merchants_;
    std::unique_ptr<Screen> screen_;
    EntityId serving_ = kNoEntity;
    std::vector<std::string> had_;
};

}  // namespace

// To look into, not to take from.
static Purse bagOf(const Game& g) {
    Purse p;
    p.count = [&g](const std::string& i) { return g.inventory().count(i); };
    p.give = [](const std::string&, int) { return 0; };
    p.take = [](const std::string&, int) { return false; };
    p.items = [&g] {
        std::vector<std::string> out;
        for (const Inventory::Weapon& w : g.inventory().weapons()) out.push_back(w.name);
        for (const auto& [item, n] : g.inventory().state().items)
            if (n > 0) out.push_back(item);
        return out;
    };
    return p;
}

Purse purseOf(Game& g) {
    Purse p = bagOf(g);
    p.give = [&g](const std::string& i, int n) { return g.give(i, n, true); };
    p.take = [&g](const std::string& i, int n) { return g.spend(i, n); };
    return p;
}

void keepBet(Story& story, const std::string& key, const Screen* on) {
    int64_t bet = on ? on->onTable() : 0;
    if (bet <= 0) return void(story.extras().erase(key));
    StateIo io;
    io.io(bet);
    story.extras()[key] = std::move(io.bytes());
}

void returnBet(Game& g, const std::string& key) {
    if (!g.story()) return;
    const auto it = g.story()->extras().find(key);
    if (it == g.story()->extras().end()) return;
    StateIo io(it->second);
    int64_t bet = 0;
    io.io(bet);
    g.story()->extras().erase(it);
    if (io.failed() || bet <= 0) return;
    g.give(kDollars, int(std::min<int64_t>(bet, 1000000)), true);
    g.log("the bet comes back: " + std::to_string(bet));
}

bool canMake(const Game& g, const std::string& item) {
    const Workbench bench(*g.assets().decls, bagOf(g));
    const std::vector<Recipe> all = bench.recipes();
    return std::any_of(all.begin(), all.end(), [&](const Recipe& r) { return sameName(r.makes, item) && bench.times(r) > 0; });
}

std::string howToMake(const Game& g, const std::string& item, bool pad) {
    if (canMake(g, item)) return std::string("You have the parts for one: open the inventory (") + (pad ? "[Options]" : "bag") + ") and choose Workbench.";
    DeclLibrary& decls = *g.assets().decls;
    const Purse bag = bagOf(g);
    std::vector<std::string> missing;
    bool plan = false;
    for (const Recipe& r : Workbench(decls, bag).recipes()) {
        if (!sameName(r.makes, item)) continue;
        plan = true;
        for (const Recipe::Part& p : r.parts) {
            Goods what;
            const std::string name = bag.count(p.item) < p.count && readGoods(decls, p.item, what) ? g.assets().strings.get(what.name, "") : "";
            if (!name.empty()) missing.push_back(name);
        }
        break;
    }
    if (!plan) return {};
    std::string text = "The workbench in your inventory makes one";
    for (size_t i = 0; i < missing.size(); ++i) text += (i == 0 ? ". You still need " : i + 1 == missing.size() ? " and " : ", ") + missing[i];
    return text + ".";
}

void addTownNeeds(DeclLibrary& decls, const Field& entity, std::vector<std::string>& items) {
    for (const Merchant::List& l : readMerchant(entity).lists)
        for (const std::string& i : l.items) {
            Recipe r;
            const std::string& thing = readRecipe(decls, i, r) ? r.makes : i;
            if ((isWeapon(thing) || isThrowable(thing)) && hasUse(decls, thing)) items.push_back(thing);
        }
}

bool hasUse(DeclLibrary& decls, const std::string& item) {
    const std::string n = lowerName(item);
    const auto starts = [&](const char* with) { return n.rfind(with, 0) == 0; };
    if (GadgetDef g; isGadget(n)) return readGadget(decls, n, g);
    if (starts("deployable/") || starts("inventory/authorityboost/")) return false;
    // What the vehicle can take so far; see play/car_combat.cpp.
    CarGadgetDef c;
    if (starts("vehicle/quickuse/")) return n == "vehicle/quickuse/repairbot" || n == "vehicle/quickuse/health" || readCarGadget(decls, n, c);
    // Three of them are for weapons that do not know them.
    if (starts("weaponupgrades/")) {
        const Field* u = findGoods(decls, n);
        std::string weapon = u ? lowerName(u->text("weaponToUpgrade")) : std::string();
        weapon.erase(std::remove(weapon.begin(), weapon.end(), '_'), weapon.end());
        const std::vector<WeaponUpgrade> known = upgradesOf(decls, "weapon/" + weapon);
        return std::any_of(known.begin(), known.end(), [&](const WeaponUpgrade& k) { return k.item == n; });
    }
    if (Recipe r; starts("inventory/recipes/") && readRecipe(decls, n, r)) return hasUse(decls, r.makes);
    return true;
}

std::unique_ptr<GamePart> makeTownPart() { return std::make_unique<TownPart>(); }

}  // namespace rage::game
