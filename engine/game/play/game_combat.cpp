// The part of Game that deals with weapons: what the player holds, throws, hits and picks up, and what flies
// through the level.
#include "engine/game/play/game.h"
#include "engine/game/town/town_part.h"
#include "engine/game/town/upgrades.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kRunSpeed = 200;        // as in game.cpp; full spread by movement
constexpr float kShotNoise = 1500, kBlowNoise = 250, kBlastNoise = 2600;
constexpr float kAssistRange = 1088;
constexpr float kBlowAngle = 0.6f;      // half of the angle in front in which blows find someone
constexpr float kSearchReach = 100;
constexpr const char* kPistol = "weapon/pistol";
constexpr const char* kFists = "weapon/fists";
constexpr const char* kHandsModel = "player/fp_hands.md6";

bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

}  // namespace

// ---- What the player carries.

void Game::arm() {
    inventory_ = Inventory();
    hands_ = assets_.model(kHandsModel);
    held_ = spare_ = nullptr;
    handsPlayer_ = heldPlayer_ = ClipPlayer();
    gun_ = Gun();
    flying_.clear();
    switchTo_.clear(), throwing_.clear();
    switchFor_ = blowFor_ = blowAt_ = throwFor_ = throwAt_ = 0, grenadeWait_ = 8;
    combatHeld_ = thrown_ = false;
    DeclLibrary& decls = *assets_.decls;
    if (options_.inventory) {
        inventory_.restore(*options_.inventory);
    } else {
        bool armed = false, rounds = false;
        for (const Entity& e : world_->entities())
            if (e.name == "world" || e.className == "idWorldspawn")
                for (const Field* item : e.fields.list("devmapStartInventory")) {
                    const std::string name = item->text("item");
                    inventory_.give(decls, name, std::max(1, int(item->number("count", 1))));
                    armed |= isWeapon(name), rounds |= isAmmo(name);
                }
        if (!armed) inventory_.give(decls, kPistol);
        WeaponDef pistol;
        const std::string ammo = readWeapon(decls, kPistol, pistol) ? pistol.ammo : "";
        if (!armed || !rounds) inventory_.set(ammo, 50);
        // What is in the clip was among the rounds.
        if (Inventory::Weapon* w = inventory_.weapon(kPistol)) {
            w->clip = std::min(w->clip, inventory_.count(w->ammo));
            inventory_.take(w->ammo, w->clip);
        }
    }
    WeaponDef fists;
    if (readWeapon(decls, kFists, fists)) inventory_.give(decls, kFists);
    std::string first = inventory_.heldName();
    if (!inventory_.weapon(first)) first = inventory_.weapon(kPistol) ? kPistol : inventory_.weapons().empty() ? "" : inventory_.weapons()[0].name;
    if (!options_.inventory && inventory_.weapon(kPistol)) first = kPistol;
    equip(first);
}

void Game::equip(const std::string& name) {
    inventory_.hold(name);
    Inventory::Weapon* w = inventory_.held();
    WeaponDef def;
    DeclLibrary& decls = *assets_.decls;
    if (!w || !readWeapon(decls, w->name, def, w->ammo)) def = WeaponDef(), def.name = name, def.clipSize = 12;
    // Other rounds, if there are none of the kind it was loaded with.
    if (w && !def.melee && w->clip <= 0 && inventory_.count(def.ammo) == 0)
        for (const WeaponDef::Load& l : def.loads)
            if (l.clipSize > 0 && inventory_.count(l.ammo) > 0) {
                w->ammo = l.ammo;
                readWeapon(decls, w->name, def, w->ammo);  // not l.ammo, which goes with the old list
                break;
            }
    applyUpgrades(decls, purseOf(*this).items(), def);
    if (def.shotSound.empty() && sameName(name, kPistol)) def.shotSound = "weapon/pistol/normal/shot_01", def.lastShotSound = "weapon/pistol/normal/shot_last_01";
    held_ = assets_.model(def.handsModel);
    const auto seconds = [&](const char* alias, float fallback) {
        const auto clip = hands_ ? gunClip(hands_->model.def, def, alias) : nullptr;
        return clip ? clip->seconds() : fallback;
    };
    ReloadTimes times;
    if (def.shellsPerReload > 0) times = {seconds("reloadshellinto", 0.9f), seconds("reloadshellcycle", 0.7f), 0.8f * seconds("reloadshellout", 0.8f)};
    else times.load = std::max(0.8f, seconds("reload", 1.95f) - 0.35f);
    // A pump gun is as fast as the hand that works it.
    if (!def.timed) def.interval = clampf(0.9f * seconds("shoot", def.interval), 0.1f, 1.5f);
    gun_ = Gun();
    gun_.equip(def, w && !def.melee ? w->clip : 0, def.melee ? 0 : inventory_.count(def.ammo), times);
    if (w) w->ammo = lowerName(def.ammo);
    handsAlias_.clear();
    playHands("bringup", false);
    if (ticks_ > 0) gun_.busy(0.8f * seconds("bringup", 0.3f));
}

