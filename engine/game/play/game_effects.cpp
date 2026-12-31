// What a fight leaves in the air and on the walls: the game's own particles where they could be loaded (see
// GameAssets::particles), plain discs otherwise. And the soft shadows under what stands on the ground.
#include <algorithm>
#include <array>
#include <cmath>

#include "engine/game/play/impacts.h"
#include "engine/game/play/part.h"
#include "engine/render/effects.h"
#include "engine/scene/light_field.h"

namespace rage::game {
namespace {

constexpr const char* kImpacts = "default";  // the table for shots that name none
constexpr const char* kBulletHole = "textures/sfx/bullethole_stone";
constexpr const char* kScorch = "textures/particles/decals/explosion_scorch_stone";
constexpr const char* kWallHit = "weapons/impacts/concrete_impact_base";
constexpr const char* kBodyHit = "weapons/impacts/flesh_impact_base";
constexpr const char* kForeignShot = "weapons/muzzleflash/ai_muzzleflash_base";
constexpr const char* kBlast = "weapons/grenades/default_base";
constexpr const char* kBlastLight = "weapons/grenades/default_flash";
constexpr const char* kWaterHit = "weapons/impacts/water_impact_base";  // see water_part.cpp
constexpr const char* kBigBlast = "weapons/rocket/explode_base";

// The player's own shots where nothing says what is seen, by words in the name of the weapon. `scale` is the size its effects give.
struct Muzzle {
    const char* weapon;
    const char* flash;
    float scale;
};
constexpr Muzzle kMuzzles[] = {
    {"shotgun", "weapons/muzzleflash/shotgun_base", 0.4f},
    {"machinegun", "weapons/muzzleflash/machinegun_settler", 0.4f},
    {"rifle", "weapons/muzzleflash/rifle_base", 0.4f},
    {"pistol", "weapons/muzzleflash/pistol_base", 0.4f},
    {"", "weapons/muzzleflash/pistol_base", 0.4f},
};

// A streak of light at a hit is there for a picture or two and comes back with each shot of an automatic gun. The pulse cannon has
// some of ten metres, up to four flashes in a second; with this it is half a one (rage_play --flashes in a dark place).
constexpr float kLongestAtHit = 70;
// The duration in the effects of all guns. Two of the stages would go on for a second, and the flames of several shots stand in the air.
constexpr float kShotLasts = 0.066f;
constexpr uint32_t kSeen = kContentsSolid | kContentsOpaque;  // in some levels the ground one sees is not what one stands on
constexpr size_t kMostShadows = 24;
constexpr size_t kMostShotLights = 4;
constexpr float kShadowsWithin = 2600;
constexpr size_t kMostSunShadows = 12;
constexpr float kSunShadowsWithin = 5000, kManShadeWithin = 1500;
constexpr float kShadeSize = 1 / 0.68f;   // EffectPicture::Shade against what it is the shadow of
constexpr float kUnderWide = 1.8f, kUnderLong = 1.6f;  // the soft shadow under a vehicle, by its size
constexpr float kMostShade = 0.5f;        // of what is there: the game leaves the ground at least half of its light
constexpr float kLeastSunHeight = 0.25f;  // of the direction to the sun: from lower down shadows would be endless
constexpr Vec3 kManHalf{9, 9, 34};

void axesAlong(Vec3 x, Vec3 (&a)[3]) {
    a[0] = normalize(x, {1, 0, 0});
    a[1] = normalize(cross(std::fabs(a[0].z) < 0.99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, a[0]));
    a[2] = cross(a[0], a[1]);
}

}  // namespace

void addParticles(const GameData& game, DeclLibrary& decls, ParticleLibrary& out) {
    for (const char* table : {kImpacts, "settlermachinegun_default", "player_shotgun", "regimeadvanced", "plasmarifle", "default_ai_soundwork"})
        for (const ImpactLook& look : impactLooks(decls, table)) {
            if (!look.particle.empty()) out.add(game, look.particle);
            if (!look.mark.empty()) out.addMark(look.mark);
        }
    for (const char* name : {kWallHit, kBodyHit, kForeignShot, kBlast, kBlastLight, kBigBlast, kWaterHit, "regime/scout/explode"}) out.add(game, name);
    for (const Muzzle& m : kMuzzles) out.add(game, m.flash);
    for (const char* name : {"pistol_fatboy", "pistol_killburst", "pistol_fatmamma", "machinegun_base", "machinegun_auth_advanced", "machinegun_settler_feltrite", "pulse_cannon", "rocketlauncher_base"})
        out.add(game, std::string("weapons/muzzleflash/") + name);
    for (const char* name : {"gore/body_explode", "gore/headshot01", "gore/neck_spray", "gore/neck_spray_trickle", "gore/gib_trail", "gore/gib_splash"}) out.add(game, name);  // see gore_part.cpp
    out.addMark(kBulletHole), out.addMark(kScorch);
}

void Game::impact(const TraceHit& hit, bool quiet, bool mark, const std::string& table) {
    std::vector<ImpactLook>& all = impacts_[table.empty() ? kImpacts : table];
    if (all.empty() && assets_.decls) all = impactLooks(*assets_.decls, table.empty() ? kImpacts : table);
    static const ImpactLook none;
    const ImpactLook& look = all.empty() ? none : all[hit.surfaceType < all.size() ? hit.surfaceType : 0];
    if (!quiet) sound(look.sound.empty() ? "projectile/impacts/bullet/stone_01" : look.sound, hit.position);
    auto def = assets_.particles.find(look.particle);
    if (!def) def = assets_.particles.find(kWallHit);
    // Water keeps no holes.
    if (look.mark.empty() && !look.sound.empty()) mark = false;
    uint32_t hole = assets_.particles.mark(look.mark);
    if (hole == kNone) hole = assets_.particles.mark(kBulletHole);
    if (def) {
        // Of a load of shot only some raise dust: one cloud hides the next.
        if (!quiet || looks(0, 1) < 0.25f) show_.start(def, hit.position + hit.normal, hit.normal, 0.6f, kLongestAtHit);
    } else {
        effects_.push_back({Effect::Kind::Dust, hit.position + hit.normal * 3, hit.normal * 30, 0, 0.5f, 14});
        effects_.push_back({Effect::Kind::Spark, hit.position + hit.normal, hit.normal, 0, 0.07f, 6});
    }
    if (!mark) return;
    const float size = looks(7, 10), room = roomFor(hit.position, hit.normal, size), turn = looks(0, 6.28f);
    if (room <= 0) return;
    if (hole != kNone) return void(show_.mark(hole, hit.position, hit.normal, room, 60, turn));
    marks_.push_back({Effect::Kind::Mark, hit.position + hit.normal * 0.3f, hit.normal, 0, 0, 3.2f});
    if (marks_.size() > 48) marks_.pop_front();
}

void Game::leaveMark(const std::string& material, Vec3 at, float size) {
    TraceHit ground;
    if (!solids_ || !(size > 0) || !solids_->trace(at + Vec3{0, 0, 20}, at - Vec3{0, 0, 120}, kSeen, ground)) return;
    if (Sprite* s = show_.mark(assets_.particles.mark(material), ground.position, ground.normal, size, 60, looks(0, 6.28f)); s && size > 80) layOnGround(*s, true);
}

void Game::throwCase(const WeaponDef& w, Vec3 at, Vec3 way, Vec3 along) {
    if (w.casing.empty() || spent_.size() >= 16) return;
    // How fast is a guess: the number in the data is far more than a hand's breadth would take to cross the picture.
    const float s = w.casingSpread;
    const Vec3 off = normalize(way + Vec3{looks(-s, s), looks(-s, s), looks(-s, s)}, {0, 0, 1});
    spent_.push_back({w.casing, at, off * looks(110, 170) + along});
}

// Out of the gun in the hands, where that was drawn last.
void Game::throwOwnCase() {
    Axis look;
    look.x = forwardFromAngles(yaw_, pitch_), look.y = -rightFromYaw(yaw_), look.z = cross(look.x, look.y);
    throwCase(gun_.def(), playerEye() + look.toWorld(ejector_.at), look.toWorld(ejector_.way), motion_.velocity);
}

void Game::lightUp(EntityId by, const WeaponDef& weapon, Vec3 at) {
    const auto fx = weapon.fx.empty() || assets_.roundLight == kNone ? nullptr : assets_.effectDecls.fx(weapon.fx);
    if (!fx) return;
    for (const FxPart& p : fx->parts) {
        if (!(p.light.radius > 0) || !p.startsWith("FX_WEAPON_START_FIRE") || (p.ammo >= 0 && p.ammo != weapon.ammoKind)) continue;
        const auto known = std::find_if(shotLights_.begin(), shotLights_.end(), [&](const ShotLight& l) { return l.by == by; });
        if (known == shotLights_.end() && shotLights_.size() >= kMostShotLights) return;
        ShotLight& l = known == shotLights_.end() ? shotLights_.emplace_back() : *known;
        l = {by, {at + p.offset, p.light.radius, p.light.color, assets_.roundLight}, 0};
        return;
    }
}

void Game::flash(Vec3 at, float size, Vec3 direction) {
    const auto def = lengthSq(direction) > 0 ? assets_.particles.find(kForeignShot) : nullptr;
    if (!def) return effects_.push_back({Effect::Kind::Flash, at, {}, 0, 0.05f, size});
    Vec3 axis[3];
    axesAlong(direction, axis);
    show_.start(def, at, axis, calm_ ? 0.2f : 0.4f, 0, kShotLasts);
}

void Game::particle(const char* name, Vec3 at, Vec3 up, float scale) {
    if (const auto def = assets_.particles.find(name)) show_.start(def, at, up, scale);
}

void Game::stain(const std::string& material, const TraceHit& on, float size) {
    if (const float room = roomFor(on.position, on.normal, size); room > 0) show_.mark(assets_.particles.mark(material), on.position, on.normal, room, 60, looks(0, 6.28f));
}

float Game::roomFor(Vec3 at, Vec3 normal, float size) const {
    if (!solids_) return size;
    constexpr float kRim = 0.36f, kLeast = 0.4f;  // where there is still something in the pictures, and how much smaller it may get
    const Vec3 n = normalize(normal, {0, 0, 1}), x = normalize(cross(n, std::fabs(n.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}), {1, 0, 0}), y = cross(n, x);
    const auto lies = [&](float wide) {
        const float deep = std::max(1.0f, wide * 0.12f);  // uneven it may be
        for (const Vec3& side : {x, -x, y, -y}) {
            const Vec3 p = at + side * (wide * kRim);
            TraceHit hit;
            if (!solids_->trace(p + n * deep, p - n * deep, kSeen | kShotContents, hit) || dot(hit.normal, n) < 0.7f) return false;
        }
        return true;
    };
    for (float share = 1; share >= kLeast; share *= 0.75f)
        if (lies(size * share)) return size * share;
    return 0;
}

void Game::splash(const char* particle, Vec3 at) {
    if (const auto def = assets_.particles.find(particle)) show_.start(def, at, Vec3{0, 0, 1}, 0.8f);
}

void Game::blood(Vec3 at, Vec3 away) {
    if (const auto def = assets_.particles.find(kBodyHit)) return show_.start(def, at, -away);
    for (int i = 0; i < 3; ++i) {
        const Vec3 v = away * 40 + Vec3{looks(-30, 30), looks(-30, 30), looks(0, 40)};
        effects_.push_back({Effect::Kind::Blood, at, v, 0, looks(0.25f, 0.4f), looks(7, 12)});
    }
}

// What comes out behind somebody who is hit lands on the wall or the floor there. The picture and how long it stays are the
// game's; how far it flies and how large it gets are guesses.
void Game::splatter(const Bandit& who, Vec3 at, Vec3 away) {
    constexpr float kReach = 130, kEvery = 0.1f;  // the pellets of one shot leave one
    const Entity* e = world_->get(who.entity());
    if (!e || lengthSq(away) < 0.5f || seconds() < nextSplatter_) return;
    const Field* how = e->fields.find("aiEditable.death.hurtSprayDecalParms");
    const uint32_t material = how ? assets_.particles.mark(how->text("decalMat")) : kNone;
    if (material == kNone) return;
    TraceHit hit;
    const Vec3 d = normalize(away + Vec3{looks(-0.15f, 0.15f), looks(-0.15f, 0.15f), looks(-0.35f, 0.0f)});
    // If there is no wall it falls to the ground on its way.
    const Vec3 falls = at + d * (kReach * 0.5f);
    if (!solids_->trace(at, at + d * kReach, kContentsSolid, hit) && !solids_->trace(falls, falls - Vec3{0, 0, kReach}, kContentsSolid, hit)) return;
    nextSplatter_ = seconds() + kEvery;
    const float room = roomFor(hit.position, hit.normal, looks(22, 38));
    if (room > 0) show_.mark(material, hit.position, hit.normal, room, clampf(how->number("lifetime", 15000) / 1000, 1, 60), looks(0, 6.28f));
}

bool Game::burst(const std::string& effect, Vec3 at) {
    const auto def = assets_.particles.find(effect);
    if (def) show_.start(def, at, Vec3{0, 0, 1});
    return def != nullptr;
}

void Game::layOnGround(Sprite& s, bool level) const {
    constexpr int kRow = 6;
    Vec3 x, y;
    sidesOnSurface(s, x, y);
    const float reach = std::max(length(x), length(y)) * 0.5f;
    auto over = std::make_shared<std::vector<Vec3>>();
    std::array<Vec3, kRow * kRow> normals;  // zero: nothing there to lie on
    for (int j = 0; j < kRow; ++j)
        for (int i = 0; i < kRow; ++i) {
            Vec3 p = s.position + x * (float(i) * 2 / (kRow - 1) - 1) - y * (float(j) * 2 / (kRow - 1) - 1);
            TraceHit hit;
            Vec3& n = normals[size_t(j * kRow + i)] = {};
            if (solids_->trace(p + Vec3{0, 0, reach}, p - Vec3{0, 0, reach}, kSeen, hit) && hit.normal.z > 0.4f) p = hit.position, n = hit.normal;
            over->push_back(p);
        }
    constexpr float kStep = 5, kLevel = 0.998f;
    const Vec3 up = s.normal;
    for (size_t n = 0; level && up.z > kLevel && n < normals.size(); ++n) {
        Vec3 &p = (*over)[n], &normal = normals[n];
        const bool there = lengthSq(normal) > 0;
        if (there && dot(p - s.position, up) < kStep) continue;
        // Something has to be in the way, and the ground has to reach up to it: else this would hang in the air.
        const Vec3 flat = p - up * dot(p - s.position, up), from = s.position + up * kStep;
        TraceHit wall, ground;
        bool reaches = solids_->trace(from, flat + up * kStep, kSeen, wall);
        const Vec3 foot = wall.position - normalize(flat - s.position) * 2;
        for (const float part : {1.0f, 0.5f}) {
            const Vec3 q = from + (foot - from) * part;
            reaches = reaches && solids_->trace(q, q - up * (kStep * 2), kSeen, ground) && dot(ground.normal, up) > kLevel;
        }
        if (reaches) p = flat, normal = up;
        else if (dot(normal, up) > kLevel) normal = {};  // a slope keeps it
    }
    // Not up a wall, where one corner is on top of it, and not past the edge of a roof: it would hang in the air.
    const auto apart = [&](int a, int b) {
        const Vec3 d = (*over)[size_t(b)] - (*over)[size_t(a)], &n = normals[size_t(a)], &m = normals[size_t(b)];
        return lengthSq(n) == 0 || lengthSq(m) == 0 || std::min(std::fabs(dot(d, n)), std::fabs(dot(d, m))) > length(d) * 0.4f;
    };
    s.gaps = 0;
    for (int cell = 0; cell < (kRow - 1) * (kRow - 1); ++cell) {
        const int a = cell / (kRow - 1) * kRow + cell % (kRow - 1);
        if (apart(a, a + 1) || apart(a, a + kRow) || apart(a + kRow, a + kRow + 1) || apart(a + 1, a + kRow + 1)) s.gaps |= 1u << cell;
    }
    s.over = std::move(over);
}

bool Game::burst(const ProjectileDef& def, Vec3 at) {
    const auto fx = def.fxDecl.empty() ? nullptr : assets_.effectDecls.fx(def.fxDecl);
    if (!fx) return false;
    TraceHit ground;
    const bool stands = solids_ && solids_->trace(at + Vec3{0, 0, 12}, at - Vec3{0, 0, 60}, kSeen, ground);
    std::string surface = impactSurface(stands ? ground.surfaceType : 0);
    for (char& c : surface) c = char(std::toupper(static_cast<unsigned char>(c)));
    const Vec3 up = stands ? ground.normal : Vec3{0, 0, 1}, from = stands ? ground.position + up : at;
    bool shown = false;
    const bool any = std::any_of(fx->parts.begin(), fx->parts.end(), [&](const FxPart& p) { return !p.onScreen && !p.particle.empty() && explodesWith(*fx, p, surface); });
    const float large = any ? goesOff() : 1.0f;
    for (const FxPart& p : fx->parts) {
        if (p.onScreen || !explodesWith(*fx, p, surface)) continue;
        if (const auto particle = p.particle.empty() ? nullptr : assets_.particles.find(p.particle)) show_.start(particle, from + up * std::max(p.offset.z, 0.0f), up, large), shown = true;
        if (stands && !p.mark.empty())
            if (Sprite* s = show_.mark(assets_.particles.mark(p.mark), ground.position, ground.normal, clampf(p.size > 0 ? p.size : p.markSize * 2, 20, 340), 60, looks(0, 6.28f))) layOnGround(*s, true);
    }
    return shown;
}

bool Game::burst(Vec3 at, bool big) {
    const auto def = assets_.particles.find(big ? kBigBlast : kBlast);
    if (!def) return false;
    TraceHit ground;
    const bool stands = solids_ && solids_->trace(at + Vec3{0, 0, 12}, at - Vec3{0, 0, 60}, kSeen, ground);
    const float large = goesOff();
    show_.start(def, stands ? ground.position + ground.normal : at, stands ? ground.normal : Vec3{0, 0, 1}, (big ? 1.5f : 1.0f) * large);
    if (const auto light = assets_.particles.find(kBlastLight)) show_.start(light, at, Vec3{0, 0, 1}, large);
    if (stands)
        if (Sprite* s = show_.mark(assets_.particles.mark(kScorch), ground.position, ground.normal, big ? 340.0f : 230.0f, 60, looks(0, 6.28f))) layOnGround(*s, true);
    return true;
}

void Game::findOwnFlash() {
    ownFlash_.reset();
    const WeaponDef& w = gun_.def();
    ProjectileDef flies;
    blastFollows_ = !w.hitscan && assets_.decls && readProjectile(*assets_.decls, w.projectile, flies) && flies.blast > 0;
    const auto fx = w.fx.empty() ? nullptr : assets_.effectDecls.fx(w.fx);
    if (!fx) return;
    for (const FxPart& p : fx->parts)
        if (p.startsWith("FX_WEAPON_START_FIRE") && (p.ammo < 0 || p.ammo == w.ammoKind) && p.particle.find("muzzleflash/") != std::string::npos && p.particle.find("smoke") == std::string::npos) {
            ownFlash_ = p;
            return;
        }
}

float ownFlashSize(bool automatic, float sinceLast) {
    if (automatic) return 0.75f;
    // A pistol is tapped as often as three times a second. The first shot is as large as ever.
    return 1.0f + 0.6f * clampf((sinceLast - 0.5f) / 0.4f, 0, 1);
}

bool Game::drawOwnFlash(Vec3 tip, Vec3 forward, DynamicFrame& frame) const {
    const std::string name = lowerName(gun_.def().name);
    std::shared_ptr<const ParticleDef> def;
    float scale = 1;
    if (const FxPart* p = ownFlash_ ? &*ownFlash_ : nullptr; p && (def = assets_.particles.find(p->particle))) scale = p->size > 0 ? p->size : 0.5f;
    for (const Muzzle& m : kMuzzles)
        if (!def && name.find(m.weapon) != std::string::npos && (def = assets_.particles.find(m.flash))) {
            scale = m.scale;
            break;
        }
    if (!def) return false;
    // The gun is seen through a lens of its own. This is where the world's lens shows the same spot.
    const GameView v = view();
    const Vec3 ahead = forwardFromAngles(v.yaw, v.pitch), off = tip - v.eye;
    const float depth = dot(off, ahead), wider = std::tan(v.fovY * 0.5f) / std::tan(frame.viewModelFovY * 0.5f);
    const Vec3 at = v.eye + ahead * depth + (off - ahead * depth) * wider;
    Vec3 axis[3];
    axesAlong(forward, axis);
    // It stays with the gun, so it is started anew for each picture, as old as it is by now.
    ParticleShow one{uint32_t(shots_ * 977)};
    // One that comes many times a second has to stay small, or it is more than people with photosensitive epilepsy can
    // stand: a quarter of what one sees at a glance, three times a second (measured with rage_play --flashes).
    // Where a blast follows, that makes two at once.
    // For the same reason it is as large in the picture whatever the angle the hands are seen under.
    one.start(def, at, axis, scale * std::tan(v.fovY * 0.5f) / std::tan(radians(kFlashLens * 0.5f)) * (calm_ || blastFollows_ ? 0.7f : flashSize_));
    one.update((1 - muzzleFlash_) * 0.05f);
    const size_t from = frame.sprites.size();
    one.draw(frame);
    for (size_t i = from; i < frame.sprites.size() && calm_; ++i) frame.sprites[i].color.w *= 0.35f;
    return true;
}

void Game::drawShadows(DynamicFrame& frame, size_t firstPerson, size_t lastPerson) const {
    if (!solids_) return;
    const Vec3 eye = view().eye;
    size_t count = 0;
    // `sunny`: how dark the sun's shadow of the same thing is. Where both lie over each other they are as dark as one may be.
    auto shadow = [&](Vec3 feet, Vec3 along, float wide, float highest, float sunny) {
        if (count >= kMostShadows || lengthSq(feet - eye) > kShadowsWithin * kShadowsWithin) return;
        TraceHit ground;
        if (!solids_->trace(feet + Vec3{0, 0, 24}, feet - Vec3{0, 0, highest}, kSeen, ground)) return;
        Sprite s;
        s.position = ground.position, s.normal = ground.normal;
        s.size = wide, s.stretch = along, s.shadow = true, s.encoded = true;
        const float height = clampf((feet.z - ground.position.z) / highest, 0, 1);  // jumping
        s.color = {0, 0, 0, (kMostShade - sunny) / (1 - sunny) * (1 - height)};
        if (s.color.w < 0.03f) return;
        s.rect = effectRect(EffectPicture::Soft);
        if (lengthSq(along) > 0) layOnGround(s);  // vehicles
        frame.sprites.push_back(s);
        ++count;
    };
    // The sun's: where the line from the sun through the middle meets the ground. As dark as the sun's part of the light there.
    const LightField* light = assets_.light && !assets_.light->sun.empty() ? assets_.light.get() : nullptr;
    const Vec3 toSun = light ? light->sun.toSun() : Vec3{0, 0, 1};
    size_t shades = 0;
    auto shade = [&](Vec3 middle, const Vec3 (&half)[3], Vec3 forward, float within) -> float {
        const float away = length(middle - eye);
        if (!light || toSun.z < kLeastSunHeight || shades >= kMostSunShadows || away > within) return 0;
        TraceHit ground;
        if (!solids_->trace(middle, middle - toSun * (600 / toSun.z), kSeen, ground) || ground.normal.z < 0.5f || dot(ground.normal, toSun) < 0.1f) return 0;
        const PlaceLight there = light->at(ground.position + ground.normal * 12);
        const auto gray = [](Vec3 c) { return c.x * 0.3f + c.y * 0.59f + c.z * 0.11f; };
        const float sun = gray(there.sun) * std::max(0.0f, dot(ground.normal, toSun)), rest = gray(there.cube[4]);
        const float dark = std::min(kMostShade, sun / std::max(sun + rest, 1e-3f)) * clampf((within - away) / (within * 0.25f), 0, 1);
        if (dark < 0.03f) return 0;
        const Vec3 n = ground.normal, f = normalize(forward - n * dot(forward, n), {1, 0, 0}), r = cross(n, f);
        float lengthwise = 0, across = 0;
        for (const Vec3& h : half) {
            const Vec3 on = h - toSun * (dot(h, n) / dot(toSun, n));
            lengthwise += std::fabs(dot(on, f)), across += std::fabs(dot(on, r));
        }
        Sprite s;
        s.position = ground.position, s.normal = n;
        s.size = across * 2 * kShadeSize, s.stretch = f * std::max(1.0f, lengthwise * 2 * kShadeSize - s.size);
        s.shadow = true, s.encoded = true, s.color = {0, 0, 0, dark};
        s.rect = effectRect(EffectPicture::Shade);
        layOnGround(s);
        frame.sprites.push_back(s);
        ++shades;
        return dark;
    };
    const auto person = [&](Vec3 feet) {
        const Vec3 half[3] = {{kManHalf.x, 0, 0}, {0, kManHalf.y, 0}, {0, 0, kManHalf.z}};
        shadow(feet, {}, 48, 60, shade(feet + Vec3{0, 0, kManHalf.z}, half, {-toSun.x, -toSun.y, 0}, kManShadeWithin));
    };
    for (size_t i = firstPerson; i < lastPerson && i < frame.world.size(); ++i) {
        const DynamicInstance& d = frame.world[i];
        if (d.jointCount >= 40 && !d.wounded) person({d.transform.m[12], d.transform.m[13], d.transform.m[14]});
    }
    // The cast of a film, and what only stands there. Who sits in a vehicle has the shadow of that.
    std::vector<GamePart::Standing> cast;
    for (const auto& p : parts_) p->standing(cast);
    const auto aboard = [&](Vec3 at) {
        return std::any_of(cast.begin(), cast.end(), [&](const GamePart::Standing& v) {
            const Vec3 d = at - v.feet;
            return v.vehicle() && std::fabs(dot(d, v.half[0])) < lengthSq(v.half[0]) && std::fabs(dot(d, v.half[1])) < lengthSq(v.half[1]) && std::fabs(d.z) < 60;
        });
    };
    for (const GamePart::Standing& s : cast)
        if (!s.vehicle() && !aboard(s.feet)) person(s.feet);
    std::vector<Car*> cars;
    if (car_) cars.push_back(car_.get());
    for (const auto& p : parts_) p->vehicles(cars), p->silent(cars);
    for (const Parked& p : parked_)
        if (p.there && (!car_ || p.entity != car_->entity)) cars.push_back(p.car.get());
    shades = 0;
    for (const GamePart::Standing& s : cast) {
        if (!s.vehicle()) continue;
        const float along = length(s.half[0]), wide = length(s.half[1]) * 2 * kUnderWide;
        const Vec3 forward = s.half[0] * (1 / along);
        shadow(s.feet, forward * std::max(1.0f, along * 2 * kUnderLong - wide), wide, 230, shade(s.feet + s.half[2] * 2, s.half, forward, kSunShadowsWithin));
    }
    for (Car* c : cars) {
        const Aabb& box = c->vehicle.spec().box;
        const RigidTransform at = c->vehicle.pose(ahead_);  // as it is drawn
        const Vec3 forward = rotate(at.rotation, {1, 0, 0}), middle = at.translation + rotate(at.rotation, (box.min + box.max) * 0.5f);
        const float wide = (box.max.y - box.min.y) * kUnderWide;
        Vec3 size = (box.max - box.min) * 0.5f;
        size.z *= 0.8f;  // only guns and bars reach higher
        const Vec3 half[3] = {forward * size.x, rotate(at.rotation, {0, size.y, 0}), rotate(at.rotation, {0, 0, size.z})};
        const float sunny = shade(middle, half, forward, kSunShadowsWithin);
        shadow(middle - Vec3{0, 0, (box.min.z + box.max.z) * 0.5f}, forward * std::max(1.0f, (box.max.x - box.min.x) * kUnderLong - wide), wide, 230, sunny);
    }
}

}  // namespace rage::game
