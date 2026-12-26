#include "engine/game/town/town_part.h"

#include <algorithm>
#include <cmath>

#include "engine/anim/pose.h"
#include "engine/game/world/entities_regime.h"
#include "engine/game/play/part.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr const char* kStateKey = "town";
constexpr const char* kLockClass = "idProp_LockGrinder";
constexpr const char* kGrindSound = "items/lockbreaker/sequence_2s";
constexpr const char* kErrorSound = "gui/menu/shared/error";
// By feel.
constexpr float kLockReach = 130;     // from a lock to the door it holds
constexpr float kPutAhead = 80;       // units in front of the player
constexpr float kGunRange = 1600;
constexpr float kGunTurn = 3.2f;      // radians a second
constexpr float kGunSpread = 1.6f;    // degrees
constexpr float kGunHurt = 3;         // health a second that each one who can see it takes off
constexpr float kRegen = 20;          // health a second for a regenAmount of 1
constexpr size_t kMostGuns = 8;
constexpr float kGunRoom = 45;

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
    TableLogic(const char* what, const char* prompt) : what_(what), prompt_(prompt) {}
    // Some tables are only for who is invited: a conversation starts them.
    const char* prompt(World&, const Entity& self) override { return self.fields.boolean("playerUsable", true) ? prompt_ : nullptr; }
    void use(World& w, Entity& self, EntityId user) override { w.emit(Event::Type::Signal, self.id, user, what_); }
    void activate(World& w, Entity& self, EntityId by) override { use(w, self, by); }

private:
    const char *what_, *prompt_;
};

// The ones of the level get their power from elsewhere, or not.
class GunLogic : public PoweredLogic {
public:
    void spawn(World& w, Entity& self) override {
        PoweredLogic::spawn(w, self);
        health_ = clampf(float(self.fields.number("health", 100)), 1, 10000);
    }
    const char* prompt(World& w, const Entity& self) override { return ours(w, self) ? "Take the turret" : nullptr; }
    void use(World& w, Entity& self, EntityId user) override {
        if (ours(w, self)) w.emit(Event::Type::Signal, self.id, user, "take turret");
    }
    void state(StateIo& io) override {
        io.io(health_), io.io(ours_);
        if (!io.reading() || io.left() > 1) PoweredLogic::state(io);  // earlier saves end here, but for a flag that all have
    }
    static bool ours(World&, const Entity& self) {
        const auto* l = dynamic_cast<const GunLogic*>(self.logic.get());
        return l && l->ours_;
    }
    float health_ = 100;
    bool ours_ = false;  // put there by the player
};

const Field* deployedDef(DeclLibrary& decls, const std::string& item) {
    const std::string n = lowerName(item);
    const Field* e = n.rfind("deployable/", 0) == 0 ? findGoods(decls, n) : nullptr;
    const Field* def = e && !e->text("entityDef").empty() ? decls.entityDef(e->text("entityDef")) : nullptr;
    return def && def->text("class") == "idTurret" ? def : nullptr;
}

class TownPart : public GamePart {
public:
    const char* name() const override { return "town"; }

    void classes(World& w) override {
        w.registerClass(kLockClass, [] { return std::make_unique<LockLogic>(); });
        w.registerClass("idMiniGameVolume_Dice", [] { return std::make_unique<TableLogic>("play dice", "Play Tombstones"); });
        w.registerClass("idMiniGameVolume_TripleF", [] { return std::make_unique<TableLogic>("play fillet", "Play Five Finger Fillet"); });
        w.registerClass("idTurret", [] { return std::make_unique<GunLogic>(); });
    }