void Game::refit() {
    keepCount();
    equip(inventory_.heldName());
}

void Game::keepCount() {
    Inventory::Weapon* w = inventory_.held();
    if (!w || gun_.def().melee) return;
    w->clip = gun_.clip();
    if (!gun_.def().ammo.empty()) inventory_.set(gun_.def().ammo, gun_.reserve());
}

void Game::restock() {
    const Gun& g = gun_;
    if (!g.def().melee && g.clip() + g.reserve() < 2 * g.def().clipSize) gun_.addAmmo(2 * g.def().clipSize - g.clip() - g.reserve());
    keepCount();
    const Inventory::Weapon* pistol = inventory_.weapon(kPistol);
    WeaponDef def;
    if (!pistol || sameName(inventory_.heldName(), kPistol) || !readWeapon(*assets_.decls, kPistol, def) || def.ammo.empty()) return;
    const int missing = 2 * def.clipSize - pistol->clip - inventory_.count(def.ammo);
    if (missing > 0) inventory_.give(*assets_.decls, def.ammo, missing);
}

int Game::give(const std::string& item, int count, bool quiet) {
    const int before = inventory_.count(gun_.def().ammo);
    const int taken = inventory_.give(*assets_.decls, item, count);
    if (inventory_.count(gun_.def().ammo) != before && !gun_.def().melee) gun_.setReserve(inventory_.count(gun_.def().ammo));
    if (taken > 0 && !quiet) {
        const std::string name = itemName(item);
        if (!name.empty()) message({}, name + (taken > 1 ? " x" + std::to_string(taken) : ""), 2);
        sound(isBandage(item) ? "items/health/healthtape_pickup" : "ui/pickup/item", playerFeet());
    }
    return taken;
}

bool Game::spend(const std::string& item, int count) {
    if (!inventory_.take(item, count)) return false;
    if (sameName(item, gun_.def().ammo)) gun_.setReserve(inventory_.count(item));
    return true;
}

void Game::take(const std::vector<LootItem>& items) {
    std::string text;
    bool bandage = false;
    for (const LootItem& i : items) {
        const int n = give(i.item, i.count, true);
        if (n <= 0) continue;
        bandage |= isBandage(i.item);
        const std::string name = itemName(i.item);
        if (!name.empty()) text += (text.empty() ? "" : ", ") + name + (n > 1 ? " x" + std::to_string(n) : "");
        log("got " + i.item + " x" + std::to_string(n));
        // A new weapon wants to be tried.
        if (isWeapon(i.item) && ticks_ > 0) selectWeapon(i.item);
    }
    // News of the mission stay.
    if (ticks_ == 0 || text.empty()) return;
    if (title_.empty() || messageFor_ <= 0) message({}, text, 2.5f);
    sound(bandage ? "items/health/healthtape_pickup" : "ui/pickup/item", motion_.feet);
}

bool Game::selectWeapon(const std::string& name) {
    const std::string n = lowerName(name);
    if (!inventory_.weapon(n)) return false;
    if (n == inventory_.heldName() && switchTo_.empty()) return true;
    if (switchTo_.empty()) {
        gun_.stopReload();
        keepCount();
        playHands("bringdown", false, 0.08f);
        switchFor_ = handsPlayer_.clip() ? clampf(handsPlayer_.clip()->seconds(), 0.1f, 0.6f) : 0.3f;
    }
    switchTo_ = n;
    return true;
}

void Game::collectThings() {
    loot_.collect(*world_);
    containers_.clear();
    for (const Entity& e : world_->entities())
        if (e.className == "idLoot_Blocker" && !opened_.count(e.name)) containers_.insert(e.id);
}

// A box or a body that the level put something into, close by and in front.
const Entity* Game::container(Vec3 eye, Vec3 ahead) const {
    const Entity* best = nullptr;
    float facing = 0.6f;
    for (EntityId id : containers_) {
        const Entity* e = world_->get(id);
        if (!e || !e->present()) continue;
        const Vec3 at = e->clipBounds.valid() ? e->clipBounds.center() : e->origin, d = at - eye;
        if (d.x * d.x + d.y * d.y > kSearchReach * kSearchReach || d.z > 60 || d.z < -140) continue;
        const float f = dot(normalize(Vec3{d.x, d.y, 0.3f * d.z}), normalize(Vec3{ahead.x, ahead.y, 0.3f * ahead.z}));
        if (f <= facing || !canReach(eye, at, id)) continue;
        facing = f, best = e;
    }
    return best;
}

// ---- Using it.

