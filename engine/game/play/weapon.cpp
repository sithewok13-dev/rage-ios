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
    return h;
}

float damageAt(const WeaponDef& w, float distance) {
    if (w.optimalRange <= 0 || w.range <= w.optimalRange) return 1;
    return 1 + (w.farDamage - 1) * clampf((distance - w.optimalRange) / (w.range - w.optimalRange), 0, 1);
}

bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out, const std::string& wantedAmmo) {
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
    out.zoomSeconds = std::max(0.02f, seconds(*w, "ironSightZoom.zoomTime", out.zoomSeconds));
    out.zoomTurn = float(w->number("ironSightZoom.sensitivity_scale", 1));
    out.zoomMove = float(w->number("ironSightZoom.movement_scale", 1));
    out.zoomSpread = float(w->number("ironSightZoom.spreadReductionWithZoom", 1));
    // The first step of a scope that is part of the weapon. Others only have one with the monocular on them.
    if (const std::vector<const Field*> scope = w->list("scopeZoom"); !scope.empty() && scope[0]->text("scopeGuiNum") == "SCOPE_RIFLE" && scope[0]->number("zoomedFOV") > 0) {
        const Field& f = *scope[0];
        out.scope = true;
        out.zoomFov = radians(float(f.number("zoomedFOV")));
        out.zoomSeconds = std::max(0.02f, seconds(f, "zoomTime", out.zoomSeconds));
        out.zoomTurn = float(f.number("sensitivity_scale", double(out.zoomTurn)));
        out.zoomMove = float(f.number("movement_scale", double(out.zoomMove)));
        out.zoomSpread = float(f.number("spreadReductionWithZoom", double(out.zoomSpread)));
    }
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
    if (out.hands == "doublebarrelshotgun") out.hands = "double_barreledshotgun";
    out.hands = out.hands.empty() ? "hands/" : out.hands + "/";
    for (const Field& f : w->children)
        if (f.block && f.key.find("MD6Info") != std::string::npos)
            for (const std::string& part : f.names("meshesShownWithUpgrade")) out.hiddenParts.push_back(part);
    if (const Field* p = edit(decls, "projectile", w->text("pistolWhipProjectile"))) {
        out.blow.reach = float(p->number("maxRange", 112));
        const Field* d = edit(decls, "damage", p->text("damageDecl"));
        out.blow.damage = d ? float(d->number("maxDamage", 10)) : 10;
        out.blow.damageDecl = p->text("damageDecl");
    }
    if (const Field* s = w->find("skillSettings.skillSettings[1]")) {
        out.pauseMax = seconds(*s, "maxRepullTriggerInterval", out.pauseMax);
        out.pauseMin = std::min(out.pauseMax, seconds(*s, "minRepullTriggerInterval", out.pauseMin));
        out.burstMax = seconds(*s, "maxBurstDuration", out.burstMax);
        out.burstMin = std::min(out.burstMax, seconds(*s, "minBurstDuration", out.burstMin));
    }
    const Field* ammo = edit(decls, "ammo", out.ammo);
    if (ammo) {
        out.shootPostfix = ammo->text("shootAnimPostfix");
        for (const std::string& part : ammo->names("meshesHiddenOnWeapon")) out.hiddenParts.push_back(part);
    }
    out.projectile = ammo ? ammo->text("projectileDecl") : "";
    if (const Field* p = edit(decls, "projectile", out.projectile)) {
        out.hitscan = p->boolean("hitscan", true);
        out.pellets = std::clamp(int(p->number("spawnCount", 1)), 1, 32);
        if (const Field* falloff = p->find("damageFalloff"); falloff && !falloff->block) {
            // Read as the share left at the greatest distance; the weapon's best range is where it starts.
            out.farDamage = clampf(float(p->number("damageFalloff", 1)), 0, 1);
            out.optimalRange = out.optimalMax > 0 ? out.optimalMax : 0.25f * float(p->number("maxRange", out.range));
        }
        if (!out.handsModel.empty() || out.pellets > 1) out.range = std::min(out.range, float(p->number("maxRange", out.range)));
        out.spread = radians(float(p->number("spread")));
        out.spreadPerShot = radians(float(p->number("weaponFeedBack.spreadAdditionPerShot")));
        out.spreadMax = radians(float(p->number("weaponFeedBack.spreadAdditionMax")));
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
    clip_ = std::clamp(clip, 0, def.clipSize);
    reserve_ = std::max(0, reserve);
    times_ = {std::max(0.1f, times.load), std::max(0.1f, times.again), std::max(0.0f, times.after)};
}

Gun::Result Gun::step(float dt, bool trigger, bool reload, bool aim) {
    Result r;
    wait_ = std::max(0.0f, wait_ - dt);
    heat_ = std::max(0.0f, heat_ - def_.spreadMax * 2 * dt);
    const float zoom = aim && !reloading() && def_.zoomFov > 0 ? 1.0f : 0.0f;
    const float step = dt / def_.zoomSeconds;
    zoom_ += clampf(zoom - zoom_, -step, step);

    // A pull during the pause after a shot counts, one during a reload does not.
    const bool pulled = trigger && !held_;
    if (trigger && (!held_ || def_.automatic) && !reloading()) queued_ = true;
    if (!trigger && def_.automatic) queued_ = false;
    held_ = trigger;
    if (reloading()) {
        queued_ = false;
        reload_ -= dt;
        // Shells that are in already can be fired.
        if (def_.shellsPerReload > 0 && pulled && clip_ > 0 && !loaded_) loaded_ = true, reload_ = std::max(0.05f, times_.after);
        if (reload_ > 0) return r;
        reload_ = 0;
        if (!loaded_) {
            const int room = std::min(def_.clipSize - clip_, reserve_), n = def_.shellsPerReload > 0 ? std::min(room, def_.shellsPerReload) : room;
            clip_ += n, reserve_ -= n;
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
    if (queued_ && wait_ <= 0) {
        queued_ = false;
        // An empty one with rounds left reloads below. A pull must not put that off, or whoever keeps pulling never could.
        if (clip_ > 0 || reserve_ <= 0) wait_ = def_.interval;
        if (clip_ > 0) {
            --clip_;
            heat_ = std::min(def_.spreadMax, heat_ + def_.spreadPerShot);
            r.fired = true;
        } else if (reserve_ <= 0 && (pulled || !def_.automatic)) {
            r.dry = true;
        }
    }
    if (((reload && clip_ < def_.clipSize) || clip_ == 0) && reserve_ > 0 && wait_ <= 0) {
        reload_ = times_.load;
        loaded_ = false;
        r.reloadStarted = true;
    }
    return r;
}

float Gun::spread(bool crouching, float moving) const {
    float s = (def_.spread + heat_) * (1 + def_.moveSpread * clampf(moving, 0, 1));
    if (crouching) s *= def_.crouchSpread;
    return s * (1 + (def_.zoomSpread - 1) * zoom_);
}

Vec3 spreadDirection(Vec3 forward, float halfAngle, std::mt19937& rng) {
    std::uniform_real_distribution<float> unit(0, 1);
    const float turn = unit(rng) * 2 * kPi, r = std::tan(clampf(halfAngle, 0, 1.4f)) * unit(rng);
    const Vec3 side = normalize(cross(forward, std::fabs(forward.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}));
    const Vec3 up = cross(side, forward);
    return normalize(forward + side * (std::cos(turn) * r) + up * (std::sin(turn) * r), forward);
}

}  // namespace rage::game