    void begin(Game& g) override {
        story_ = g.story();
        World& w = g.world();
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
        for (const Entity& e : w.entities()) {
            if (e.className == "idTurret" && GunLogic::ours(w, e) && !e.removed) guns_.push_back(gun(g, e));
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
        if (deployedDef(*g.assets().decls, item)) return "Put it up";
        return e->number("adrenalineBoost") > 0 || e->number("maxHealthBoost") > 0 || e->number("regenAmount") > 0 ? "Use" : "";
    }

    bool useItem(Game& g, const std::string& item) override {
        if (usable(g, item).empty() || !g.playerAlive() || g.driving()) return false;
        const Field* e = findGoods(*g.assets().decls, item);
        if (deployedDef(*g.assets().decls, item)) return putUp(g, item, e->text("entityDef"));
        const auto seconds = [&](const char* key, float fallback) { return clampf(float(e->number(key, fallback)), 1, 600); };
        if (!g.spend(item, 1)) return false;
        Actor& self = *g.world().get(g.world().player())->actor;
        if (const float more = clampf(float(e->number("adrenalineBoost")), 0, 4); more > 0) {
            body_.rush = seconds("adrenalineDuration", 60), body_.rushBy = more;
            self.maxHealth = most(), self.health = most();
        }
        if (const float more = clampf(float(e->number("maxHealthBoost")), 0, 100); more > 0) {
            body_.extra = std::min(body_.extra + more, 500.0f);
            self.maxHealth = most(), self.health = std::min(self.health + more, most());
        }
        if (const float rate = clampf(float(e->number("regenAmount")), 0, 4); rate > 0) body_.heal = seconds("regenDuration", 90), body_.healBy = rate;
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
        if (g.phase() == Game::Phase::Playing)
            for (Gun& gun : guns_) aim(g, gun);
        guns_.erase(std::remove_if(guns_.begin(), guns_.end(), [](const Gun& x) { return x.gone; }), guns_.end());
    }

    void event(Game& g, const Event& e) override {
        World& w = g.world();
        if (e.type == Event::Type::Died && e.entity == w.player() && screen_) {
            // A bet that still lies there is lost with him.
            screen_.reset();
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
                g.tell("You need a lock grinder. Make one at the workbench in your inventory.");
                return;
            }
            lock->grind(w, *self);
            g.sound(kGrindSound, self->origin, uint64_t(self->id));
        } else if (e.text == "lock broken") {
            g.sound(self->fields.text("sound_break"), self->origin, uint64_t(self->id));
            g.flash(self->origin, 60);
            Entity* nearest = nullptr;
            float best = kLockReach;
            for (const Entity& d : w.entities()) {
                const DoorLogic* door = d.present() ? doorOf(w.get(d.id)) : nullptr;
                if (!door || !door->locked()) continue;
                if (const float away = length(d.origin - self->origin); away < best) best = away, nearest = w.get(d.id);
            }
            if (!nearest) return;
            DoorLogic* door = doorOf(nearest);
            door->setLocked(w, *nearest, false);
            door->open(w, *nearest, w.player());
        } else if (e.text == "play dice" && !screen_) {
            open(g, makeDiceScreen(purseOf(g), readTable(self->fields), uint32_t(g.rng()())));
        } else if (e.text == "play fillet" && !screen_) {
            open(g, makeFilletScreen(purseOf(g), readTable(self->fields), uint32_t(g.rng()())));
        } else if (e.text == "take turret" && player) {
            for (Gun& gun : guns_)
                if (gun.entity == self->id && g.give(gun.item, 1) > 0) gun.gone = true;
            if (std::any_of(guns_.begin(), guns_.end(), [&](const Gun& x) { return x.entity == self->id && x.gone; })) w.remove(self->id);
        }
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        for (Gun& gun : guns_) {
            const Entity* e = g.world().get(gun.entity);
            if (!e || !e->present() || !gun.model || gun.model->mesh == kNone) continue;
            pose(gun);
            std::vector<JointMatrix> palette;
            skinningPalette(gun.model->model.skeleton, gun.joints, palette);
            frame.pose(frame.add(gun.model->mesh, Mat4::translation(e->origin) * Mat4::rotationZ(gun.home)), palette.data(), palette.size());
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
    struct Gun {
        EntityId entity = kNoEntity;
        std::string item;
        WeaponDef weapon;
        const CharacterModel* model = nullptr;
        std::vector<JointMatrix> joints;
        int head = -1;
        float home = 0, reach = kPi / 2;      // where it was put up to look, and how far it turns from there
        float yaw = 0, pitch = 0, ready = 0, wait = 0, search = 0;
        EntityId target = kNoEntity;
        bool gone = false;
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

    // ---- Guns.

    Gun gun(Game& g, const Entity& e) const {
        Gun x;
        DeclLibrary& decls = *g.assets().decls;
        x.entity = e.id;
        x.item = e.fields.text("disassembleLoot.lootBoxes.item[0].loot.item[0].item", "deployable/turret");
        x.home = std::atan2(e.axis.x.y, e.axis.x.x);
        x.reach = radians(clampf(float(e.fields.number("maxTurnAngle", 90)), 10, 180));
        x.model = g.assets().model(e.fields.text("renderModelInfo.model"));
        if (x.model) x.head = x.model->model.skeleton.find(e.fields.text("nameRotation"));
        readWeapon(decls, e.fields.text("weapon.decl"), x.weapon);
        x.weapon.interval = clampf(x.weapon.interval, 0.06f, 1);
        return x;
    }

    bool putUp(Game& g, const std::string& item, const std::string& def) {
        World& w = g.world();
        if (!g.playerGrounded() || guns_.size() >= kMostGuns) return false;
        const Vec3 ahead = forwardFromAngles(g.yaw(), 0), eye = g.playerEye();
        TraceHit wall, floor;
        constexpr uint32_t solid = kContentsSolid | kContentsPlayerClip;
        // Right in front, on a floor that is about as high as the one he stands on.
        Vec3 at = eye + ahead * kPutAhead;
        if (g.solids().trace(eye, eye + ahead * (kPutAhead + 24), solid, wall)) at = wall.position - ahead * 30;
        if (length(Vec3{at.x - eye.x, at.y - eye.y, 0}) < 30 || !g.solids().trace(at, at - Vec3{0, 0, 170}, solid, floor) || floor.normal.z < 0.8f) return false;
        // Not into another one.
        for (const Gun& other : guns_)
            if (const Entity* e = w.get(other.entity); e && length(e->origin - floor.position) < kGunRoom) return false;
        const EntityId id = w.spawn(def, floor.position, Axis::fromAngles(0, g.yaw() * 180 / kPi, 0));
        Entity* e = w.get(id);
        auto* logic = e ? dynamic_cast<GunLogic*>(e->logic.get()) : nullptr;
        if (!logic || !g.spend(item, 1)) {
            if (e) w.remove(id);
            return false;
        }
        logic->ours_ = true;
        Gun x = gun(g, *e);
        x.item = item, x.ready = clampf(float(e->fields.number("initTime", 2000)) / 1000, 0, 10);
        guns_.push_back(std::move(x));
        g.sound("prop/turret/placeableturret/deploy", floor.position, uint64_t(id));
        return true;
    }

    void pose(Gun& gun) const {
        const Skeleton& s = gun.model->model.skeleton;
        Pose p = s.bind;
        if (gun.head >= 0) turnJoints(s, p, {{gun.head, 1}}, axisAngle({0, 0, 1}, gun.yaw) * axisAngle({0, 1, 0}, -gun.pitch));
        modelMatrices(s, p, gun.joints);
    }

    void aim(Game& g, Gun& gun) {
        World& w = g.world();
        Entity* e = w.get(gun.entity);
        auto* logic = e ? dynamic_cast<GunLogic*>(e->logic.get()) : nullptr;
        if (!logic || !e->present()) {
            gun.gone = !e || e->removed;
            return;
        }
        if (gun.ready > 0) {
            if ((gun.ready -= kDt) <= 0) g.sound(e->fields.text("soundDoneInit"), e->origin, uint64_t(e->id));
            return;
        }
        const Vec3 from = e->origin + Vec3{0, 0, 44};
        const auto turn = [&](Vec3 p) { return std::remainder(std::atan2(p.y - from.y, p.x - from.x) - gun.home, 2 * kPi); };
        Bandit* who = g.banditAt(gun.target);
        // Three times a second it looks for the nearest one.
        if ((gun.search -= kDt) <= 0) {
            gun.search = 0.33f;
            Bandit* best = nullptr;
            float least = std::min(kGunRange, gun.weapon.range);
            int watched = 0;
            for (const auto& b : g.bandits()) {
                const Entity* other = w.get(b->entity());
                if (!other || !other->present() || b->dead()) continue;
                const float away = length(b->chest() - from);
                if (away > kGunRange || !g.solids().sees(from, b->chest())) continue;
                watched += b->fighting() && away < 900;
                if (away < least && std::fabs(turn(b->chest())) <= gun.reach) least = away, best = b.get();
            }
            if (best && best != who) g.sound(e->fields.text("soundTargetAquired"), from, uint64_t(e->id));
            who = best;
            gun.target = who ? who->entity() : kNoEntity;
            logic->health_ -= kGunHurt * 0.33f * float(watched);
            if (logic->health_ <= 0) {
                g.sound(e->fields.text("soundDying"), from, uint64_t(e->id));
                g.flash(from, 90);
                gun.gone = true;
                w.remove(e->id);
                return;
            }
        }
        float yaw = 0, pitch = 0;
        Vec3 chest;
        if (who && !who->dead()) {
            chest = who->chest();
            const Vec3 d = chest - from;
            yaw = clampf(turn(chest), -gun.reach, gun.reach), pitch = clampf(std::atan2(d.z, length(Vec3{d.x, d.y, 0})), -0.7f, 0.7f);
        }
        const float most = kGunTurn * kDt;
        gun.yaw += clampf(yaw - gun.yaw, -most, most), gun.pitch += clampf(pitch - gun.pitch, -most, most);
        gun.wait -= kDt;
        if (!who || who->dead() || std::fabs(yaw - gun.yaw) > 0.06f || gun.wait > 0) return;
        gun.wait = gun.weapon.interval;
        const Vec3 way = spreadDirection(normalize(chest - from), radians(kGunSpread), g.rng());
        const Vec3 end = from + way * gun.weapon.range, muzzle = from + way * 34;
        TraceHit wall;
        const bool stopped = g.solids().trace(from, end, kContentsSolid | kContentsShotClip, wall);
        const Vec3 stop = stopped ? wall.position : end;
        BodyHit hit;
        Bandit* struck = g.bodyOn(from, stop, hit, kNoEntity);
        const Vec3 at = struck ? lerp(from, stop, hit.fraction) : stop;
        g.sound(gun.weapon.shotSound, from, uint64_t(e->id), "fire");
        g.flash(muzzle, 14);
        g.tracer(muzzle, at);
        if (struck) g.strikeBody(*struck, hit.box, gun.weapon.damage, at, way, w.player());
        else if (stopped) g.impact(wall, true);
    }

    Story* story_ = nullptr;
    Body body_;
    float base_ = 100;
    std::map<EntityId, Merchant> merchants_;
    std::unique_ptr<Screen> screen_;
    EntityId serving_ = kNoEntity;
    std::vector<std::string> had_;
    std::vector<Gun> guns_;
};

}  // namespace

Purse purseOf(Game& g) {
    Purse p;
    p.count = [&g](const std::string& i) { return g.inventory().count(i); };
    p.give = [&g](const std::string& i, int n) { return g.give(i, n, true); };
    p.take = [&g](const std::string& i, int n) { return g.spend(i, n); };
    p.items = [&g] {
        std::vector<std::string> out;
        for (const Inventory::Weapon& w : g.inventory().weapons()) out.push_back(w.name);
        for (const auto& [item, n] : g.inventory().state().items)
            if (n > 0) out.push_back(item);
        return out;
    };
    return p;
}

std::string deployedModel(DeclLibrary& decls, const std::string& item) {
    const Field* def = deployedDef(decls, item);
    return def ? def->text("edit.renderModelInfo.model") : std::string();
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
    if (starts("deployable/")) return deployedDef(decls, n) != nullptr;
    if (starts("vehicle/rcbomb") || starts("inventory/monocular") || starts("inventory/collectorcard/") || starts("inventory/cardsets/") || starts("damageboost/") || starts("inventory/authorityboost/")) return false;
    // What the vehicle can take so far; see play/car_combat.cpp.
    if (starts("vehicle/quickuse/")) return n == "vehicle/quickuse/repairbot" || n == "vehicle/quickuse/health";
    // What applyUpgrades knows.
    if (starts("weaponupgrades/"))
        if (const Field* u = findGoods(decls, n); u && (u->boolean("upgradeScope") || u->boolean("upgradeBoltAction"))) return false;
    if (Recipe r; starts("inventory/recipes/") && readRecipe(decls, n, r)) return hasUse(decls, r.makes);
    return true;
}

std::unique_ptr<GamePart> makeTownPart() { return std::make_unique<TownPart>(); }

}  // namespace rage::game