void Game::lowerHands(const GameInput& in) {
    const Entity* e = people_ && people_->usable() != kNoEntity ? world_->get(people_->usable()) : nullptr;
    const bool fight = std::any_of(parts_.begin(), parts_.end(), [](const auto& p) { return p->fighting(); }) ||
                       std::any_of(bandits_.begin(), bandits_.end(), [&](const auto& b) {
                           const Entity* foe = b->dead() || !b->threatens() ? nullptr : world_->get(b->entity());
                           return foe && foe->present();
                       });
    // A moment longer, so that they do not go up and down between two people.
    friendFor_ = e && e->present() ? 1.2f : std::max(0.0f, friendFor_ - kStep);
    readyFor_ = in.fire || in.aim || in.reload || in.melee || in.throwItem || in.nextWeapon || in.previousWeapon || in.weapon >= 0 || fight ? 2 : std::max(0.0f, readyFor_ - kStep);
    const bool low = friendFor_ > 0 && readyFor_ <= 0;
    lowered_ = clampf(lowered_ + (low ? kStep / 0.35f : -kStep / 0.2f), 0, 1);
}

void Game::useWeapons(const GameInput& in) {
    grenadeWait_ -= kStep;
    const bool free = ride_.empty();
    // Buttons that count once per press.
    const bool any = in.nextWeapon || in.previousWeapon || in.weapon >= 0 || in.nextAmmo || in.throwItem || in.nextThrowable || in.melee;
    const bool fresh = any && !combatHeld_;
    combatHeld_ = any;

    if (fresh && in.nextThrowable) inventory_.nextThrowable();
    if (fresh && (in.nextWeapon || in.previousWeapon || in.weapon >= 0) && throwFor_ <= 0) {
        const auto& all = inventory_.weapons();
        const std::string to = in.weapon >= 0 ? (size_t(in.weapon) < all.size() ? all[size_t(in.weapon)].name : "") : inventory_.next(in.nextWeapon ? 1 : -1);
        if (!to.empty()) selectWeapon(to);
    }
    if (!switchTo_.empty()) {
        switchFor_ -= kStep;
        if (switchFor_ <= 0) equip(std::exchange(switchTo_, {}));
        return;
    }
    if (fresh && in.nextAmmo && !gun_.def().melee && blowFor_ <= 0 && throwFor_ <= 0) {
        // The next kind there is any of; what was loaded goes back.
        const std::vector<WeaponDef::Load>& loads = gun_.def().loads;
        size_t now = 0;
        for (size_t i = 0; i < loads.size(); ++i)
            if (sameName(loads[i].ammo, gun_.def().ammo)) now = i;
        for (size_t i = 1; i < loads.size(); ++i) {
            const WeaponDef::Load& l = loads[(now + i) % loads.size()];
            if (l.clipSize <= 0 || inventory_.count(l.ammo) <= 0) continue;
            keepCount();
            Inventory::Weapon& w = *inventory_.held();
            inventory_.set(w.ammo, inventory_.count(w.ammo) + w.clip);
            w.clip = 0, w.ammo = l.ammo;
            equip(w.name);
            return;
        }
    }

    // Throwing, with the left hand.
    if (fresh && in.throwItem && free && throwFor_ <= 0 && blowFor_ <= 0) {
        ProjectileDef def;
        const std::string item = inventory_.throwable();
        if (!item.empty() && readProjectile(*assets_.decls, projectileOf(*assets_.decls, item), def)) {
            throwing_ = item, thrown_ = false;
            gun_.stopReload();
            const bool stick = def.kind == ProjectileDef::Kind::Wingstick;
            playHands(stick ? "throwin_wingstick" : "throwin", false);
            throwAt_ = 0.2f + 0.17f, throwFor_ = 0.2f + 0.75f;
            const Field* t = findItem(*assets_.decls, item);
            spare_ = t ? assets_.model(t->text("handsModelMD6")) : nullptr;
        }
    }
    if (throwFor_ > 0) {
        throwFor_ -= kStep, throwAt_ -= kStep;
        ProjectileDef def;
        if (starts(handsAlias_, "throwin") && throwAt_ <= 0.17f) playHands(handsAlias_ == "throwin" ? "throwout" : "throwout_wingstick", false);
        if (throwAt_ <= 0 && !thrown_) {
            thrown_ = true;
            spare_ = nullptr;
            if (inventory_.take(throwing_, 1) && readProjectile(*assets_.decls, projectileOf(*assets_.decls, throwing_), def)) {
                const Vec3 eye = playerEye(), look = forwardFromAngles(yaw_, pitch_);
                Vec3 from = eye + look * 20 - rightFromYaw(yaw_) * 10;
                TraceHit wall;
                if (solids_->trace(eye, from, kShotContents, wall)) from = eye;
                Vec3 dir = look;
                EntityId target = kNoEntity;
                if (def.kind == ProjectileDef::Kind::Wingstick) {
                    // It finds whoever is closest to the middle of the view.
                    float best = std::cos(0.45f);
                    for (const std::unique_ptr<Bandit>& b : bandits_) {
                        const Entity* e = world_->get(b->entity());
                        const Vec3 d = b->chest() - eye;
                        const float c = dot(normalize(d), look);
                        if (!e || !e->present() || b->dead() || !b->quarry() || c < best || length(d) > def.range || !solids_->sees(eye, b->chest())) continue;
                        best = c, target = b->entity();
                    }
                    for (const Dummy& d : dummies)
                        if (const float c = dot(normalize(d.at - eye), look); c >= best && length(d.at - eye) <= def.range) best = c, target = d.entity;
                    if (Bandit* b = banditAt(target)) b->comment(*this, "avoidance.avoidWingstick", 0.6f);
                    // In a curve.
                    dir = normalize(look - rightFromYaw(yaw_) * 0.18f + Vec3{0, 0, 0.03f});
                } else {
                    dir = forwardFromAngles(yaw_, clampf(pitch_ + radians(10), -1.5f, 1.5f));
                }
                launch(def, world_->player(), from, dir * def.speed, target);
                log("threw " + throwing_);
            }
        }
        if (throwFor_ > 0) return;
        gun_.busy(0.05f);
    }

    // Blows.
    if (blowFor_ > 0) {
        const float before = blowAt_;
        blowFor_ -= kStep, blowAt_ -= kStep;
        if (before > 0 && blowAt_ <= 0) hit();
        if (blowFor_ > 0) return;
    }
    const WeaponDef& def = gun_.def();
    if (def.blow.damage > 0 && free && ((def.melee && in.fire) || (fresh && in.melee))) {
        gun_.stopReload();
        std::vector<std::string> can;
        const std::vector<const char*> blows = def.melee ? std::vector<const char*>{"punch_right", "punch_left", "backfist", "uppercut_left", "uppercut_right"}
                                                         : std::vector<const char*>{"melee", "melee_swipe_in"};
        for (const char* a : blows)
            if (handsHave(a)) can.push_back(a);
        blowAt_ = 0.1f, blowFor_ = 0.5f;
        if (!can.empty()) {
            const std::string& a = can[rng_() % can.size()];
            if (a == "backfist") blowAt_ = 0.13f;
            if (starts(a, "uppercut")) blowAt_ = 0.25f, blowFor_ = 0.65f;
            playHands(a, false, 0.04f);
        } else {
            sound("weapons/fist/whoosh", playerEye(), uint64_t(world_->player()));
        }
        return;
    }
    if (def.melee) return;

    const Gun::Result r = gun_.step(kStep, in.fire && free, in.reload, in.aim && motion_.canJump());
    const bool shells = def.shellsPerReload > 0, noisy = sameName(def.name, kPistol) || !hands_;
    if (r.fired) fireGun();
    if (r.dry) playHands("dryfire", false);
    if (r.dry && noisy) sound("pistol_dryfire", playerEye(), uint64_t(world_->player()));
    if (r.reloadStarted) playHands(shells ? "reloadshellinto" : "reload", false);
    if (r.reloadStarted && noisy) sound("pistol_reload", playerEye(), uint64_t(world_->player()));
    if (r.reloadAgain) playHands("reloadshellcycle", false);
    if (r.reloadDone && shells) playHands("reloadshellout", false);
    keepCount();
    // Nothing left of this kind: another, or the fists.
    if (r.dry && gun_.clip() + gun_.reserve() == 0) {
        for (const WeaponDef::Load& l : def.loads)
            if (l.clipSize > 0 && inventory_.count(l.ammo) > 0) return equip(def.name);
        // Nor of any: the next weapon that has some. In a fight there is no time to look for it.
        for (int i = 1; i < int(inventory_.weapons().size()); ++i) {
            const Inventory::Weapon* other = inventory_.weapon(inventory_.next(i));
            WeaponDef o;
            if (!other || !readWeapon(*assets_.decls, other->name, o, other->ammo) || o.melee) continue;
            if (other->clip > 0 || std::any_of(o.loads.begin(), o.loads.end(), [&](const WeaponDef::Load& l) { return l.clipSize > 0 && inventory_.count(l.ammo) > 0; })) {
                selectWeapon(std::string(other->name));
                return;
            }
        }
    }
}

