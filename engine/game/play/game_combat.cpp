// The part of Game that deals with weapons: what the player holds, throws, hits and picks up, and what flies
// through the level.
#include "engine/game/town/town_part.h"
#include "engine/game/play/deeds.h"
#include "engine/game/play/gadget.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kFromStand = 16384;
constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kRunSpeed = 200;        // as in game.cpp; full spread by movement
constexpr float kShotNoise = 1500, kBlowNoise = 250, kBlastNoise = 2600;
constexpr float kShockFor = 1.8f;       // seconds; the data only says that it stuns
constexpr float kQuietNoise = 220;      // of a silenced weapon
constexpr float kBlowAngle = 0.6f;      // half of the angle in front in which blows find someone
constexpr float kSearchReach = 100;
constexpr float kAtHead = 16;           // units off the middle of a head within which a wingstick is meant for it. Guess
constexpr float kFistsRest = 3;          // seconds without need until bare fists come down
constexpr float kRestLower = 0.4f;
constexpr float kKickShare = 0.5f;       // of the kick that the data has: the view is held with thumbs. Guess
constexpr const char* kPistol = "weapon/pistol";
// The data say how hard a shot or a blast throws a dead body, not how heavy that is. Guess, by eye
constexpr float kBodyWeight = 16;

float throwOf(DeclLibrary& decls, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find("damage", name);
    return d ? clampf(float(d->number("edit.ragdollImpulseMag")), 0, 40000) / kBodyWeight : 0;
}
constexpr const char* kBandages = "inventory/health/bandages";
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
    flying_.clear(), launched_.clear(), trails_.clear();
    switchTo_.clear(), throwing_.clear();
    switchFor_ = blowFor_ = blowAt_ = throwFor_ = throwAt_ = 0, grenadeWait_ = 8;
    combatHeld_ = thrown_ = false;
    lockOn_ = kNoEntity, lock_ = barrelAt_ = barrelSpeed_ = 0;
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

bool Game::readArm(const std::string& weapon, WeaponDef& out, const std::string& ammo, Upgraded* upgraded) const {
    DeclLibrary& decls = *assets_.decls;
    if (!readWeapon(decls, weapon, out, ammo)) return false;
    const Upgraded u = applyUpgrades(decls, out, [&](const std::string& item) { return inventory_.count(item) > 0; });
    for (std::string& part : out.hiddenParts) part = lowerName(part);
    if (upgraded) *upgraded = u;
    return true;
}
void Game::equip(const std::string& name) {
    upgraded_ = {};
    inventory_.hold(name);
    Inventory::Weapon* w = inventory_.held();
    WeaponDef def;
    if (!w || !readArm(w->name, def, w->ammo, &upgraded_)) def = WeaponDef(), def.name = name, def.clipSize = 12;
    // Other rounds, if there are none of the kind it was loaded with.
    if (w && !def.melee && w->clip <= 0 && inventory_.count(def.ammo) == 0)
        for (const WeaponDef::Load& l : def.loads)
            if (l.clipSize > 0 && inventory_.count(l.ammo) > 0) {
                w->ammo = l.ammo;
                readArm(w->name, def, w->ammo, &upgraded_);  // not l.ammo, which goes with the old list
                break;
            }
    if (def.shotSound.empty() && sameName(name, kPistol)) def.shotSound = "weapon/pistol/normal/shot_01", def.lastShotSound = "weapon/pistol/normal/shot_last_01";
    held_ = assets_.model(def.handsModel);
    const auto seconds = [&](const char* alias, float fallback) {
        const auto clip = hands_ && assets_.anims ? assets_.anims(hands_->model.def, def.hands + handsAlias(alias), 0) : nullptr;
        return clip ? clip->seconds() : fallback;
    };
    gun_ = Gun();
    gun_.equip(def, 0, 0, 1.0f);  // for handsAlias
    ReloadTimes times;
    if (def.shellsPerReload > 0) times = {seconds("reloadshellinto", 0.9f), seconds("reloadshellcycle", 0.7f), 0.8f * seconds("reloadshellout", 0.8f)};
    else times.load = std::max(0.8f, seconds("reload", 1.95f) - 0.35f);
    // The rounds count when the hands have put them in, though they are not back at the trigger yet.
    if (const float in = handsEvent(def.shellsPerReload > 0 ? "reloadshellinto" : "reload", "ae_reloadWeaponRight"); in > 0) times.load = std::max(times.load, in), times.early = times.load - in;
    // The time between shots of a bolt action is that for working it, which goes on right after the shot.
    if (def.boltAction && def.clipSize == 1) times.load = std::max(0.3f, std::max(def.interval, seconds("reload", 1.2f)) - 0.25f), times.early = 0, def.interval = 0.25f;
    // A pump gun is as fast as the hand that works it.
    if (!def.timed) def.interval = clampf(0.9f * seconds("shoot", def.interval), 0.1f, 1.5f);
    if (def.burstShots > 1) def.burstGap = handsEvent("shoot" + def.shootPostfix, "ae_fireWeaponRightBurstShot");
    if (size_t n = 0; !def.melee && (handsEvent("shoot", "ae_fireWeaponRight", &n), n > 1)) def.roundsPerPull = int(std::min(n, size_t(def.clipSize))), def.burstGap = 1.0f / 30;
    gun_ = Gun();
    gun_.equip(def, w && !def.melee ? w->clip : 0, def.melee ? 0 : inventory_.count(def.ammo), times);
    findOwnFlash();
    if (w) w->ammo = lowerName(def.ammo);
    // The game has a clip of bare hands that hang down, beside that of raised ones, but no name for it.
    restClip_ = nullptr;
    if (hands_ && assets_.anims && sameName(def.name, kFists)) {
        restClip_ = assets_.anims(hands_->model.def, def.hands + "rest", 0);
        const auto idle = assets_.anims(hands_->model.def, def.hands + handsAlias("idle"), 0);
        if (const size_t at = idle ? idle->name().rfind("/idle.") : std::string::npos; !restClip_ && at != std::string::npos)
            restClip_ = assets_.anims(hands_->model.def, idle->name().substr(0, at) + "/rest" + idle->name().substr(at + 5), 0);
    }
    handsAlias_.clear();
    playHands("bringup", false);
    if (ticks_ > 0) gun_.busy(0.8f * seconds("bringup", 0.3f));
}

float Game::clipSeconds(const std::string& alias, float fallback) const {
    const auto clip = hands_ && assets_.anims ? assets_.anims(hands_->model.def, gun_.def().hands + handsAlias(alias), 0) : nullptr;
    return clip ? clip->seconds() : fallback;
}

