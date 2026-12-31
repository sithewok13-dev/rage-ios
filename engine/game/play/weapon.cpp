#include "engine/game/play/weapon.h"

#include "engine/game/play/target.h"

namespace rage::game {
namespace {

// Milliseconds to seconds, if the decl has it.
float seconds(const Field& f, std::string_view path, float fallback) {
    return float(f.number(path, double(fallback) * 1000) / 1000);
}

const Field* edit(DeclLibrary& decls, std::string_view type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->find("edit") : nullptr;
}

void addParts(std::vector<std::string>& out, const std::vector<std::string>& names) {
    for (const std::string& n : names)
        if (std::string low = lowerName(n); !low.empty() && std::find(out.begin(), out.end(), low) == out.end()) out.push_back(std::move(low));
}

WeaponDef::Scope readScope(const Field& f) {
    WeaponDef::Scope s;
    s.fov = clampf(radians(float(f.number("zoomedFOV"))), 0, 2);
    s.seconds = std::max(0.02f, seconds(f, "zoomTime", s.seconds));
    s.turn = float(f.number("sensitivity_scale", 1));
    s.move = float(f.number("movement_scale", 1));
    s.spread = float(f.number("spreadReductionWithZoom", 1));
    s.settle = std::max(0.0f, seconds(f, "settleTime", 0));
    return s;
}

}  // namespace

Harm readHarm(DeclLibrary& decls, const std::string& name) {
    Harm h{0, 0};
    const Field* d = edit(decls, "damage", name);
    if (!d) return h;
    h.damage = float(d->number("maxDamage"));
    const std::string kinds = " " + d->text("damageTypes") + " ";
    // Without a word on it, it is plain harm.
    if (kinds.size() <= 2) h.kinds = kHarmHealth;
    static const std::pair<const char*, uint32_t> names[] = {{"HEALTH", kHarmHealth}, {"EXPLOSION", kHarmExplosion}, {"DELAYED_EXPLOSION", kHarmExplosion}, {"ELECTRIC", kHarmElectric},
                                                             {"EMP", kHarmEmp}, {"ARMOR_PIERCING", kHarmPiercing}, {"VEHICLE", kHarmVehicle}, {"TOWER", kHarmTower}};
    for (const auto& [kind, bit] : names)
        if (kinds.find(" DAMAGETYPE_" + std::string(kind) + " ") != std::string::npos) h.kinds |= bit;
    if (d->boolean("stuns")) h.kinds |= kHarmStuns;
    if (d->boolean("causesGibs")) h.kinds |= kHarmGibs;
    if (d->boolean("causesDismemberment")) h.kinds |= kHarmDismembers;
    if (d->boolean("causesDecapitation")) h.kinds |= kHarmBeheads;
    return h;
}

float damageAt(const WeaponDef& w, float distance) {
    if (w.optimalRange <= 0 || w.range <= w.optimalRange) return 1;
    return 1 + (w.farDamage - 1) * clampf((distance - w.optimalRange) / (w.range - w.optimalRange), 0, 1);
}

int roundsFor(const WeaponDef& gun, const std::function<int(const std::string& ammo)>& count) {
    int n = 0;
    for (const WeaponDef::Load& l : gun.loads)
        if (l.clipSize > 0) n += count(l.ammo);
    return n;
}

// How the hands are seen where the data does not say: a guess for each gun, by eye, at the shape of a phone and at 4:3. Wider
// shows more of the hand and less of the gun. In a blow the angle is never wider than Game::kBlowFov.
struct Held {
    const char* weapon;
    float fov, low;
};
constexpr Held kHeld[] = {
    {"weapon/pistol", 1, 0},         // or the hand is out of the picture
    {"weapon/crossbow", 1, 3.5f},    // or it is in the way, as the next two
    {"weapon/plasmarifle", 1, 0},
    {"weapon/regimerocketlauncher", 0.9f, 0},
};

bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out, const std::string& wantedAmmo, int skill) {
    out = WeaponDef();
    out.name = name;
    const Field* w = edit(decls, "weapon", name);
    if (!w) return false;
    out.handsModel = w->text("handsModelMD6");
    out.worldModel = w->text("thirdPersonMD6");
    out.animPrefix = w->text("animPrefix");
    while (!out.animPrefix.empty() && out.animPrefix.back() == '_') out.animPrefix.pop_back();
    out.ammo = w->text("initialAmmoDecl");
    for (const Field* clip : w->list("validAmmoClips")) {
        out.loads.push_back({lowerName(clip->text("validAmmoDecl")), int(clip->number("clipSize", 0))});
        if (!wantedAmmo.empty() && sameName(out.loads.back().ammo, wantedAmmo)) out.ammo = out.loads.back().ammo;
    }
    for (const Field* clip : w->list("validAmmoClips"))
        if (sameName(clip->text("validAmmoDecl"), out.ammo)) {
            out.clipSize = int(clip->number("clipSize", 0));
            if (w->boolean("loopingReloadAnim")) out.shellsPerReload = std::max(1, int(clip->number("ammoPerReload", 1)));
        }
    out.timed = w->number("firingInterval") > 0;
    out.interval = std::max(0.03f, seconds(*w, "firingInterval", out.interval));
    out.range = float(w->number("maxRange", out.range));
    out.recoilPitch = radians(float(-w->number("recoilAngles.pitch")));
    out.zoomFov = radians(float(w->number("ironSightZoom.zoomedFOV")));
    for (const Held& h : kHeld)
        if (sameName(out.name, h.weapon)) out.handsFov = h.fov, out.handsLow = h.low;
    out.handsFov = clampf(float(w->number("handsFovScale", out.handsFov)), 0.3f, 1);
    out.zoomSeconds = std::max(0.02f, seconds(*w, "ironSightZoom.zoomTime", out.zoomSeconds));
    out.zoomTurn = float(w->number("ironSightZoom.sensitivity_scale", 1));
    out.zoomMove = float(w->number("ironSightZoom.movement_scale", 1));
    out.zoomSpread = float(w->number("ironSightZoom.spreadReductionWithZoom", 1));
    out.fx = lowerName(w->text("weaponFX"));
    out.laser = w->boolean("hasLaserUpgrade") && !w->text("laserSightInfo.laserBeamMtr").empty();
    out.zoomCrouch = clampf(float(w->number("ironSightZoom.crouched_scale", 1)), 0.1f, 1);
    out.throwsWhileReloading = w->boolean("allowQuickuseDuringReload", true);
    out.scoped = w->boolean("ironSightZoom.hideHandsOnZoom");
    if (w->boolean("hasScopeUpgrade"))
        for (const Field* f : w->list("scopeZoom"))
            if (const WeaponDef::Scope s = readScope(*f); s.fov > 0 && f->boolean("hideHandsOnZoom") && out.scopes.size() < 8) out.scopes.push_back(s);
    // Only a scope that brings things closer than the sights do is one.
    if (!out.scopes.empty() && out.zoomFov > 0 && out.scopes[0].fov >= 0.99f * out.zoomFov) out.scopes.clear();
    if (!out.scopes.empty()) out.scoped = true, out.zoomSeconds = out.scopes[0].seconds;
    if (w->boolean("canUseMonocular") && out.scopes.empty() && !out.scoped && out.zoomFov > 0)
        for (const Field* f : w->list("scopeZoom"))
            if (WeaponDef::Scope s = readScope(*f); out.lens.empty() && s.fov > 0 && s.fov < 0.99f * out.zoomFov) {
                // It says nothing of how straight one shoots through it: as down the sights.
                s.spread = float(f->number("spreadReductionWithZoom", double(out.zoomSpread)));
                out.lens = {{out.zoomFov, out.zoomSeconds, out.zoomTurn, out.zoomMove, out.zoomSpread, 0, false}, s};
            }
    if (!w->boolean("canZoom", true)) out.lens.clear(), out.scopes.clear(), out.scoped = false, out.zoomFov = 0;
    out.silenced = w->boolean("silenced");
    if (const std::string thrown = lowerName(w->text("shellEmitter.breakableEmitter")); !thrown.empty())
        if (const Field* d = decls.find("breakable", thrown)) {
            if (out.casing = lowerName(d->text("model")); !out.casing.empty()) out.casing += "#0";  // ten of the same are in it
            out.casingSpread = radians(clampf(float(w->number("shellEmitter.deltaAngle", 15)), 0, 90));
        }
    out.boltAction = w->boolean("isBoltAction");
    out.chargeStopSound = w->text("bfgCancleFire");
    if (w->boolean("barrelSpin")) {
        out.barrel = w->text("nameRotation");
        out.barrelTop = radians(clampf(float(w->number("maxSpin", 700)), 0, 5000));
        out.barrelRate = radians(clampf(float(w->number("spinupRate", 1000)), 1, 50000));
        out.barrelRest = radians(clampf(float(w->number("restSpin")), 0, 5000));
    }
    out.lockSeconds = clampf(float(w->number("lockTime", 1)), 0, 10);
    out.lockAngle = radians(clampf(float(w->number("lockAngle", 30)), 0, 90));
    out.unlockAngle = std::max(out.lockAngle, radians(clampf(float(w->number("unlockYaw", 45)), 0, 90)));
    out.lockRange = float(w->number("unlockRange", 8000));
    out.crouchSpread = float(w->number("spreadReductionWithCrouch", 1));
    out.moveSpread = float(w->number("spreadIncreasedByMovement", 0));
    out.automatic = w->text("initialBurstMode") == "BURSTMODE_FULLAUTO";
    // Nothing marks the player's machine guns, but they are the ones that fire this fast from a big clip.
    if (!out.handsModel.empty() && out.interval <= 0.15f && out.clipSize >= 20) out.automatic = true;
    out.burst = w->text("initialBurstMode") == "BURSTMODE_BURST";
    out.optimalMin = float(w->number("minOptimalRange"));
    out.optimalMax = float(w->number("maxOptimalRange"));
    out.minRange = float(w->number("minRange"));
    out.reloadInterval = std::max(0.0f, seconds(*w, "reloadInterval", 0));
    out.displayName = w->text("displayName");
    out.slot = int(w->number("weaponSlot"));
    // The hands' animations go by the name of the model they hold.
    out.hands = lowerName(out.handsModel.substr(out.handsModel.rfind('/') + 1));
    out.hands = out.hands.substr(0, out.hands.find('.'));
    if (out.hands == "doublebarrelshotgun" || out.hands == "double_barrel_shotgun") out.hands = "double_barreledshotgun";
    out.hands = out.hands.empty() ? "hands/" : out.hands + "/";
    for (const Field& f : w->children)
        if (f.block && f.key.find("MD6Info") != std::string::npos)
            addParts(out.hiddenParts, f.names("meshesShownWithUpgrade"));
    if (const Field* p = edit(decls, "projectile", w->text("pistolWhipProjectile"))) {
        out.blow.reach = float(p->number("maxRange", 112));
        const Field* d = edit(decls, "damage", p->text("damageDecl"));
        out.blow.damage = d ? float(d->number("maxDamage", 10)) : 10;
        out.blow.damageDecl = p->text("damageDecl");
    }
    const Field* s = w->find("skillSettings.skillSettings[" + std::to_string(std::clamp(skill, 0, 4)) + "]");
    if (!s) s = w->find("skillSettings.skillSettings[1]");
    if (s) {
        // One set leaves out what stands in all the others.
        const auto of = [&](const char* key, float otherwise) {
            for (const char* other : {"skillSettings.skillSettings[0]", "skillSettings.skillSettings[1]"})
                if (const Field* const o = w->find(other)) otherwise = seconds(*o, key, otherwise);
            return seconds(*s, key, otherwise);
        };
        out.pauseMax = of("maxRepullTriggerInterval", out.pauseMax);
        out.pauseMin = std::min(out.pauseMax, of("minRepullTriggerInterval", out.pauseMin));
        out.burstMax = of("maxBurstDuration", out.burstMax);
        out.burstMin = std::min(out.burstMax, of("minBurstDuration", out.burstMin));
    }
    const Field* ammo = edit(decls, "ammo", out.ammo);
    if (ammo) {
        out.shootPostfix = ammo->text("shootAnimPostfix");
        out.reloadPostfix = ammo->text("reloadAnimPostfix");
        out.ammoKind = std::clamp(int(ammo->number("ammoSlot")), 0, 9);
        out.lowAmmo = std::clamp(int(ammo->number("lowAmmoWarningCount")), 0, 1000), out.lowAmmoSound = ammo->text("lowAmmoWarningSound");
        addParts(out.hiddenParts, ammo->names("meshesHiddenOnWeapon"));
        addParts(out.loadedParts, ammo->names("meshesHiddenWhenEmpty"));
        if (ammo->boolean("chargeFire")) out.chargeSeconds = clampf(seconds(*ammo, "chargeTime", 1), 0, 20);
        out.locks = !ammo->list("lockableTypes").empty();
    }
    out.changingParts = out.hiddenParts;
    for (const Field& f : w->children)
        if (f.block && f.key.find("MD6Info") != std::string::npos) addParts(out.changingParts, f.names("meshesHiddenWithUpgrade"));
    addParts(out.changingParts, out.loadedParts);
    for (const WeaponDef::Load& l : out.loads)
        if (const Field* other = out.handsModel.empty() ? nullptr : edit(decls, "ammo", l.ammo))
            for (const char* list : {"meshesHiddenOnWeapon", "meshesShownOnWeapon", "meshesHiddenWhenEmpty"}) addParts(out.changingParts, other->names(list));
    out.projectile = ammo ? ammo->text("projectileDecl") : "";
    if (const Field* p = edit(decls, "projectile", out.projectile)) {
        out.hitscan = p->boolean("hitscan", true);
        out.pellets = std::clamp(int(p->number("spawnCount", 1)), 1, 32);
        // Several one after the other.
        if (const float over = clampf(seconds(*p, "burstDuration", 0), 0, 5); over > 0 && out.pellets > 1) out.burstShots = std::exchange(out.pellets, 1), out.burstSeconds = over;
        out.pierces = p->boolean("hitscan_till_solid");
        if (const std::string& look = p->text("tracerInfo.tracerMtr"); !look.empty() && look != "NULL") out.tracerEvery = std::clamp(int(p->number("tracerInfo.tracers")), 0, 100);
        if (p->find("notHitscanInfo") && p->text("fxDecl").find("plasma") != std::string::npos) out.shine = WeaponDef::Shine::Plasma;
        if (lowerName(p->text("clientType")).find("rocket") != std::string::npos && out.silenced) out.shine = WeaponDef::Shine::None;
        if (const Field* falloff = p->find("damageFalloff"); falloff && !falloff->block) {
            // Read as the share left at the greatest distance; the weapon's best range is where it starts.
            out.farDamage = clampf(float(p->number("damageFalloff", 1)), 0, 1);
            out.optimalRange = out.optimalMax > 0 ? out.optimalMax : 0.25f * float(p->number("maxRange", out.range));
        }
        if (!out.handsModel.empty() || out.pellets > 1) out.range = std::min(out.range, float(p->number("maxRange", out.range)));
        out.spread = radians(float(p->number("spread")));
        out.spreadPerShot = radians(float(p->number("weaponFeedBack.spreadAdditionPerShot")));
        out.spreadMax = radians(float(p->number("weaponFeedBack.spreadAdditionMax")));
        if (const Field* f = p->find("weaponFeedBack")) {
            // Read as degrees, and degrees a second.
            const auto angle = [&](const char* key, float fallback, float least, float most) { return radians(clampf(float(f->number(key, double(fallback))), least, most)); };
            out.rumble = {clampf(float(f->number("controllerShakeHighMag")), 0, 1), clampf(seconds(*f, "controllerShakeHighTime", 0), 0, 1),
                          clampf(float(f->number("controllerShakeLowMag")), 0, 1), clampf(seconds(*f, "controllerShakeLowTime", 0), 0, 1)};
            WeaponDef::Kick& k = out.kick;
            k.pitch = angle("pitchKickAmount", 2, 0, 20), k.pitchVaries = angle("pitchKickAmountDelta", 0, 0, 20), k.yaw = angle("yawKick", 0, -20, 20);
            k.up = angle("pitchKickSpeedInto", 10, 1, 500), k.back = angle("pitchKickSpeedFrom", 20, 1, 500);
            k.hold = clampf(seconds(*f, "kickRecoveryDelay", 0), 0, 2);
            k.side = angle("yawKickSpeedInto", 10, 1, 500), k.sideBack = angle("yawKickSpeedFrom", 20, 1, 500);
            k.oneWay = f->boolean("doUniqueKick");
        }
        out.assistRange = clampf(float(p->number("aimAssistRange", out.assistRange)), 0, 20000);
        out.impactTable = lowerName(p->text("impactEffectTable"));
        out.shotSound = p->text("fireSound");
        out.lastShotSound = p->text("lastShotSound");
        if (const Field* d = edit(decls, "damage", p->text("damageDecl"))) {
            out.damage = float(d->number("maxDamage", out.damage));
            out.damageDecl = p->text("damageDecl");
            out.melee = d->boolean("isMelee");
            out.harm = readHarm(decls, p->text("damageDecl")).kinds;
        }
    }
    if (lowerName(out.projectile).find("melee") != std::string::npos) {
        out.melee = true;
        out.blow = {out.damage, float(edit(decls, "projectile", out.projectile) ? edit(decls, "projectile", out.projectile)->number("maxRange", 112) : 112), {}, out.damageDecl};
    }
    if (const uint32_t kinds = readHarm(decls, out.blow.damageDecl).kinds) out.blow.harm = kinds;
    if (out.blow.damage > 0) {
        // Found by name: what a fist sounds like on a body.
        out.blow.hitSound = "weapons/fist/impact_body";
        if (const Field* table = decls.find("projectileimpacteffect", "melee/default")) out.blow.hitSound = table->text("edit.fleshEffect.sndImpact", out.blow.hitSound);
    }
    // A weapon without cartridges is for hitting people.
    out.melee |= out.clipSize <= 0;
    out.clipSize = std::max(1, out.clipSize);
    return true;
}

