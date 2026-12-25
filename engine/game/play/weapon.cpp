#include "engine/game/play/weapon.h"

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

bool readWeapon(DeclLibrary& decls, const std::string& name, WeaponDef& out) {
    out = WeaponDef();
    out.name = name;
    const Field* w = edit(decls, "weapon", name);
    if (!w) return false;
    out.handsModel = w->text("handsModelMD6");
    out.worldModel = w->text("thirdPersonMD6");
    out.animPrefix = w->text("animPrefix");
    while (!out.animPrefix.empty() && out.animPrefix.back() == '_') out.animPrefix.pop_back();
    out.ammo = w->text("initialAmmoDecl");
    for (const Field* clip : w->list("validAmmoClips"))
        if (sameName(clip->text("validAmmoDecl"), out.ammo)) out.clipSize = int(clip->number("clipSize", 0));
    out.interval = std::max(0.03f, seconds(*w, "firingInterval", out.interval));
    out.range = float(w->number("maxRange", out.range));
    out.recoilPitch = radians(float(-w->number("recoilAngles.pitch")));
    out.zoomFov = radians(float(w->number("ironSightZoom.zoomedFOV")));
    out.zoomSeconds = std::max(0.02f, seconds(*w, "ironSightZoom.zoomTime", out.zoomSeconds));
    out.zoomTurn = float(w->number("ironSightZoom.sensitivity_scale", 1));
    out.zoomMove = float(w->number("ironSightZoom.movement_scale", 1));
    out.zoomSpread = float(w->number("ironSightZoom.spreadReductionWithZoom", 1));
    out.crouchSpread = float(w->number("spreadReductionWithCrouch", 1));
    out.moveSpread = float(w->number("spreadIncreasedByMovement", 0));
    out.automatic = w->text("initialBurstMode") == "BURSTMODE_FULLAUTO";
    if (const Field* s = w->find("skillSettings.skillSettings[1]")) {
        out.pauseMax = seconds(*s, "maxRepullTriggerInterval", out.pauseMax);
        out.pauseMin = std::min(out.pauseMax, seconds(*s, "minRepullTriggerInterval", out.pauseMin));
        out.burstMax = seconds(*s, "maxBurstDuration", out.burstMax);
        out.burstMin = std::min(out.burstMax, seconds(*s, "minBurstDuration", out.burstMin));
    }
    const Field* ammo = edit(decls, "ammo", out.ammo);
    const std::string projectile = ammo ? ammo->text("projectileDecl") : "";
    if (const Field* p = edit(decls, "projectile", projectile)) {
        out.spread = radians(float(p->number("spread")));
        out.spreadPerShot = radians(float(p->number("weaponFeedBack.spreadAdditionPerShot")));
        out.spreadMax = radians(float(p->number("weaponFeedBack.spreadAdditionMax")));
        out.shotSound = p->text("fireSound");
        out.lastShotSound = p->text("lastShotSound");
        if (const Field* d = edit(decls, "damage", p->text("damageDecl"))) {
            out.damage = float(d->number("maxDamage", out.damage));
            out.melee = d->boolean("isMelee");
        }
    }
    // A weapon without cartridges is for hitting people.
    out.melee |= out.clipSize <= 0;
    out.clipSize = std::max(1, out.clipSize);
    return true;
}

void Gun::equip(const WeaponDef& def, int clip, int reserve, float reloadSeconds) {
    *this = Gun();
    def_ = def;
    clip_ = std::clamp(clip, 0, def.clipSize);
    reserve_ = std::max(0, reserve);
    reloadSeconds_ = std::max(0.1f, reloadSeconds);
}

Gun::Result Gun::step(float dt, bool trigger, bool reload, bool aim) {
    Result r;
    wait_ = std::max(0.0f, wait_ - dt);
    heat_ = std::max(0.0f, heat_ - def_.spreadMax * 2 * dt);
    const float zoom = aim && !reloading() && def_.zoomFov > 0 ? 1.0f : 0.0f;
    const float step = dt / def_.zoomSeconds;
    zoom_ += clampf(zoom - zoom_, -step, step);

    // A pull during the pause after a shot counts, one during a reload does not.
    if (trigger && !held_ && !reloading()) queued_ = true;
    held_ = trigger;
    if (reloading()) {
        queued_ = false;
        reload_ -= dt;
        if (reload_ <= 0) {
            const int n = std::min(def_.clipSize - clip_, reserve_);
            clip_ += n, reserve_ -= n;
            reload_ = 0;
            r.reloadDone = true;
        }
        return r;
    }
    if (queued_ && wait_ <= 0) {
        queued_ = false;
        wait_ = def_.interval;
        if (clip_ > 0) {
            --clip_;
            heat_ = std::min(def_.spreadMax, heat_ + def_.spreadPerShot);
            r.fired = true;
        } else {
            r.dry = true;
        }
    }
    if (((reload && clip_ < def_.clipSize) || clip_ == 0) && reserve_ > 0 && wait_ <= 0) {
        reload_ = reloadSeconds_;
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