float Game::handsEvent(const std::string& alias, const char* type, size_t* count) const {
    const auto clip = hands_ && assets_.anims ? assets_.anims(hands_->model.def, gun_.def().hands + handsAlias(alias), 0) : nullptr;
    const AnimEvents* const list = clip ? hands_->model.def.eventsOf(clip->name()) : nullptr;
    float first = 0;
    size_t n = 0;
    if (list && clip->lastFrame() > 0)
        for (const AnimEvent& e : list->events)
            if (e.type == type && n++ == 0) first = clampf(clip->seconds() * float(e.frame) / float(clip->lastFrame()), 0, clip->seconds());
    if (count) *count = n;
    return first;
}

const std::string& Game::handsAlias(const std::string& alias) const {
    // Not every set has the same names for the same things.
    static const std::pair<const char*, const char*> others[] = {{"bringup", "bring_up"}, {"bringdown", "bring_down"}, {"zoomin", "zoom_in"}, {"zoomout", "zoom_out"},
                                                                 {"zoomidle", "zoom_idle"}, {"idle", "idle1"}, {"dryfire", "shoot_dryfire"}, {"zoomreload", "zoomreload_single"}, {"reload", "reload_single"}};
    thread_local std::string name;
    if (starts(alias, "reload") && !gun_.def().reloadPostfix.empty() && handsHave(alias + gun_.def().reloadPostfix)) return name = alias + gun_.def().reloadPostfix;
    // A bolt action is worked after every shot; the other one is for a magazine.
    if (gun_.def().boltAction && gun_.def().clipSize == 1 && alias == "reload" && handsHave("reload_single")) return name = "reload_single";
    if (handsHave(alias)) return name = alias;
    for (const auto& [usual, other] : others)
        if (alias == usual && handsHave(other)) return name = other;
    return name = alias;
}

bool Game::selectAmmo(const std::string& ammo) {
    const WeaponDef& def = gun_.def();
    Inventory::Weapon* w = inventory_.held();
    if (!w || def.melee || !switchTo_.empty() || blowFor_ > 0 || throwFor_ > 0 || gun_.bursting()) return false;
    if (sameName(ammo, def.ammo)) return true;
    for (const WeaponDef::Load& l : def.loads) {
        if (!sameName(l.ammo, ammo) || l.clipSize <= 0 || inventory_.count(l.ammo) <= 0) continue;
        // What was loaded goes back.
        keepCount();
        inventory_.set(w->ammo, inventory_.count(w->ammo) + w->clip);
        w->clip = 0, w->ammo = l.ammo;
        equip(std::string(w->name));
        // Loading it is all there is to see, unless that has a picture of its own.
        if (handsHave("from_ammochange")) playHands("from_ammochange", false);
        else handsAlias_.clear(), gun_.ready();
        return true;
    }
    return false;
}

bool Game::choose(const std::string& weapon, const std::string& ammo) {
    const std::string name = lowerName(weapon);
    if (name == inventory_.heldName() && switchTo_.empty()) return ammo.empty() || selectAmmo(ammo);
    Inventory::Weapon* w = inventory_.weapon(name);
    WeaponDef def;
    if (!w || (!ammo.empty() && !readWeapon(*assets_.decls, w->name, def, w->ammo))) return false;
    if (!ammo.empty() && !sameName(ammo, w->ammo)) {
        const auto fits = std::find_if(def.loads.begin(), def.loads.end(), [&](const WeaponDef::Load& l) { return sameName(l.ammo, ammo) && l.clipSize > 0; });
        if (fits == def.loads.end() || inventory_.count(fits->ammo) <= 0) return false;
        if (gun_.bursting()) return false;
        // The gun in the hand counts its rounds itself; it may take the same ones.
        keepCount();
        inventory_.set(w->ammo, inventory_.count(w->ammo) + w->clip);
        w->clip = 0, w->ammo = fits->ammo;
        if (!gun_.def().melee) gun_.setReserve(inventory_.count(gun_.def().ammo));
    }
    return selectWeapon(name);
}
std::vector<Game::Choice> Game::choices() const {
    std::vector<Choice> all;
    for (const Inventory::Weapon& w : inventory_.weapons()) {
        Choice c;
        c.weapon = w.name, c.name = itemName(w.name), c.held = w.name == inventory_.heldName();
        if (c.name.empty()) c.name = w.name;
        WeaponDef def;
        if (readWeapon(*assets_.decls, w.name, def, w.ammo) && !def.melee)
            for (const WeaponDef::Load& l : def.loads) {
                const bool loaded = sameName(l.ammo, w.ammo);
                const int n = inventory_.count(l.ammo) + (loaded ? w.clip : 0);
                if (l.clipSize <= 0 || (n <= 0 && !loaded)) continue;
                std::string name = itemName(l.ammo);
                c.rounds.push_back({l.ammo, name.empty() ? l.ammo : std::move(name), n, loaded});
            }
        all.push_back(std::move(c));
    }
    return all;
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
    // Again and again in the same place: for all his guns, and something to mend himself with.
    if (helped()) {
        keepCount();
        for (const Inventory::Weapon& w : std::vector<Inventory::Weapon>(inventory_.weapons())) {
            WeaponDef gun;
            if (!readWeapon(*assets_.decls, w.name, gun) || gun.melee || !gun.hitscan || gun.clipSize <= 0 || gun.ammo.empty()) continue;
            const int missing = std::min(inRow_, 6) * gun.clipSize - w.clip - inventory_.count(gun.ammo);
            if (missing > 0) inventory_.give(*assets_.decls, gun.ammo, missing);
        }
        const int bandages = 2 - inventory_.count(kBandages);
        if (bandages > 0) inventory_.give(*assets_.decls, kBandages, bandages);
        if (!gun_.def().melee) gun_.setReserve(inventory_.count(gun_.def().ammo));
        if (inRow_ == kHardPlace) message({}, "Help: more ammo and bandages", 4);
        log("help for the " + std::to_string(inRow_) + ". time");
    }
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
    // It is on the gun at once.
    if (taken > 0 && inventory_.held() && switchTo_.empty()) {
        bool fits = sameName(item, "inventory/monocular") && !gun_.def().lens.empty();
        if (isWeaponUpgrade(item))
            for (const WeaponUpgrade& u : upgradesOf(*assets_.decls, inventory_.heldName())) fits |= sameName(u.item, item);
        if (fits) keepCount(), equip(std::string(inventory_.heldName()));
    }
    if (taken > 0 && !quiet) {
        got(item, taken);
        sound(isBandage(item) ? "items/health/healthtape_pickup" : "ui/pickup/item", playerFeet());
    }
    return taken;
}

bool Game::spend(const std::string& item, int count) {
    if (!inventory_.take(item, count)) return false;
    if (sameName(item, gun_.def().ammo)) gun_.setReserve(inventory_.count(item));
    return true;
}