void Game::hit() {
    const WeaponDef& w = gun_.def();
    const Vec3 eye = playerEye(), look = forwardFromAngles(yaw_, pitch_);
    noise(eye, kBlowNoise, nullptr);
    Bandit* who = nullptr;
    float best = std::cos(kBlowAngle);
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (!e || !e->present() || b->dead() || !b->quarry()) continue;
        const Vec3 d = b->chest() - eye;
        const float reach = w.blow.reach + b->capsule().radius * 0.5f, c = dot(normalize(Vec3{d.x, d.y, 0.5f * d.z}), normalize(Vec3{look.x, look.y, 0.5f * look.z}));
        if (length(Vec3{d.x, d.y, 0}) > reach || std::fabs(d.z) > reach || c < best || !solids_->sees(eye, b->chest())) continue;
        best = c, who = b.get();
    }
    if (who) {
        const Vec3 d = normalize(who->chest() - eye);
        BodyHit body;
        who->hitBy(eye, eye + d * (w.blow.reach + 40), body);
        const Vec3 at = body.box ? lerp(eye, eye + d * (w.blow.reach + 40), body.fraction) : who->chest();
        sound(w.blow.hitSound, at);
        strikeBody(*who, body.box, w.blow.damage, at, d, world_->player());
        return;
    }
    TraceHit wall;
    const bool stopped = solids_->trace(eye, eye + look * 80, kShotContents, wall);
    strikeThings(eye, stopped ? wall.position : eye + look * 80, w.blow.damage, w.blow.damageDecl, world_->player());
    if (stopped) sound("weapons/fist/impact_default", wall.position);
}

