#include "engine/game/play/gadget.h"


#include <algorithm>
#include <cmath>

#include "engine/game/play/inventory.h"

namespace rage::game {
namespace {

constexpr float kFrames = 60;  // the decls give turns for each picture of the game, which had sixty a second. A guess
constexpr float kSweep = 0.45f, kSweepSpeed = 0.7f;  // how far and how fast an idle head turns. Chosen by feel

const Field* edit(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->find("edit") : nullptr;
}

float within(const Field& f, const char* key, float fallback, float least, float most) { return clampf(float(f.number(key, fallback)), least, most); }

// Entities say what they inherit; the fields of their parents come first.
Field entityFields(DeclLibrary& decls, const std::string& def) {
    Field none;
    none.block = true;  // otherwise it would take the place of the others
    return decls.withInherited(def, none);
}

float toward(float from, float to, float most) { return from + clampf(to - from, -most, most); }

}  // namespace

bool isGadget(const std::string& item) {
    const std::string n = lowerName(item);
    for (const char* kind : {"deployable/", "vehicle/rcbombcontroller", "damageboost/", "inventory/authorityboost/", "inventory/monocular"})
        if (n.rfind(kind, 0) == 0) return true;
    return false;
}

// The same attacks as those of the hostile ones, whose behaviour they share; see sentrybot.cpp.
static std::vector<BotBlow> readBlows(DeclLibrary& decls, const Field& f) {
    const Field* b = edit(decls, "aibehavior", f.text("aiEditable.behaviors.decl"));
    if (!b || b->text("closeMeleePunchDamage").empty()) return {};
    const auto harm = [&](const std::string& name, float otherwise) {
        const Field* d = edit(decls, "damage", name);
        return d ? within(*d, "maxDamage", otherwise, 0, 1000) : otherwise;
    };
    const float close = within(*b, "closeMeleeDist", 110, 60, 160), strike = harm(b->text("closeMeleePunchDamage"), 50);
    std::vector<BotBlow> out = {{"combat/meleeforward", 0, close, -0.7f, 0.7f, strike}, {"combat/meleekick", 0, close, -0.6f, 0.6f, strike},
                                {"combat/meleeleft", 0, close, 0.7f, 2.3f, strike},     {"combat/meleeright", 0, close, -2.3f, -0.7f, strike},
                                {"combat/meleeback", 0, close, 2.3f, kPi, strike},      {"combat/meleeback", 0, close, -kPi, -2.3f, strike}};
    // Its clip names the damage of the leap.
    if (const float far = within(*b, "maxLeapAttackDistance", 0, 0, 1000); far > 180)
        out.push_back({"combat/leapattack", 180, far, -0.5f, 0.5f, harm("damage/ai/melee/sentrybot_heavy_strike", 150), true, within(*b, "leapAttackChance", 100, 0, 100) / 100});
    return out;
}

bool readGadget(DeclLibrary& decls, const std::string& item, GadgetDef& out) {
    using Kind = GadgetDef::Kind;
    out = GadgetDef();
    const std::string n = lowerName(item);
    if (!isGadget(n)) return false;
    GadgetDef g;
    g.item = n;
    const Field* e = nullptr;
    for (const char* type : {"inventoryitem", "damageboost", "authorityboost", "monocular"})
        if ((e = edit(decls, type, n))) break;
    if (!e) return false;
    g.name = e->text("displayName");
    g.useSound = e->text("dropSound", e->text("useSound"));
    g.entity = e->text("entityDef");
    if (n.rfind("damageboost/", 0) == 0) {
        g.kind = Kind::DamageBoost;
        // One of them leaves the numbers out, so these are what the game takes then: it is called quad damage.
        g.factor = within(*e, "damageBoostMultiplier", 4, 1, 1000);
        g.seconds = within(*e, "damageBoostDuration", 30, 1, 3600);
    } else if (n.rfind("inventory/authorityboost/", 0) == 0) {
        g.kind = Kind::DamageBoost;
        g.seconds = within(*e, "duration", 45, 1, 3600);
        g.engineerSeconds = within(*e, "boostedDuration", g.seconds, 1, 3600);
        // What it does goes by the upgrades that he has. Of the three only this one is ever given.
        for (const Field* i : e->list("itemEffects"))
            if (i->number("damageBoostMultiplier") > 1) g.factor = within(*i, "damageBoostMultiplier", 1, 1, 1000), g.needs = lowerName(i->text("upgradeItem"));
    } else if (n == "inventory/monocular") {
        g.kind = Kind::Monocular;
        g.model = e->text("handsModelMD6");
        g.zoomFov = radians(within(*e, "zoom.zoomedFOV", 25, 1, 120));
        g.zoomTurn = within(*e, "zoom.sensitivity_scale", 0.15f, 0.01f, 1);
        g.zoomSeconds = within(*e, "zoom.zoomTime", 300, 1, 5000) / 1000;
    } else {
        const Field* def = g.entity.empty() ? nullptr : decls.entityDef(g.entity);
        if (!def) return false;
        const std::string type = def->text("class");
        const Field f = entityFields(decls, g.entity);
        g.model = f.text("renderModelInfo.model");
        g.health = within(f, "health", 100, 1, 100000);
        if (const std::string better = e->text("boostEntityDef"); !better.empty() && decls.entityDef(better)) {
            g.engineerEntity = better;
            g.engineerHealth = std::max(g.health, within(entityFields(decls, better), "health", g.health, 1, 100000));
        }
        std::string weapon;
        if (type == "idTurret") {
            g.kind = Kind::Turret;
            weapon = f.text("weapon.decl");
            g.head = f.text("nameRotation", "head");
            g.readySound = f.text("soundDoneInit"), g.foundSound = f.text("soundTargetAquired"), g.deathSound = f.text("soundDying");
        } else if (type == "idAI2") {
            g.kind = Kind::Bot;
            g.speed = within(f, "aiConstants.movement.moveSpeed.maxRange", 260, 20, 2000);
            g.deathSound = f.text("aiEditable.sounds.sndDeath");
            g.blows = readBlows(decls, f);
            for (const Field* part : f.list("actorEditable.damageGroups")) g.takes[lowerName(part->text("groupName"))] = within(*part, "damageScale", 1, 0, 100);
            if (const Field* b = edit(decls, "aibehavior", f.text("aiEditable.behaviors.decl"))) {
                // The better one says 1, which is never: by then it is broken.
                g.staggerShare = within(*b, "damageBehaviors.staggerThresholdStanding", 0, 0, 1);
                g.blowWaitMost = within(*b, "maxCloseMeleeInterval", 500, 0, 60000) / 1000;
                g.blowWaitLeast = std::min(g.blowWaitMost, within(*b, "minCloseMeleeInterval", 500, 0, 60000) / 1000);
                g.staggerWait = within(*b, "damageBehaviors.minStaggerPainInterval", 2000, 0, 60000) / 1000;
            }
            for (const Field* i : f.list("startingInventory"))
                if (weapon.empty() && isWeapon(i->text("inventoryDecl"))) weapon = i->text("inventoryDecl");
        } else if (type.rfind("idVehicle", 0) == 0) {
            g.kind = Kind::BombCar;
            g.range = within(f, "remoteRange", 1650, 100, 100000);
            g.noise = within(f, "remoteStaticRange", g.range / 3, 0, g.range);
            g.scraps = f.text("rcBombDropItem");
            // It carries a weapon whose ammunition is the bomb.
            const std::vector<std::string> weapons = f.names("startingWeapons");
            const Field* w = weapons.empty() ? nullptr : edit(decls, "vehicleweapon", weapons[0]);
            const Field* ammo = w ? edit(decls, "ammo", w->text("initialAmmoDecl")) : nullptr;
            g.bomb = ammo ? ammo->text("projectileDecl") : "";
        } else {
            return false;
        }
        if (g.kind == Kind::Turret || g.kind == Kind::Bot) {
            if (!readWeapon(decls, weapon, g.weapon)) return false;
            g.weapon.hitscan = true;
        }
    }
    out = std::move(g);
    return true;
}

std::vector<LootItem> takeApart(DeclLibrary& decls, const GadgetDef& g, float health, std::mt19937& rng) {
    // The lists go from all of it to scrap. Where one ends and the next begins is a guess.
    const Field f = entityFields(decls, g.entity);
    const std::vector<const Field*> boxes = f.list("disassembleLoot.lootBoxes");
    if (boxes.empty()) {
        LootItem same;
        same.item = g.item, same.count = 1;
        return {same};
    }
    size_t which = 0;
    if (health < 0.99f && boxes.size() > 1) which = 1 + std::min(boxes.size() - 2, size_t((1 - clampf(health, 0, 1)) * float(boxes.size() - 1)));
    return rollLoot(boxes[which]->list("loot"), rng);
}

SentryTuning sentryTuning(DeclLibrary& decls, const GadgetDef& g) {
    SentryTuning t;
    t.interval = clampf(g.weapon.interval, 0.03f, 5);
    if (g.weapon.range > 0) t.range = g.weapon.range;
    if (g.kind == GadgetDef::Kind::Bot) {
        // It turns its whole body, and has eyes all around.
        const Field f = entityFields(decls, g.entity);
        t.turnRate = radians(within(f, "aiConstants.movement.bodyTurnRate.maxRange", 360, 10, 3600));
        t.pitchRate = t.turnRate;
        t.view = kPi;
        // The hostile ones have the same weapon, and the same pauses.
        t.burstMost = clampf(g.weapon.burstMax, 0.1f, 60), t.burstLeast = clampf(g.weapon.burstMin, 0.1f, t.burstMost);
        t.restMost = clampf(g.weapon.pauseMax, 0, 60), t.restLeast = clampf(g.weapon.pauseMin, 0, t.restMost);
        return t;
    }
    const Field f = entityFields(decls, g.entity);
    t.turnRate = radians(within(f, "turnSpeed", 0.5f, 0.01f, 60) * kFrames);
    t.pitchRate = radians(within(f, "pitchSpeed", 0.5f, 0.01f, 60) * kFrames);
    t.maxTurn = radians(within(f, "maxTurnAngle", 90, 1, 180));
    t.view = radians(within(f, "turretFOV", 45, 1, 180));
    t.fireWithin = radians(within(f, "maxFireAngle", 5, 0.5f, 90));
    t.ready = within(f, "initTime", 2000, 0, 60000) / 1000;
    t.windup = within(f, "windupTime", 30, 0, 600) / kFrames;
    t.suppress = within(f, "suppresingFireTime", 0, 0, 60);
    return t;
}

Sentry::Did Sentry::step(float dt, Vec3 eye, float feetYaw, const std::vector<Foe>& foes) {
    Did did;
    const bool slept = !awake();
    age_ += dt;
    if (!awake()) return did;
    did.woke = slept;
    wait_ = std::max(wait_ - dt, -dt), rest_ = std::max(rest_ - dt, 0.0f);

    const auto turnTo = [&](Vec3 at) { return std::remainder(std::atan2(at.y - eye.y, at.x - eye.x) - feetYaw, 2 * kPi); };
    const auto reachable = [&](const Foe& f) { return f.clear && length(f.at - eye) <= tuning_.range && std::fabs(turnTo(f.at)) <= tuning_.maxTurn; };
    const Foe* foe = nullptr;
    for (const Foe& f : foes)
        if (f.id == target_ && target_ != kNoEntity && reachable(f)) foe = &f;
    if (!foe) {
        // The closest one it can see from where it looks. Whoever stands right behind it is not noticed.
        float best = 1e30f;
        for (const Foe& f : foes) {
            const float d = length(f.at - eye);
            if (!reachable(f) || d >= best || std::fabs(std::remainder(turnTo(f.at) - yaw_, 2 * kPi)) > tuning_.view) continue;
            best = d, foe = &f;
        }
        if (foe) did.found = foe->id != target_, target_ = foe->id, aimed_ = 0;
    }
    // Only who hides is fired at, not who is dead.
    const bool hides = !foe && target_ != kNoEntity && unseen_ < tuning_.suppress && std::any_of(foes.begin(), foes.end(), [&](const Foe& f) { return f.id == target_; });
    if (foe) last_ = foe->at, unseen_ = 0;
    else if (target_ != kNoEntity && (unseen_ += dt) > (hides ? std::max(tuning_.suppress, tuning_.forget) : tuning_.forget)) target_ = kNoEntity, did.lost = true, sweep_ = 0;

    const bool around = tuning_.maxTurn >= kPi - 0.01f;
    float yaw = yaw_, pitch = 0;
    if (target_ != kNoEntity) {
        const Vec3 d = last_ - eye;
        yaw = clampf(turnTo(last_), -tuning_.maxTurn, tuning_.maxTurn);
        pitch = clampf(std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)), -tuning_.maxPitch, tuning_.maxPitch);
        // A head that turns all the way takes the short way around.
        if (around) yaw = yaw_ + std::remainder(yaw - yaw_, 2 * kPi);
    } else {
        sweep_ += dt;
        // One that can turn all the way goes round and round.
        yaw = around ? yaw_ + std::min(kSweepSpeed, tuning_.turnRate) * dt : std::sin(sweep_ * kSweepSpeed) * std::min(kSweep, tuning_.maxTurn);
    }
    yaw_ = toward(yaw_, yaw, tuning_.turnRate * dt);
    pitch_ = toward(pitch_, pitch, tuning_.pitchRate * dt);
    const bool on = (foe || hides) && std::fabs(yaw_ - yaw) <= tuning_.fireWithin && std::fabs(pitch_ - pitch) <= tuning_.fireWithin;
    if (around) yaw_ = std::remainder(yaw_, 2 * kPi);
    if (!on) return did;
    aimed_ += dt;
    if (aimed_ < tuning_.windup) return did;
    if (tuning_.burstMost > 0) {
        const auto between = [&](float a, float b) { return std::uniform_real_distribution<float>(a, std::max(a, b))(rng_); };
        if (rest_ > 0) return did;
        if (burst_ <= 0) burst_ = between(tuning_.burstLeast, tuning_.burstMost);
        if ((burst_ -= dt) <= 0) return burst_ = 0, rest_ = between(tuning_.restLeast, tuning_.restMost), did;
    }
    for (; wait_ <= 0 && did.shots < 8; wait_ += tuning_.interval) ++did.shots;
    return did;
}

}  // namespace rage::game