void Game::emptyBag() {
    Inventory::State s = inventory_.state();
    for (Inventory::Weapon& w : s.weapons) w.clip = 0;
    for (auto& [item, n] : s.items)
        if (isAmmo(item) || isBandage(item) || isThrowable(item) || isGadget(item) || sameName(item, kDollars) || lowerName(item).find("/ingredients/") != std::string::npos) n = 0;
    for (auto i = s.items.begin(); i != s.items.end();) i = i->second <= 0 ? s.items.erase(i) : std::next(i);
    s.throwable.clear();
    inventory_.restore(std::move(s));
    equip(inventory_.heldName());
}

bool Game::hasGunFor(const std::string& ammo) const {
    return std::any_of(inventory_.weapons().begin(), inventory_.weapons().end(), [&](const Inventory::Weapon& w) {
        WeaponDef gun;
        return readWeapon(*assets_.decls, w.name, gun) && std::any_of(gun.loads.begin(), gun.loads.end(), [&](const WeaponDef::Load& l) { return sameName(l.ammo, ammo); });
    });
}

// This is our rule, not the data's. There the dead have rounds for the gun they carried, and most carry one that is only
// sold; whoever has not bought it ends with hundreds of its rounds and nothing to shoot. So half of what fits none of the
// player's guns, but at least a magazine, is for the one in his hands, as long as he has less than two magazines for it.
void Game::shareRounds(std::vector<LootItem>& items) {
    keepCount();
    WeaponDef gun;
    const auto bullets = [&](const Inventory::Weapon* w) { return w && readWeapon(*assets_.decls, w->name, gun) && !gun.melee && gun.hitscan && gun.clipSize > 0 && !gun.ammo.empty(); };
    // What flies and explodes is not found just like that: then it is for the pistol.
    const Inventory::Weapon* w = inventory_.held();
    if (!bullets(w) && !bullets(w = inventory_.weapon(kPistol))) return;
    int left = w->clip + roundsFor(gun, [&](const std::string& a) { return inventory_.count(a); });
    for (const LootItem& i : items)
        if (isAmmo(i.item) && hasGunFor(i.item)) left += i.count;
    for (size_t i = 0, n = items.size(); i < n && left < 2 * gun.clipSize; ++i) {
        if (!isAmmo(items[i].item) || items[i].item.rfind("ammo/vehicle", 0) == 0 || hasGunFor(items[i].item)) continue;
        const int share = items[i].count / 2, given = std::max(share, gun.clipSize);
        items[i].count -= share, left += given;
        items.push_back({lowerName(gun.ammo), given});
    }
}

// Who sells which gun is in the towns' levels, which are not at hand elsewhere: this is what they say.
std::string Game::whereToBuyFor(const std::string& ammo) const {
    static constexpr std::pair<const char*, const char*> kSold[] = {{"weapon/settlermachinegun", "Wellspring and Subway Town"},
                                                                    {"weapon/regimemachinegun", "Wellspring and Subway Town"},
                                                                    {"weapon/crossbow", "Subway Town"},
                                                                    {"weapon/regimerocketlauncher", "Subway Town"}};
    if (!isAmmo(ammo) || hasGunFor(ammo)) return {};
    for (const auto& [name, where] : kSold) {
        WeaponDef gun;
        if (!readWeapon(*assets_.decls, name, gun) || std::none_of(gun.loads.begin(), gun.loads.end(), [&](const WeaponDef::Load& l) { return sameName(l.ammo, ammo); })) continue;
        const std::string title = itemName(name);
        if (title.empty() || roundsFor(gun, [&](const std::string& a) { return inventory_.count(a); }) > 0) return {};
        return "You have no weapon for this ammo yet. " + title + ": sold in " + where + ".";
    }
    return {};
}

void Game::take(const std::vector<LootItem>& items, const std::string& own) {
    bool any = false, bandage = false, money = true;
    for (const LootItem& i : items) {
        const std::string where = ticks_ > 0 ? whereToBuyFor(i.item) : "";
        const int n = give(i.item, i.count, true);
        if (n <= 0) continue;
        got(i.item, n, where);
        any = true, bandage |= isBandage(i.item), money &= sameName(i.item, "inventory/currency/currency_unit");
        log("got " + i.item + " x" + std::to_string(n));
        // A new weapon wants to be tried.
        if (isWeapon(i.item) && ticks_ > 0) selectWeapon(i.item);
    }
    if (ticks_ == 0 || !any) return;
    sound(!own.empty() ? own : bandage ? "items/health/healthtape_pickup" : money ? "ui/pickup/money" : "ui/pickup/item", motion_.feet);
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
    // Bare fists are only up when there is something to do for them.
    const bool fists = sameName(gun_.def().name, kFists), busy = readyFor_ >= 2 || throwFor_ > 0 || blowFor_ > 0 || !switchTo_.empty();
    quietFor_ = fists && !busy ? std::min(quietFor_ + kStep, kFistsRest) : 0;
    // Hanging down they need to sink only a little to be out of the picture.
    const float to = friendFor_ > 0 && readyFor_ <= 0 ? 1.0f : quietFor_ < kFistsRest ? 0.0f : restClip_ ? kRestLower : 1.0f;
    lowered_ = lowered_ < to ? std::min(to, lowered_ + kStep / 0.35f) : std::max(to, lowered_ - kStep / 0.2f);
}