Vec3 Game::assisted(Vec3 eye, Vec3 dir) const {
    if (options_.aimAssist <= 0) return dir;
    float best = std::cos(options_.aimAssist);
    Vec3 bent = dir;
    const auto look = [&](Vec3 p) {
        const Vec3 d = p - eye;
        const float c = dot(normalize(d), dir);
        if (c > best && length(d) < kAssistRange && solids_->sees(eye, p)) best = c, bent = normalize(d);
    };
    for (const std::unique_ptr<Bandit>& b : bandits_) {
        const Entity* e = world_->get(b->entity());
        if (!e || !e->present() || b->dead() || !b->quarry()) continue;
        look(b->chest()), look(b->feet() + (b->eye() - b->feet()) * 0.88f);
    }
    for (const Target* t : targets_)
        if (t->hostile()) look(t->middle());
    return bent;
}

void Game::fireGun() {
    const WeaponDef& w = gun_.def();
    const Vec3 eye = playerEye(), dir = assisted(eye, forwardFromAngles(yaw_, clampf(pitch_ + kick_, -1.5f, 1.5f)));
    const float spread = gun_.spread(crouching_, length(Vec3{motion_.velocity.x, motion_.velocity.y, 0}) / kRunSpeed);
    kick_ += w.recoilPitch + radians(w.pellets > 1 ? 4.0f : w.automatic ? 0.5f : 0.9f);
    muzzleFlash_ = 1;
    sound(gun_.clip() == 0 && !w.lastShotSound.empty() ? w.lastShotSound : w.shotSound, eye, uint64_t(world_->player()));
    const std::string alias = gun_.zoom() > 0.5f && handsHave("zoomshoot") ? "zoomshoot" : "shoot";
    playHands(!w.shootPostfix.empty() && handsHave(alias + w.shootPostfix) ? alias + w.shootPostfix : alias, false, 0.02f);
    noise(eye, kShotNoise, nullptr);
    if (ProjectileDef def; !w.hitscan && readProjectile(*assets_.decls, w.projectile, def)) {
        launch(def, world_->player(), eye + dir * 24, dir * def.speed);
        return;
    }
    fireRays(w, eye, dir, spread);
}

Vec3 Game::fireRays(const WeaponDef& w, Vec3 eye, Vec3 dir, float spread) {
    // Every pellet goes its own way; what they do to somebody adds up.
    struct Wound {
        Bandit* who;
        const HitBox* box;
        Vec3 at;
        float damage, worst;
    };
    std::vector<Wound> wounds;
    Vec3 first = eye;
    for (int n = 0; n < w.pellets; ++n) {
        const Vec3 way = spreadDirection(dir, spread, rng_), end = eye + way * w.range;
        TraceHit wall;
        const bool stopped = solids_->trace(eye, end, kShotContents, wall);
        const Vec3 stop = stopped ? wall.position : end;
        BodyHit body;
        TargetHit met;
        Bandit* who = bodyOn(eye, stop, body, kNoEntity);
        float along = 1;
        GamePart* part = partOn(eye, stop, along);
        Target* what = targetOn(eye, stop, met);
        if (part && ((who && body.fraction <= along) || (what && met.fraction <= along))) part = nullptr;
        if (what && (part || (who && body.fraction < met.fraction))) what = nullptr;
        const Vec3 at = lerp(eye, stop, part ? along : what ? met.fraction : who ? body.fraction : 1);
        if (n == 0) first = at;
        if (part) {
            part->struck(*this, at, way, w.damage * damageAt(w, length(at - eye)), world_->player());
            continue;
        }
        if (what) {
            wall.position = at, wall.normal = met.normal;
            impact(wall, n > 0, false);
            strikeTarget(*what, {w.damage * damageAt(w, length(at - eye)), w.harm}, at, way, world_->player());
            continue;
        }
        if (!who) {
            strikeThings(eye, stop, w.damage * damageAt(w, length(stop - eye)), w.damageDecl, world_->player());
            if (stopped) impact(wall, n > 0);
            continue;
        }
        const float damage = w.damage * damageAt(w, length(at - eye)) * who->damageScale(body.box);
        auto it = std::find_if(wounds.begin(), wounds.end(), [&](const Wound& o) { return o.who == who; });
        if (it == wounds.end()) it = wounds.insert(wounds.end(), {who, body.box, at, 0, 0});
        it->damage += damage;
        if (damage > it->worst) it->worst = damage, it->box = body.box, it->at = at;
    }
    for (const Wound& o : wounds) {
        const float scale = o.who->damageScale(o.box);
        sound("projectile/impacts/bullet/flesh_01", o.at);
        strikeBody(*o.who, o.box, scale > 0 ? o.damage / scale : 0, o.at, dir, world_->player(), w.harm);
    }
    return first;
}