void Gun::equip(const WeaponDef& def, int clip, int reserve, const ReloadTimes& times) {
    *this = Gun();
    def_ = def;
    fov_ = def.scopes.empty() ? def.zoomFov : def.scopes[0].fov;
    clip_ = std::clamp(clip, 0, def.clipSize);
    reserve_ = std::max(0, reserve);
    times_ = {std::max(0.1f, times.load), std::max(0.1f, times.again), std::max(0.0f, times.after), std::max(0.0f, times.early)};
}

Gun::Result Gun::step(float dt, bool trigger, bool reload, bool aim) {
    Result r;
    // What a step was too long by comes off the next pause, or a gun that is not in time with the steps would be slower.
    wait_ = wait_ > 0 ? wait_ - dt : 0;
    if (std::fabs(wait_) < 1e-4f) wait_ = 0;
    heat_ = std::max(0.0f, heat_ - def_.spreadMax * 2 * dt);
    const float zoom = aim && (!reloading() || (def_.boltAction && def_.clipSize == 1 && zoom_ > 0)) && def_.zoomFov > 0 ? 1.0f : 0.0f;
    raised_ = zoom > 0;
    if (!aim) scope_ = 0;
    if (!def_.scopes.empty()) {
        const WeaponDef::Scope& s = def_.scopes[scope_];
        if (zoom_ <= 0) fov_ = s.fov, steady_ = 0;
        fov_ += (s.fov - fov_) * std::min(1.0f, 3 * dt / s.seconds);
        steady_ += dt;
    }
    const float step = dt / def_.zoomSeconds;
    zoom_ += clampf(zoom - zoom_, -step, step);

    // A pull during the pause after a shot counts, one during a reload does not.
    const bool pulled = trigger && !held_;
    // The same goes for the button that reloads, unless he goes on shooting.
    if (reload && (wait_ > 0 || left_ > 0) && !reloading()) asked_ = true;
    if (pulled) asked_ = false;
    // What is left of a burst comes whatever the finger does.
    if (left_ > 0 && (more_ -= dt) <= 0) {
        --left_, more_ += gap_, first_ = false;
        if (def_.roundsPerPull > 1) clip_ = std::max(0, clip_ - 1);
        heat_ = std::min(def_.spreadMax, heat_ + def_.spreadPerShot);
        r.fired = true;
        held_ = trigger;
        return r;
    }
    if (trigger && (!held_ || def_.automatic) && !reloading()) queued_ = true;
    if (!trigger && def_.automatic) queued_ = false;
    held_ = trigger;
    if (reloading()) {
        queued_ = false;
        reload_ -= dt;
        // Shells that are in already can be fired.
        if (def_.shellsPerReload > 0 && pulled && clip_ > 0 && !loaded_) loaded_ = true, reload_ = std::max(0.05f, times_.after);
        if (!loaded_ && !counted_ && reload_ <= times_.early + 1e-4f) {
            counted_ = true;
            const int room = std::min(def_.clipSize - clip_, reserve_), n = def_.shellsPerReload > 0 ? std::min(room, def_.shellsPerReload) : room;
            clip_ += n, reserve_ -= n;
        }
        if (reload_ > 0) return r;
        reload_ = 0;
        if (!loaded_) {
            counted_ = false;
            if (def_.shellsPerReload > 0 && clip_ < def_.clipSize && reserve_ > 0) {
                reload_ = times_.again;
                r.reloadAgain = true;
                return r;
            }
            if (times_.after > 0) {
                loaded_ = true, reload_ = times_.after;
                r.reloadDone = true;
                return r;
            }
            r.reloadDone = true;
        }
        loaded_ = false;
        return r;
    }
    if (def_.chargeSeconds > 0 && clip_ > 0) {
        // Let go too early and nothing comes of it.
        queued_ = false;
        if (wait_ > 0) return r;
        if (!trigger || (charge_ <= 0 && !pulled && !waits_)) {
            if (charge_ > 0) r.chargeStopped = true;
            charge_ = 0, waits_ = false;
        } else {
            waits_ = true;
            r.chargeStarted = charge_ <= 0;
            charge_ += dt;
            queued_ = charge_ >= def_.chargeSeconds;
        }
    }
    // One who keeps the trigger down reloads as soon as there is nothing left.
    if (def_.automatic && clip_ == 0 && reserve_ > 0 && !pulled) queued_ = false;
    if (queued_ && wait_ <= 0) {
        queued_ = waits_ = false, charge_ = 0;
        // An empty one with rounds left reloads below. A pull must not put that off, or whoever keeps pulling never could.
        if (clip_ > 0 || reserve_ <= 0) wait_ += def_.interval;
        if (clip_ > 0) {
            --clip_;
            heat_ = std::min(def_.spreadMax, heat_ + def_.spreadPerShot);
            r.fired = first_ = true, asked_ = false;
            if (def_.roundsPerPull > 1) left_ = std::min(def_.roundsPerPull - 1, clip_), more_ = gap_ = std::max(def_.burstGap, 0.01f);
            else if (def_.burstShots > 1) gap_ = def_.burstGap > 0 ? def_.burstGap : def_.burstSeconds / float(def_.burstShots), left_ = def_.burstShots - 1, more_ = gap_, wait_ = std::max(wait_, def_.burstSeconds);
        } else if (reserve_ <= 0 && (pulled || !def_.automatic)) {
            r.dry = true;
        }
    }
    // Who asks for rounds when there are none is told as by the trigger, and gets what comes after that.
    if (reload && clip_ == 0 && reserve_ <= 0 && wait_ <= 0) r.dry = true, asked_ = false, wait_ = std::max(def_.interval, 0.3f);
    if ((((reload || asked_) && clip_ < def_.clipSize) || clip_ == 0) && reserve_ > 0 && wait_ <= 0) {
        reload_ = times_.load;
        loaded_ = counted_ = asked_ = false;
        r.reloadStarted = true;
    }
    return r;
}

float Gun::spread(bool crouching, float moving) const {
    float s = (def_.spread + heat_) * (1 + def_.moveSpread * clampf(moving, 0, 1));
    if (crouching) s *= def_.crouchSpread;
    const float aimed = def_.scopes.empty() ? def_.zoomSpread : def_.scopes[scope_].spread;
    return s * (1 + (aimed - 1) * zoom_);
}

float Gun::unsteady() const {
    if (def_.scopes.empty() || zoom_ <= 0 || def_.scopes[scope_].settle <= 0) return 0;
    return 1 - clampf(steady_ / def_.scopes[scope_].settle, 0, 1);
}

Vec3 spreadDirection(Vec3 forward, float halfAngle, std::mt19937& rng) {
    std::uniform_real_distribution<float> unit(0, 1);
    const float turn = unit(rng) * 2 * kPi, r = std::tan(clampf(halfAngle, 0, 1.4f)) * unit(rng);
    const Vec3 side = normalize(cross(forward, std::fabs(forward.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}));
    const Vec3 up = cross(side, forward);
    return normalize(forward + side * (std::cos(turn) * r) + up * (std::sin(turn) * r), forward);
}

}  // namespace rage::game