void Game::useWeapons(const GameInput& in) {
    grenadeWait_ -= kStep;
    const bool free = ride_.empty();
    // Buttons that count once per press.
    const bool any = in.nextWeapon || in.previousWeapon || in.weapon >= 0 || in.nextAmmo || in.throwItem || in.nextThrowable || in.melee || in.nextScope;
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
        // The next kind there is any of.
        const std::vector<WeaponDef::Load>& loads = gun_.def().loads;
        size_t now = 0;
        for (size_t i = 0; i < loads.size(); ++i)
            if (sameName(loads[i].ammo, gun_.def().ammo)) now = i;
        for (size_t i = 1; i < loads.size(); ++i)
            if (const std::string next = loads[(now + i) % loads.size()].ammo; selectAmmo(next)) return;
    }
    if (fresh && in.nextScope) {
        const size_t was = gun_.scope();
        gun_.nextScope();
        if (gun_.scope() != was) sound(gun_.scope() > was ? "weapon/rifle/scope_zoom_in" : "weapon/rifle/scope_zoom_out", playerEye(), uint64_t(world_->player()));
    }

    // Throwing, with the left hand.
    if (fresh && in.throwItem && free && throwFor_ <= 0 && blowFor_ <= 0 && (gun_.def().throwsWhileReloading || !gun_.reloading())) {
        ProjectileDef def;
        const std::string item = inventory_.throwable();
        if (!item.empty() && readProjectile(*assets_.decls, projectileOf(*assets_.decls, item, engineer()), def)) {
            throwing_ = item, thrown_ = false;
            gun_.stopReload();
            const bool stick = def.kind == ProjectileDef::Kind::Wingstick;
            playHands(stick ? "throwin_wingstick" : "throwin", false);
            const float into = clipSeconds(stick ? "throwin_wingstick" : "throwin", 0.2f), away = handsEvent(stick ? "throwout_wingstick" : "throwout", "ae_throwItem");
            throwOut_ = away > 0 ? away : 0.17f;
            throwAt_ = into + throwOut_, throwFor_ = into + 0.75f;
            const Field* t = findItem(*assets_.decls, item);
            spare_ = t ? assets_.model(t->text("handsModelMD6")) : nullptr;
        }
    }
    if (throwFor_ > 0) {
        throwFor_ -= kStep, throwAt_ -= kStep;
        ProjectileDef def;
        if (starts(handsAlias_, "throwin") && throwAt_ <= throwOut_) playHands(handsAlias_ == "throwin" ? "throwout" : "throwout_wingstick", false);
        if (throwAt_ <= 0 && !thrown_) {
            thrown_ = true;
            spare_ = nullptr;
            if (inventory_.take(throwing_, 1) && readProjectile(*assets_.decls, projectileOf(*assets_.decls, throwing_, engineer()), def)) {
                const Vec3 eye = playerEye(), look = forwardFromAngles(yaw_, pitch_);
                Vec3 from = eye + look * 20 - rightFromYaw(yaw_) * 10;
                TraceHit wall;
                if (solids_->trace(eye, from, kShotContents, wall)) from = eye;
                Vec3 dir = look;
                EntityId target = kNoEntity;
                bool atHead = false;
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
                    if (Bandit* b = banditAt(target)) {
                        b->comment(*this, "avoidance.avoidWingstick", 0.6f);
                        const auto off = [&](Vec3 at) { return length(cross(look, at - eye)); };
                        atHead = off(b->head()) < std::min(kAtHead, off(b->chest())) && solids_->sees(eye, b->head());
                    }
                    // In a curve.
                    dir = normalize(look - rightFromYaw(yaw_) * 0.18f + Vec3{0, 0, 0.03f});
                    if (Bandit* b = banditAt(target)) dir = wingstickWay(*this, def, from, look, atHead ? b->head() : b->chest());
                    else if (const Dummy* d = dummyOf(target)) dir = wingstickWay(*this, def, from, look, d->at);
                } else {
                    // In an arc that comes down on what he looks at: a fixed one goes over the heads of those who are near.
                    TraceHit seen;
                    BodyHit body;
                    const Vec3 most = eye + look * def.range;
                    const Vec3 end = solids_->trace(eye, most, kShotContents, seen) ? seen.position : most;
                    const float away = length(end - eye) * (bodyOn(eye, end, body, world_->player()) ? body.fraction : 1);
                    dir = forwardFromAngles(yaw_, clampf(pitch_ + std::min(radians(10), def.gravity * away / (2 * def.speed * def.speed)), -1.5f, 1.5f));
                }
                launch(def, world_->player(), from, dir * def.speed, target, atHead, def.kind == ProjectileDef::Kind::Wingstick);
                log("threw " + throwing_);
            }
        }
        // As soon as it is gone the other hand can go on.
        if (thrown_ && throwAt_ < -1.0f / 30 && (in.fire || in.melee || in.reload)) throwFor_ = 0;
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
            // When it strikes, and when one would look after the clip again: that is over then.
            for (const char* type : {"ae_handsStartMeleeTraceTag", "ae_handsStartMeleeTrace"})
                if (const float at = handsEvent(a, type); at > 0) blowAt_ = clampf(at, 0.03f, 1);
            if (const float over = handsEvent(a, "ae_cheackAutoReload"); over > 0) blowFor_ = clampf(over, blowAt_ + 0.1f, 1.5f);
            playHands(a, false, 0.04f);
        } else {
            sound("weapons/fist/whoosh", playerEye(), uint64_t(world_->player()));
        }
        return;
    }
    if (def.melee) return;

    const Gun::Result r = gun_.step(kStep, in.fire && free, in.reload, in.aim && motion_.canJump());
    const bool shells = def.shellsPerReload > 0, noisy = sameName(def.name, kPistol) || !hands_;
    if (r.chargeStarted) playHands("charging", false), sound("weapon/regime_pulse_cannon/private_alt_chargeup", playerEye(), uint64_t(world_->player()), "charge"), chargeHeard_ = true;
    if (r.chargeStopped) handsAlias_.clear(), sound(def.chargeStopSound, playerEye(), uint64_t(world_->player()));
    if (r.fired) fireGun();
    seekLock();
    turnBarrel();
    if (r.dry) playHands("dryfire", false);
    if (r.dry && noisy) sound("pistol_dryfire", playerEye(), uint64_t(world_->player()));
    if (r.reloadStarted) playHands(shells ? "reloadshellinto" : gun_.zoom() > 0.5f && def.clipSize == 1 && handsHave("zoomreload_single") ? "zoomreload" : "reload", false);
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
        strikeBody(*who, body.box, w.blow.damage, at, d, world_->player(), w.blow.harm, w.blow.damageDecl);
        spatter(w.blow.damageDecl, w.blow.damage, length(at - eye));
        return;
    }
    if (TargetHit met; Target* what = targetOn(eye, eye + look * (w.blow.reach + 10), met)) {
        const Vec3 at = lerp(eye, eye + look * (w.blow.reach + 10), met.fraction);
        sound("weapons/fist/impact_default", at);
        strikeTarget(*what, {w.blow.damage, kHarmHealth}, at, look, world_->player());
        return;
    }
    TraceHit wall;
    const bool stopped = solids_->trace(eye, eye + look * 80, kShotContents, wall);
    const Vec3 end = stopped ? wall.position + look * 2 : eye + look * 80;
    float along = 1;
    if (GamePart* p = partOn(eye, end, along)) {
        sound("weapons/fist/impact_default", lerp(eye, end, along));
        p->struck(*this, lerp(eye, end, along), look, w.blow.damage, world_->player());
        return;
    }
    strikeThings(eye, stopped ? wall.position : eye + look * 80, w.blow.damage, w.blow.damageDecl, world_->player());
    if (stopped) sound("weapons/fist/impact_default", wall.position);
}