bool Game::shootAtPlayer(const WeaponDef& w, Vec3 from, Vec3 dir, EntityId by) {
    float hurts = 0;
    for (int n = 0; n < w.pellets; ++n) {
        const Vec3 way = w.pellets > 1 ? spreadDirection(dir, w.spread, rng_) : dir, end = from + way * w.range;
        TraceHit hit;
        const bool wall = solids_->trace(from, end, kShotContents, hit);
        const Vec3 stop = wall ? hit.position : end;
        float along = 0;
        const bool met = playerOn(from, stop, 15, &along);
        TargetHit other;
        if (Target* t = friendOn(from, stop, other); t && (!met || other.fraction * length(stop - from) < along)) {
            const Vec3 at = lerp(from, stop, other.fraction);
            if (n < 3) tracer(from, at);
            strikeTarget(*t, {w.damage * damageAt(w, length(at - from)), w.harm}, at, way, by);
            continue;
        }
        if (n < 3) tracer(from, met ? from + way * along : stop);
        if (met) hurts += w.damage * damageAt(w, along);
        else if (wall) impact(hit, n > 0);
    }
    if (hurts > 0) hurtPlayer(hurts, from, by);
    return hurts > 0;
}

// ---- What flies.

void Game::launch(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target) {
    if (flying_.size() < 64) flying_.emplace_back(def, thrower, from, velocity, target);
}

Bandit* Game::banditAt(EntityId id) {
    const auto it = banditOf_.find(id);
    return it == banditOf_.end() ? nullptr : it->second;
}

bool Game::strikeThings(Vec3 a, Vec3 b, float damage, const std::string& decl, EntityId by) {
    // Their shapes are coarse, and what one sees of them may stick out a little.
    const Vec3 way = normalize(b - a);
    if (!world_->strikeAlong(a, b + way * 10, {damage, decl, by})) return false;
    if (by == world_->player()) hitMark_ = 1, killMark_ = false;
    if (options_.trace) log("struck something for " + std::to_string(int(damage)));
    return true;
}

Bandit* Game::bodyOn(Vec3 a, Vec3 b, BodyHit& hit, EntityId except) {
    Bandit* who = nullptr;
    for (const std::unique_ptr<Bandit>& o : bandits_) {
        const Entity* e = world_->get(o->entity());
        BodyHit h;
        if (e && e->present() && !o->dead() && o->entity() != except && o->hitBy(a, b, h) && (!who || h.fraction < hit.fraction)) who = o.get(), hit = h;
    }
    return who;
}

bool Game::playerOn(Vec3 a, Vec3 b, float width, float* along) const {
    if (!playerAlive()) return false;
    // The player is an upright capsule.
    const Vec3 low = playerFeet() + Vec3{0, 0, 14}, high = playerEye(), way = b - a;
    const float reach = length(way);
    if (reach <= 0) return false;
    const Vec3 dir = way * (1 / reach);
    float best = 1e9f;
    for (int i = 0; i <= 8; ++i) {
        const Vec3 p = lerp(low, high, float(i) / 8);
        const float t = clampf(dot(p - a, dir), 0, reach), d = length(a + dir * t - p);
        if (d >= best) continue;
        best = d;
        if (along) *along = t;
    }
    return best < width;
}

Target* Game::targetOn(Vec3 a, Vec3 b, TargetHit& hit, EntityId except) const {
    Target* what = nullptr;
    for (Target* t : targets_) {
        // Most are far from the line.
        const Vec3 d = b - a, to = t->middle() - a;
        const float along = clampf(dot(to, d) / std::max(1e-6f, lengthSq(d)), 0, 1), r = t->radius();
        if (t->entity() == except || lengthSq(a + d * along - t->middle()) > r * r) continue;
        TargetHit h;
        if (t->hitBy(a, b, h.fraction, h.normal) && (!what || h.fraction < hit.fraction)) what = t, hit = h;
    }
    return what;
}

Target* Game::friendOn(Vec3 a, Vec3 b, TargetHit& hit) const {
    Target* what = nullptr;
    for (Target* t : targets_) {
        TargetHit h;
        if (!t->hostile() && t->hitBy(a, b, h.fraction, h.normal) && (!what || h.fraction < hit.fraction)) what = t, hit = h;
    }
    return what;
}

void Game::strikeTarget(Target& what, const Harm& full, Vec3 at, Vec3 direction, EntityId by) {
    Harm harm = full;
    if (by == world_->player()) {
        harm.damage *= playerDamage_;
        hitMark_ = 1;
        killMark_ = false;
        const Entity* e = world_->get(what.entity());
        log("hit " + (e ? e->name : "a machine") + " for " + std::to_string(int(harm.damage)));
    }
    what.struck(*this, harm, at, direction, by);
}

void Game::strikeBody(Bandit& who, const HitBox* where, float damage, Vec3 at, Vec3 direction, EntityId by, uint32_t kinds) {
    // Nothing that the player does hurts a friend, but whoever is only at peace with him is another matter.
    if (by == world_->player() && !who.quarry()) return;
    harmKinds_ = kinds;
    bool stopped = false;
    damage = who.takes(*this, where, damage * (by == world_->player() ? playerDamage_ : 1), by == world_->player() ? playerEye() : at - direction * 100, !where, stopped);
    if (!stopped) blood(at, direction);
    if (by == world_->player()) {
        hitMark_ = 1;
        killMark_ = false;
        log("hit " + world_->get(who.entity())->name + " " + (where ? where->damageGroup : "body") + " for " + std::to_string(int(damage)));
    }
    who.turnOn(*this, by);
    who.hurt(*this, where, by == world_->player() ? playerEye() : at - direction * 100);
    world_->damage(who.entity(), damage, by);
    harmKinds_ = kHarmHealth;
}

void Game::explode(const ProjectileDef& def, Vec3 at, EntityId by) {
    sound(def.breakSound, at);
    log("explosion of " + def.name);
    for (int i = 0; i < 7; ++i) {
        const Vec3 way{random(-1, 1), random(-1, 1), random(0.2f, 1)};
        effects_.push_back({Effect::Kind::Dust, at + way * 24, way * 90, 0, random(0.7f, 1.3f), random(70, 130)});
    }
    effects_.push_back({Effect::Kind::Flash, at + Vec3{0, 0, 14}, {}, 0, 0.14f, 260});
    noise(at, kBlastNoise, nullptr);
    if ((def.blast <= 0 && !def.emp) || def.blastRadius <= 0) return;
    for (const auto& p : parts_) p->blast(*this, def, at, by);
    // All of it close by, and less and less further out.
    const auto share = [&](Vec3 body) {
        const float d = length(body - at) / def.blastRadius;
        if (d >= 1 || !solids_->sees(at + Vec3{0, 0, 8}, body)) return 0.0f;
        return d < 0.25f ? 1.0f : 1 - 0.85f * (d - 0.25f) / 0.75f;
    };
    for (const EntityId id : world_->strikeablesNear(at, def.blastRadius)) {
        const Entity& e = *world_->get(id);
        const Aabb b = e.target->bounds(e.origin, e.axis);
        const Vec3 near{clampf(at.x, b.min.x, b.max.x), clampf(at.y, b.min.y, b.max.y), clampf(at.z, b.min.z, b.max.z)};
        const float d = length(near - at) / def.blastRadius;
        if (solids_->sees(at + Vec3{0, 0, 8}, lerp(b.center(), at, 0.3f))) world_->strike(id, {def.blast * (d < 0.25f ? 1 : 1 - 0.85f * (d - 0.25f) / 0.75f), def.blastDecl, by});
    }
    const bool all = by == world_->player() || !def.sparesFriends;
    for (size_t i = 0; all && i < bandits_.size(); ++i) {
        Bandit& b = *bandits_[i];
        const Entity* e = world_->get(b.entity());
        if (!e || !e->present() || b.dead()) continue;
        if (const float s = share(b.chest()); s > 0 && def.emp) b.shortOut(*this);
        if (const float s = share(b.chest()); s > 0) strikeBody(b, nullptr, (def.blastHarm & kHarmHealth) ? def.blast * s : 0, b.chest(), normalize(b.chest() - at, {0, 0, 1}), by, def.blastHarm);
    }
    // From here on nothing is left of `def` if it belonged to one that is gone.
    const std::vector<Target*> machines = by == world_->player() ? targets_ : std::vector<Target*>();
    for (Target* t : machines)
        if (const float s = !t->hostile() ? 0 : share(t->middle() + normalize(at - t->middle()) * (t->radius() * 0.5f)); s > 0) strikeTarget(*t, {def.blast * s, def.blastHarm}, t->middle(), normalize(t->middle() - at, {0, 0, 1}), by);
    if (const float s = playerAlive() ? share(playerFeet() + Vec3{0, 0, 50}) : 0; s > 0 && (def.blastHarm & kHarmHealth)) hurtPlayer(def.blast * def.blastOnPlayer * s, at, by);
}