Vec3 Game::assisted(Vec3 eye, Vec3 dir, float share, float range) const {
    if (options_.aimAssist * share <= 0) return dir;
    float best = std::cos(options_.aimAssist * share);
    Vec3 bent = dir;
    const auto look = [&](Vec3 p) {
        const Vec3 d = p - eye;
        const float c = dot(normalize(d), dir);
        if (c > best && length(d) < range && solids_->sees(eye, p)) best = c, bent = normalize(d);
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

// The levels put marksmen farther off than a rifle's own range where the player shoots from a stand, and count on their deaths.
float Game::reach(const WeaponDef& gun) const { return stand_ && !gun.scopes.empty() ? std::max(gun.range, kFromStand) : gun.range; }

Vec2 Game::sway() const {
    // How much is a guess; the data has only the time until it settles.
    if (!gun_.scoped() || gun_.zoom() <= 0) return {};
    const float size = radians(0.03f + 0.4f * gun_.unsteady()) * gun_.zoom() * (crouching_ ? 0.5f : 1), t = waveSeconds();
    return {size * std::sin(1.9f * t) + 0.4f * size * std::sin(4.3f * t), 0.7f * size * std::sin(2.7f * t + 1)};
}

// The machine that a missile will follow: the one closest to the middle of the view, once it has been there for a while.
void Game::seekLock() {
    const WeaponDef& w = gun_.def();
    const auto drop = [&] { lockOn_ = kNoEntity, lock_ = 0; };
    if (!w.locks || gun_.reloading() || driving()) return drop();
    const std::vector<Mark> all = prey();
    const Vec3 eye = playerEye(), look = forwardFromAngles(yaw_, pitch_);
    const auto angleTo = [&](const Mark& m) {
        const Vec3 d = m.at - eye;
        const float l = length(d);
        return l > w.lockRange || l <= 0 ? 10.0f : std::acos(clampf(dot(d, look) / l, -1, 1));
    };
    const auto sees = [&](const Mark& m) { return solids_->sees(eye, m.at + normalize(eye - m.at) * m.size); };
    const auto now = std::find_if(all.begin(), all.end(), [&](const Mark& m) { return m.entity == lockOn_; });
    if (now != all.end() && lockOn_ != kNoEntity && angleTo(*now) < w.unlockAngle && (ticks_ % 10 != 0 || sees(*now))) {
        const bool was = lock_ >= 1;
        lock_ += kStep / std::max(kStep, w.lockSeconds);
        lockAt_ = now->at;
        if (!was && lock_ >= 1) sound("weapon/misc/lockon_01", eye, uint64_t(world_->player()));
        return;
    }
    drop();
    if (ticks_ % 6 != 0) return;
    float best = w.lockAngle;
    for (const Mark& m : all)
        if (const float a = angleTo(m); a < best && sees(m)) best = a, lockOn_ = m.entity;
}

void Game::turnBarrel() {
    const WeaponDef& w = gun_.def();
    if (w.barrel.empty()) return void(barrelSpeed_ = 0);
    const float wanted = muzzleFlash_ > 0 || gun_.charge() > 0 ? w.barrelTop : w.barrelRest;
    barrelSpeed_ += clampf(wanted - barrelSpeed_, -w.barrelRate * kStep, w.barrelRate * kStep);
    barrelAt_ = std::remainder(barrelAt_ + barrelSpeed_ * kStep, 2 * kPi);
}

void Game::fireGun() {
    const WeaponDef& w = gun_.def();
    const Vec2 drift = sway();
    const Vec3 eye = playerEye(), ahead = forwardFromAngles(yaw_ + kickYaw_ + drift.x, clampf(pitch_ + kick_ + drift.y, -1.5f, 1.5f));
    // Through a scope the help is as much smaller as things are larger.
    const Vec3 dir = w.scopes.empty() || !gun_.scoped() ? assisted(eye, ahead, 1, w.assistRange) : assisted(eye, ahead, 1 + (gun_.zoomFov() / radians(kHipFov) - 1) * gun_.zoom(), gun_.zoom() > 0.5f ? reach(w) : 1088);
    const float spread = gun_.spread(crouching_, length(Vec3{motion_.velocity.x, motion_.velocity.y, 0}) / kRunSpeed);
    // It is as high as that at most, however fast the shots come.
    const float kicks = kKickShare * upgraded_.kick * (gun_.scoped() ? 1 - 0.7f * gun_.zoom() : 1);
    // The next shot goes where this has turned the view.
    kickTo_ = std::max(kick_, (w.kick.pitch + w.kick.pitchVaries * luck(-1, 1)) * kicks);
    kickYawTo_ = w.kick.yaw * kicks * (w.kick.oneWay ? 1 : luck(-1, 1));
    kicking_ = true;
    muzzleFlash_ = 1, ++shots_;
    flashSize_ = ownFlashSize(w.automatic, sinceFlash_), sinceFlash_ = 0;
    if (w.automatic) throwOwnCase();
    sound(gun_.clip() == 0 && !w.lastShotSound.empty() ? w.lastShotSound : w.shotSound, eye, uint64_t(world_->player()));
    if (gun_.clip() < w.lowAmmo && !w.lowAmmoSound.empty()) sound(w.lowAmmoSound, eye, uint64_t(world_->player()));
    if (gun_.firstShot()) {
        const std::string alias = gun_.zoom() > 0.5f && handsHave("zoomshoot") ? "zoomshoot" : "shoot";
        const bool last = gun_.clip() == 0 && alias == "shoot" && handsHave("shoot_last_arrow");
        playHands(w.chargeSeconds > 0 && handsHave("charging_fire") ? "charging_fire" : last ? "shoot_last_arrow" : !w.shootPostfix.empty() && handsHave(alias + w.shootPostfix) ? alias + w.shootPostfix : alias, false, 0.02f);
    }
    noise(eye, w.silenced ? kQuietNoise : kShotNoise, nullptr);
    const Vec3 side = eye + rightFromYaw(yaw_) * (6 * (1 - gun_.zoom())) - Vec3{0, 0, 7};
    if (ProjectileDef def; !w.hitscan && readProjectile(*assets_.decls, w.projectile, def)) {
        def.range = std::max(def.range, w.range);
        // It leaves the muzzle, but goes to where the crosshair is.
        const Vec3 way = spreadDirection(dir, spread, rng_);
        Vec3 from = side + way * 24;
        TraceHit wall;
        if (solids_->trace(eye, from, kShotContents, wall)) from = eye + way * 4;
        const Vec3 far = eye + way * 3000;
        const Vec3 to = solids_->trace(eye, far, kShotContents, wall) ? wall.position : far;
        const Vec3 aim = length(to - eye) > 120 ? normalize(to - from, way) : way;
        launch(def, world_->player(), from, aim * def.speed, w.locks && lock_ >= 1 ? lockOn_ : kNoEntity, false, true);
        return;
    }
    const uint32_t before = struck_;
    const Vec3 end = fireRays(w, eye, dir, spread);
    ++aim_.shots, aim_.hits += struck_ != before;
    if (w.shine == WeaponDef::Shine::Plasma) {
        tracer(side + dir * 40, end, {0.35f, 0.75f, 1, 0.9f}, 5);
        glow(end - dir * 4, 26, {0.35f, 0.75f, 1, 0.9f}, 0.16f);
    } else if (w.boltAction) {
        tracer(side + dir * 40, end, {0.9f, 0.9f, 0.95f, 0.35f}, 1.2f);
    } else if (w.tracerEvery > 0 && shots_ % uint32_t(w.tracerEvery) == 0) {
        tracer(side + dir * 40, end);
    }
}

void Game::shotWent(Vec3 from, Vec3 to) {
    for (const auto& p : parts_) p->shot(*this, from, to);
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
        const Vec3 way = spreadDirection(dir, spread, rng_), end = eye + way * reach(w);
        TraceHit wall;
        const bool stopped = solids_->trace(eye, end, kShotContents, wall);
        const Vec3 stop = stopped ? wall.position : end;
        BodyHit body;
        TargetHit met;
        Bandit* who = nullptr;
        if (w.pierces) {
            // Everybody on the way.
            for (const std::unique_ptr<Bandit>& b : bandits_) {
                const Entity* e = world_->get(b->entity());
                BodyHit through;
                if (!e || !e->present() || b->dead() || !b->hitBy(eye, stop, through)) continue;
                const Vec3 at = lerp(eye, stop, through.fraction);
                wounds.push_back({b.get(), through.box, at, w.damage * damageAt(w, length(at - eye)) * b->damageScale(through.box), 0});
            }
        } else {
            who = bodyOn(eye, stop, body, kNoEntity);
        }
        float along = 1;
        GamePart* part = partOn(eye, stop, along);
        Target* what = targetOn(eye, stop, met);
        if (part && ((who && body.fraction <= along) || (what && met.fraction <= along))) part = nullptr;
        if (what && (part || (who && body.fraction < met.fraction))) what = nullptr;
        const Vec3 at = lerp(eye, stop, part ? along : what ? met.fraction : who ? body.fraction : 1);
        shotWent(eye, at);
        for (const std::unique_ptr<Bandit>& b : bandits_)
            if (b.get() != who) b->missed(*this, eye, at);
        if (n == 0) first = at;
        if (part) {
            ++struck_;
            part->struck(*this, at, way, w.damage * damageAt(w, length(at - eye)), world_->player());
            continue;
        }
        if (what) {
            wall.position = at, wall.normal = met.normal;
            impact(wall, n > 0, false, w.impactTable);
            strikeTarget(*what, {w.damage * damageAt(w, length(at - eye)), w.harm}, at, way, world_->player());
            continue;
        }
        if (!who) {
            strikeThings(eye, stop, w.damage * damageAt(w, length(stop - eye)), w.damageDecl, world_->player());
            if (stopped) impact(wall, n > 0, true, w.impactTable);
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
        strikeBody(*o.who, o.box, scale > 0 ? o.damage / scale : 0, o.at, dir, world_->player(), w.harm, w.damageDecl);
        spatter(w.damageDecl, o.damage, length(o.at - eye));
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
        else if (wall) impact(hit, n > 0, true, w.impactTable);
    }
    if (hurts > 0) hurtPlayer(hurts, from, by, w.damageDecl);
    return hurts > 0;
}

// ---- What flies.

void Game::launch(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target, bool atHead, bool counts) {
    aim_.shots += counts;
    if (fliesNow_) {
        if (launched_.size() < 64) launched_.emplace_back(def, thrower, from, velocity, target, atHead);
        return;
    }
    if (flying_.size() >= 48)
        // Old bolts in the walls make room.
        if (const auto old = std::find_if(flying_.begin(), flying_.end(), [](const Projectile& p) { return p.stuck() && !p.def().delayed; }); old != flying_.end()) flying_.erase(old);
    if (flying_.size() >= 64) return;
    flying_.emplace_back(def, thrower, from, velocity, target, atHead);
    if (counts) flying_.back().counts();
}

Bandit* Game::banditAt(EntityId id) {
    const auto it = banditOf_.find(id);
    return it == banditOf_.end() ? nullptr : it->second;
}

bool Game::strikeThings(Vec3 a, Vec3 b, float damage, const std::string& decl, EntityId by) {
    // Their shapes are coarse, and what one sees of them may stick out a little.
    const Vec3 way = normalize(b - a);
    if (!world_->strikeAlong(a, b + way * 10, {damage, decl, by})) return false;
    if (by == world_->player()) hitMark_ = 1, killMark_ = false, ++struck_;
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
        ++struck_;
        const Entity* e = world_->get(what.entity());
        log("hit " + (e ? e->name : "a machine") + " for " + std::to_string(int(harm.damage)));
    }
    what.struck(*this, harm, at, direction, by);
}

// From somebody who was hit that close. How much makes a small or a large splash is a guess.
void Game::spatter(const std::string& how, float damage, float distance) {
    if (std::exchange(tore_, false)) return senses_.splash(how, Senses::Splash::Gib, distance);
    senses_.splash(how, damage > 80 ? Senses::Splash::Large : damage > 30 ? Senses::Splash::Medium : Senses::Splash::Small, distance);
}

void Game::strikeBody(Bandit& who, const HitBox* where, float damage, Vec3 at, Vec3 direction, EntityId by, uint32_t kinds, const std::string& decl) {
    // Nothing that the player does hurts a friend, but whoever is only at peace with him is another matter; nor do those on
    // one side hurt each other.
    if (by == world_->player() && !who.quarry()) return;
    if (const Bandit* other = banditAt(by); other && who.friendly() && other->friendly() && who.quarry() == other->quarry()) return;
    who.struckBy = kinds;
    const bool unaware = !who.fighting();
    const Entity* const self = world_->get(who.entity());
    const bool alive = self && self->actor && !self->actor->dead;
    if (kinds & kHarmEmp) who.shortOut(*this);
    if (kinds & kHarmElectric) glow(at, 46, {0.4f, 0.65f, 1, 0.9f}, 0.25f);
    bool stopped = false;
    // What bursts comes from where it does so, and not from who threw it.
    const bool own = by == world_->player(), aside = direction.x * direction.x + direction.y * direction.y > 0.01f;
    damage = who.takes(*this, where, damage * (own ? playerDamage_ : 1), own && (where || !aside) ? playerEye() : at - direction * 100, !where, stopped);
    if (own && where && who.heldOff()) world_->emit(Event::Type::Signal, who.entity(), by, "held off");
    if (damage > 0 && !stopped) blood(at, direction), who.wound(where, at, damage), splatter(who, at, direction);
    if ((kinds & kHarmElectric) && !stopped && !who.controlled()) who.shock(*this, kShockFor);
    if (by == world_->player()) {
        hitMark_ = 1;
        killMark_ = false;
        ++struck_;
        log("hit " + world_->get(who.entity())->name + " " + (where ? where->damageGroup : "body") + " for " + std::to_string(int(damage)));
    }
    who.turnOn(*this, by);
    who.hurt(*this, where, by == world_->player() ? playerEye() : at - direction * 100);
    world_->damage(who.entity(), damage, by);
    if (alive) who.limp(*this, where);
    if (const Entity* e = world_->get(who.entity()); alive && e && e->actor && e->actor->dead && !decl.empty())
        who.throwBody(normalize(direction + Vec3{0, 0, (kinds & kHarmExplosion) ? 0.5f : 0.0f}, {0, 0, 1}) * throwOf(*assets_.decls, decl));
    if (const Entity* e = world_->get(who.entity()); alive && e && e->actor && e->actor->dead) slain(who, where, by, unaware, kinds);
    if (const Entity* e = world_->get(who.entity()); tears_ && !who.dead() && e && e->actor && e->actor->dead) {
        // What armour is on keeps its limb, but no explosion minds it.
        const uint32_t tears = stopped ? kinds & ~uint32_t(kHarmDismembers | kHarmBeheads) : kinds;
        for (const auto& p : parts_) tore_ |= p->slain(*this, who, where, damage, at, direction, tears);
    }
}

void Game::explode(const ProjectileDef& def, Vec3 at, EntityId by) {
    const Means means(*this, means_.empty() && by == world_->player() ? def.name : means_);
    sound(def.breakSound, at);
    log("explosion of " + def.name);
    const bool cold = def.trail == ProjectileDef::Trail::Plasma || ((def.blastHarm & (kHarmElectric | kHarmEmp)) && !(def.blastHarm & kHarmExplosion));
    if (burst(def, at)) {
        // As its own fx has it.
    } else if (cold) {
        // Electricity: light and sparks, no fire.
        const Vec4 tint = def.trail == ProjectileDef::Trail::Plasma ? Vec4{0.45f, 1, 0.75f, 0.9f} : Vec4{0.35f, 0.6f, 1, 0.9f};
        const float size = clampf(def.blastRadius, 60, 400);
        glow(at, size, tint, 0.35f), glow(at, size * 0.45f, {1, 1, 1, 0.9f}, 0.2f);
        for (int i = 0; i < 10; ++i) glow(at + normalize(Vec3{looks(-1, 1), looks(-1, 1), looks(-0.3f, 1)}) * (size * looks(0.15f, 0.5f)), looks(12, 30), tint, looks(0.2f, 0.6f));
    } else {
        const bool shown = burst(at, false);
        for (int i = 0; i < 7 && !shown; ++i) {
            const Vec3 way{looks(-1, 1), looks(-1, 1), looks(0.2f, 1)};
            effects_.push_back({Effect::Kind::Dust, at + way * 24, way * 90, 0, looks(0.7f, 1.3f), looks(70, 130)});
        }
        if (!shown) effects_.push_back({Effect::Kind::Flash, at + Vec3{0, 0, 14}, {}, 0, 0.14f, 260});
    }
    noise(at, cold ? kShotNoise : kBlastNoise, nullptr);
    if (ProjectileDef child; def.children > 0 && !def.child.empty() && readProjectile(*assets_.decls, def.child, child) && child.children == 0)
        for (int i = 0; i < def.children; ++i) {
            const float turn = 2 * kPi * (float(i) + random(0, 0.6f)) / float(def.children);
            ProjectileDef one = child;
            one.fuse = random(std::min(child.fuseLeast, child.fuse), child.fuse);
            const float fast = random(std::min(child.speedLeast, child.speed), child.speed);
            launch(one, by, at + Vec3{0, 0, 8}, Vec3{std::cos(turn), std::sin(turn), 0} * (0.6f * fast) + Vec3{0, 0, 0.8f * fast});
        }
    if (def.blastRadius <= 0 || (def.blast <= 0 && !(def.blastHarm & kHarmStuns))) return;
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
    const Bandit* thrower = banditAt(by);
    const bool all = by == world_->player() || !def.sparesFriends || (thrower && thrower->friendly());
    for (size_t i = 0; all && i < bandits_.size(); ++i) {
        Bandit& b = *bandits_[i];
        const Entity* e = world_->get(b.entity());
        if (!e || !e->present()) continue;
        if (b.dead()) {
            // Whom the shot itself killed a moment ago as well.
            if (!b.gone())
                if (const float s = share(b.chest()); s > 0) b.throwBody(normalize(b.chest() - at + Vec3{0, 0, 20}, {0, 0, 1}) * (s * throwOf(*assets_.decls, def.blastDecl)));
            continue;
        }
        if (const float s = share(b.chest()); s > 0) strikeBody(b, nullptr, (def.blastHarm & kHarmHealth) || (b.electric() && (def.blastHarm & kHarmEmp)) ? def.blast * s : 0, b.chest(), normalize(b.chest() - at, {0, 0, 1}), by, def.blastHarm, def.blastDecl);
    }
    // From here on nothing is left of `def` if it belonged to one that is gone.
    const std::vector<Target*> machines = by == world_->player() ? targets_ : std::vector<Target*>();
    for (Target* t : machines)
        if (const float s = !t->hostile() ? 0 : share(t->middle() + normalize(at - t->middle()) * (t->radius() * 0.5f)); s > 0) strikeTarget(*t, {def.blast * s, def.blastHarm}, t->middle(), normalize(t->middle() - at, {0, 0, 1}), by);
    for (const auto& p : parts_) p->blast(*this, def, at, by);
    if (const float s = playerAlive() ? share(playerFeet() + Vec3{0, 0, 50}) : 0; s > 0 && (def.blastHarm & kHarmHealth)) hurtPlayer(def.blast * def.blastOnPlayer * s, at, by, def.blastDecl);
}

bool Game::control(Bandit& who) {
    for (const auto& p : parts_)
        if (p->control(*this, who)) return true;
    return false;
}

void Game::electrify(const ProjectileDef& def, Vec3 at, EntityId by) {
    if (!watersKnown_) {
        // Hardly any level has more than a few, and most players never do this.
        watersKnown_ = true;
        for (const Entity& e : world_->entities()) {
            const std::string name = e.className.find("WaterEntity") == std::string::npos ? "" : lowerName(e.fields.text("clipModelInfo.clipModelName"));
            ClipVolume v;
            if (!name.empty() && assets_.volumes && assets_.volumes(name, v)) waters_.push_back({e.id, std::move(v)});
        }
    }
    for (const auto& [id, volume] : waters_) {
        const Entity* e = world_->get(id);
        if (!e || !e->present()) continue;
        const Aabb water = volume.bounds(e->origin, e->axis);
        if (!water.valid()) continue;
        // Often it is only the surface. The bolt may have come to rest on the ground below.
        const float bottom = std::max(water.min.z - 160, std::min(water.min.z, at.z) - 40);
        const auto in = [&](Vec3 p, float up) { return p.x > water.min.x - 8 && p.x < water.max.x + 8 && p.y > water.min.y - 8 && p.y < water.max.y + 8 && p.z + up > bottom && p.z < water.max.z + 8; };
        if (!in(at, 0)) continue;
        for (int i = 0; i < 12; ++i) glow({looks(water.min.x, water.max.x), looks(water.min.y, water.max.y), water.max.z + 4}, looks(30, 70), {0.4f, 0.65f, 1, 0.8f}, looks(0.3f, 0.9f));
        log("water is live");
        for (const std::unique_ptr<Bandit>& b : bandits_) {
            const Entity* who = world_->get(b->entity());
            if (who && who->present() && !b->dead() && in(b->feet(), 20)) strikeBody(*b, nullptr, def.shock.damage, b->chest(), {0, 0, 1}, by, def.shock.kinds);
        }
        if (playerAlive() && in(playerFeet(), 20)) hurtPlayer(def.shock.damage * 0.5f, at, by);
        return;
    }
}

const Game::Dummy* Game::dummyOf(EntityId id) const {
    for (const Dummy& d : dummies)
        if (d.entity == id) return &d;
    return nullptr;
}

void Game::caught(const ProjectileDef& def) {
    if (def.item.empty()) return;
    give(def.item, 1, true);
    sound(def.catchSound.empty() ? "ui/pickup/item" : def.catchSound, playerEye(), uint64_t(world_->player()));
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

void Game::playHands(const std::string& alias, bool loop, float fade) {
    if (loop && handsAlias_ == alias) return;
    handsAlias_ = alias;
    if (!assets_.anims) return;
    const std::string own = handsAlias(alias);
    const std::string& set = gun_.def().hands;
    if (hands_) {
        std::shared_ptr<const AnimClip> c = assets_.anims(hands_->model.def, set + own, 0);
        if (!c) c = assets_.anims(hands_->model.def, set + handsAlias("idle"), 0);
        handsPlayer_.play(std::move(c), loop, fade);
    }
    if (held_) {
        // Few of the hands' animations have a counterpart for the weapon.
        const auto find = [&](const std::string& a) {
            std::shared_ptr<const AnimClip> c = assets_.anims(held_->model.def, set + a, 0);
            for (const char* place : {"weapon/", ""})
                if (!c) c = assets_.anims(held_->model.def, place + a, 0);
            return c;
        };
        std::shared_ptr<const AnimClip> c;
        for (const std::string& a : {own, alias.substr(0, alias.find('_')), starts(alias, "zoomshoot") ? std::string("shoot") : std::string()})
            if (!c && !a.empty()) c = find(a);
        const bool found = c != nullptr;
        if (!c) c = find("idle");
        // Without one the parts lie about as they were built. Any animation begins with everything in its place.
        heldPlayer_.speed = 1;
        for (const char* a : {"accent_idle", "reload_clip", "shoot"})
            if (!c && (c = find(a))) heldPlayer_.speed = 0;
        heldPlayer_.play(std::move(c), !found || loop, heldPlayer_.speed > 0 ? fade : 0);
    }
}

void Game::animateHands(float dt) {
    if (kicking_) {
        const WeaponDef::Kick& k = gun_.def().kick;
        kick_ = std::min(kickTo_, kick_ + k.up * dt);
        kickYaw_ += clampf(kickYawTo_ - kickYaw_, -k.side * dt, k.side * dt);
        if (kick_ >= kickTo_) kicking_ = false, kickHold_ = k.hold;
    } else if (kickHold_ > 0) {
        kickHold_ -= dt;
    } else {
        kick_ = std::max(0.0f, kick_ - gun_.def().kick.back * dt);
        kickYaw_ -= clampf(kickYaw_, -gun_.def().kick.sideBack * dt, gun_.def().kick.sideBack * dt);
    }
    // Down as soon as he lets go: after the zoom, the back of a scope would stand still in the middle of the picture.
    const bool aim = gun_.raised();
    handsPlayer_.update(dt);
    heldPlayer_.update(dt);
    // The others throw it out when their animation has come to that; one of an automatic gun goes on for many shots.
    if (held_ && heldPlayer_.clip() && !gun_.def().casing.empty() && !gun_.def().automatic)
        if (const AnimEvents* list = held_->model.def.eventsOf(heldPlayer_.clip()->name()))
            for (const AnimEvent* e : eventsBetween(*list, heldPlayer_.previousFrame(), heldPlayer_.frame()))
                if (e->type == "ae_ejectShell") throwOwnCase();
    // The sounds that belong to what the hands do. The pistol's are played along with what it does.
    const bool pistol = sameName(gun_.def().name, kPistol) && (handsAlias_ == "reload" || handsAlias_ == "dryfire");
    if (hands_ && handsPlayer_.clip() && !pistol)
        if (const AnimEvents* list = hands_->model.def.eventsOf(handsPlayer_.clip()->name()))
            for (const AnimEvent* e : eventsBetween(*list, handsPlayer_.previousFrame(), handsPlayer_.frame()))
                if (starts(e->type, "ae_sound") && e->parameters.size() == 1) sound(e->parameters[0].second, playerEye(), uint64_t(world_->player()));
    const bool aimed = starts(handsAlias_, "zoom") && !starts(handsAlias_, "zoomshoot");
    // Who sprints holds the gun down, if there is an animation of that.
    const bool lowered = handsAlias_ == "rest_into" || (handsAlias_ == "rest" && !restClip_);
    if (lowered && (!sprints_ || aim)) return playHands("rest_out", false, 0.1f);
    if (sprints_ && !aim && !restClip_ && !gun_.def().melee && (handsAlias_ == "idle" || (handsAlias_ == "rest_into" && handsPlayer_.finished())) && handsHave("rest_into"))
        return playHands(handsAlias_ == "idle" ? "rest_into" : "rest", handsAlias_ != "idle", 0.15f);
    if (lowered) return;
    const bool action = handsAlias_ != "idle" && !handsRest() && !aimed;
    if (action && !handsPlayer_.finished() && handsPlayer_.clip()) return;
    // The pistol has a monocular for looking further, which has animations of its own.
    const std::string kind = handsHave("zoomidle_withoutmonocular") ? "_withoutmonocular" : "";
    const bool out = starts(handsAlias_, "zoomout");
    if (aim && (!aimed || out)) playHands("zoomin" + kind, false);
    else if (aim && handsPlayer_.finished()) playHands("zoomidle" + kind, true, 0.1f);
    else if (!aim && aimed && !out) playHands("zoomout" + kind, false);
    else if (!aim && (!aimed || handsPlayer_.finished())) {
        if (!restClip_ || quietFor_ < kFistsRest) playHands("idle", true, 0.15f);
        else if (!handsRest()) handsAlias_ = "rest", handsPlayer_.play(restClip_, true, 0.4f);
    }
}

}  // namespace rage::game