const Game::Dummy* Game::dummyOf(EntityId id) const {
    for (const Dummy& d : dummies)
        if (d.entity == id) return &d;
    return nullptr;
}

void Game::caught(const ProjectileDef& def) {
    if (def.item.empty()) return;
    inventory_.give(*assets_.decls, def.item);
    sound(def.catchSound, playerEye(), uint64_t(world_->player()));
    log("caught " + def.item);
}

bool Game::coverTaken(Vec3 spot, EntityId by) const {
    for (const std::unique_ptr<Bandit>& b : bandits_)
        if (b->entity() != by && !b->dead() && b->coverSpot() && lengthSq(*b->coverSpot() - spot) < 60 * 60) return true;
    return false;
}

bool Game::mayThrowGrenade() {
    if (grenadeWait_ > 0) return false;
    grenadeWait_ = random(12, 22);
    return true;
}

// ---- The hands.

bool Game::handsHave(const std::string& alias) const { return hands_ && assets_.anims && assets_.anims(hands_->model.def, gun_.def().hands + alias, 0) != nullptr; }

// Not all weapons have the plain names: the rifle rests in "idle1" and has a reload for each size of its magazine.
std::shared_ptr<const AnimClip> Game::gunClip(const Md6Def& model, const WeaponDef& gun, const std::string& alias) const {
    if (!assets_.anims) return nullptr;
    std::vector<std::string> names{alias};
    if (alias == "idle") names.push_back("idle1");
    if (alias == "reload") names.push_back(gun.clipSize <= 1 ? "reload_single" : "reloadmagazine");
    // What the weapon itself does may go by "weapon".
    for (const std::string& set : {gun.hands, std::string("weapon/")})
        for (const std::string& name : names)
            if (std::shared_ptr<const AnimClip> c = assets_.anims(model, set + name, 0)) return c;
    return nullptr;
}

void Game::playHands(const std::string& alias, bool loop, float fade) {
    if (loop && handsAlias_ == alias) return;
    handsAlias_ = alias;
    if (!assets_.anims) return;
    if (hands_) {
        std::shared_ptr<const AnimClip> c = gunClip(hands_->model.def, gun_.def(), alias);
        if (!c) c = gunClip(hands_->model.def, gun_.def(), "idle");
        handsPlayer_.play(std::move(c), loop, fade);
    }
    if (held_) {
        // Few of the hands' animations have a counterpart for the weapon.
        std::shared_ptr<const AnimClip> c;
        for (const std::string& a : {alias, alias.substr(0, alias.find('_')), starts(alias, "zoomshoot") ? std::string("shoot") : std::string()})
            if (!c && !a.empty()) c = gunClip(held_->model.def, gun_.def(), a);
        const bool own = c != nullptr;
        if (!c) c = gunClip(held_->model.def, gun_.def(), "idle");
        heldPlayer_.play(std::move(c), !own || loop, fade);
    }
}

void Game::animateHands(float dt) {
    kick_ *= std::exp(-9 * dt);
    const bool aim = gun_.zoom() > 0;
    handsPlayer_.update(dt);
    heldPlayer_.update(dt);
    // The sounds that belong to what the hands do. The pistol's are played along with what it does.
    const bool pistol = sameName(gun_.def().name, kPistol) && (handsAlias_ == "reload" || handsAlias_ == "dryfire");
    if (hands_ && handsPlayer_.clip() && !pistol)
        if (const AnimEvents* list = hands_->model.def.eventsOf(handsPlayer_.clip()->name()))
            for (const AnimEvent* e : eventsBetween(*list, handsPlayer_.previousFrame(), handsPlayer_.frame()))
                if (starts(e->type, "ae_sound") && e->parameters.size() == 1) sound(e->parameters[0].second, playerEye(), uint64_t(world_->player()));
    const bool aimed = starts(handsAlias_, "zoom") && !starts(handsAlias_, "zoomshoot");
    const bool action = handsAlias_ != "idle" && !aimed;
    if (action && !handsPlayer_.finished() && handsPlayer_.clip()) return;
    // The pistol has a monocular for looking further, which has animations of its own.
    const std::string kind = handsHave("zoomidle_withoutmonocular") ? "_withoutmonocular" : "";
    const bool out = starts(handsAlias_, "zoomout");
    if (aim && (!aimed || out)) playHands("zoomin" + kind, false);
    else if (aim && handsPlayer_.finished()) playHands("zoomidle" + kind, true, 0.1f);
    else if (!aim && aimed && !out) playHands("zoomout" + kind, false);
    else if (!aim && (!aimed || handsPlayer_.finished())) playHands("idle", true, 0.15f);
}

}  // namespace rage::game
