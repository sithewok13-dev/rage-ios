// The gunners beside the roads: idTowerTurret, a mast with a gun on it, and the man in it, an idAFEntity_Dummy. He looks
// about, turns to whoever comes into reach, and fires until either he or his mast is no more.
#include <algorithm>

#include "engine/game/play/part.h"
#include "engine/game/play/projectile.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
// Chosen by feel.
constexpr float kTurn = 0.9f, kSearch = 0.35f;       // radians per second, if the level does not say
constexpr float kOnVehicle = 0.35f, kOnFoot = 0.3f;  // factors on the damage of its bullets
constexpr float kSpread = 1.7f * kPi / 180;
constexpr float kFire = 2.2f, kRest = 1.6f, kNotice = 0.9f;  // seconds
constexpr float kGunnerHealth = 90;
constexpr float kTurnHeard = 0.05f, kTurnRings = 0.15f, kTurnWithin = 4096;  // from this fast on, radians per second; so long after it; units
constexpr uint64_t kHumKey = 0x544f570000000000ull;
constexpr Vec3 kManBox{26, 26, 84};
constexpr const char* kShot = "weapon/useable_turret/mono_fire_01";

float number(const Field& f, const char* path, float fallback, float least, float most) {
    const double v = f.number(path, fallback);
    return v >= double(least) && v <= double(most) ? float(v) : fallback;
}
bool meets(Vec3 lo, Vec3 hi, Vec3 a, Vec3 b, float& along) {
    float enter = 0, leave = 1;
    for (int i = 0; i < 3; ++i) {
        const float d = b[i] - a[i];
        if (std::fabs(d) < 1e-6f) {
            if (a[i] < lo[i] || a[i] > hi[i]) return false;
            continue;
        }
        const float s = (lo[i] - a[i]) / d, t = (hi[i] - a[i]) / d;
        enter = std::max(enter, std::min(s, t)), leave = std::min(leave, std::max(s, t));
    }
    if (enter <= leave) along = enter;
    return enter <= leave;
}

class NothingLogic : public EntityLogic {};

class TowerPart : public GamePart {
public:
    const char* name() const override { return "towers"; }
    void classes(World& w) override {
        w.registerClass("idTowerTurret", [] { return std::make_unique<NothingLogic>(); });
    }
    void begin(Game& g) override { find(g); }
    void event(Game&, const Event& e) override { search_ |= e.type == Event::Type::Spawned || e.type == Event::Type::LayerOn; }

    void step(Game& g, const GameInput&) override {
        ++ticks_;
        if (search_) search_ = false, find(g);
        for (Tower& t : towers_) {
            const Entity* e = g.world().get(t.entity);
            if (t.fallen || !e || !e->present()) continue;
            t.since += kDt;
            const float far = length(g.playerFeet() - t.at);
            if (far > t.range * 1.6f) continue;
            pose(g, t);
            if (t.gunner <= 0) continue;
            const float before = t.yaw;
            command(g, t, far);
            if (std::fabs(std::remainder(t.yaw - before, 2 * kPi)) > kTurnHeard * kDt) t.heard = kTurnRings;
            else t.heard -= kDt;
            if (t.heard > 0 && !t.turning.empty() && far < kTurnWithin) g.hum(kHumKey + uint64_t(t.entity), t.turning, t.seat, 0, 0);
        }
    }

    float onWay(Vec3 a, Vec3 b) override {
        float first = 2;
        struck_ = nullptr;
        for (Tower& t : towers_) {
            if (t.fallen || !t.there) continue;
            float along;
            // Whoever aims at the man gets him, although the box of the mast is around him.
            if (t.gunner > 0 && meets(t.seat - Vec3{kManBox.x, kManBox.y, 0}, t.seat + kManBox, a, b, along)) {
                if (along < first) first = along, struck_ = &t, man_ = true;
            } else if (meets(t.at - Vec3{t.half, t.half, 20}, t.at + Vec3{t.half, t.half, t.height}, a, b, along) && along < first) first = along, struck_ = &t, man_ = false;
        }
        return first;
    }
    void struck(Game& g, Vec3 at, Vec3 direction, float damage, EntityId by) override {
        if (!struck_) return;
        Tower& t = *struck_;
        const bool own = by == g.world().player();
        t.woken = 8;
        if (man_) {
            g.blood(at, direction);
            t.gunner -= damage;
            if (own) g.markHit(t.gunner <= 0);
            if (t.gunner <= 0) t.since = 0, g.log("the gunner of " + t.name + " is dead"), g.sound(t.fall.empty() ? "" : "bandits/death_01", t.seat);
            return;
        }
        TraceHit hit;
        hit.position = at, hit.normal = normalize(-direction, {0, 0, 1});
        g.impact(hit, g.random(0, 1) < 0.6f);
        hurt(g, t, damage, by);
    }
    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        for (Tower& t : towers_) {
            if (t.fallen || !t.there || by != g.world().player()) continue;
            // From the mast at the height of the blast.
            const Vec3 near{t.at.x, t.at.y, clampf(at.z, t.at.z, t.at.z + t.height)};
            const float d = std::max(0.0f, length(near - at) - t.half) / def.blastRadius;
            if (d < 1) hurt(g, t, def.blast * (1 - 0.85f * d), by);
        }
    }
    void marks(Game&, std::vector<Game::Mark>& out) override {
        for (const Tower& t : towers_)
            if (!t.fallen && t.there && t.gunner > 0) out.push_back({t.entity, t.seat + Vec3{0, 0, 40}, {}});
    }
    bool fighting() override {
        return std::any_of(towers_.begin(), towers_.end(), [](const Tower& t) { return !t.fallen && t.gunner > 0 && t.phase == Tower::Phase::Fire; });
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        const Vec3 eye = g.view().eye;
        for (Tower& t : towers_) {
            const Entity* e = g.world().get(t.entity);
            if (t.fallen || !e || !e->present() || !t.model || t.model->mesh == kNone || length(t.at - eye) > 16000) continue;
            if (t.joints.empty()) pose(g, t);
            std::vector<JointMatrix> palette;
            skinningPalette(t.model->model.skeleton, t.joints, palette);
            frame.pose(frame.add(t.model->mesh, t.place), palette.data(), palette.size());
            if (!t.man || t.man->mesh == kNone || !g.assets().anims || length(t.at - eye) > 9000) continue;
            const Skeleton& s = t.man->model.skeleton;
            const std::shared_ptr<const AnimClip> clip = g.assets().anims(t.man->model.def, t.gunner > 0 ? t.idle : t.death, 0);
            if (!clip) continue;
            Pose p = s.bind;
            const float fps = float(std::max(1, clip->framesPerSecond())), last = float(clip->lastFrame());
            clip->sample(t.gunner > 0 ? float(std::fmod(double(ticks_) * double(fps) / kTicksPerSecond, double(std::max(1.0f, last)))) : std::min(last, t.since * fps), s, p);
            std::vector<JointMatrix> own;
            modelMatrices(s, p, own);
            skinningPalette(s, own, palette);
            frame.pose(frame.add(t.man->mesh, Mat4::translation(t.seat) * Mat4::rotationZ(t.yaw)), palette.data(), palette.size());
        }
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        std::set<std::string> gone = past_;
        for (const Tower& t : towers_)
            if (!io.reading() && (t.fallen || t.gunner <= 0)) gone.insert(t.name);
        uint32_t n = uint32_t(gone.size());
        io.io(n);
        if (n > 1000) return io.fail();
        if (io.reading()) {
            for (uint32_t i = 0; i < n && !io.failed(); ++i) {
                std::string s;
                io.io(s);
                if (!io.failed()) past_.insert(s);
            }
        } else {
            for (std::string s : gone) io.io(s);
        }
    }

private:
    struct Tower {
        float turn = kTurn, search = kSearch;
        EntityId entity = kNoEntity, dummy = kNoEntity;
        std::string name;
        const CharacterModel* model = nullptr;
        const CharacterModel* man = nullptr;
        std::string idle, death, seatJoint, yawJoint, pitchJoint, fall, notice, turning;
        WeaponDef weapon;
        Vec3 at;
        Mat4 place;
        float facing = 0;  // of the mast
        float health = 1000, gunner = kGunnerHealth, range = 6000, view = radians(45), sweep = kPi;
        float height = 480, half = 34;
        // Now.
        std::vector<JointMatrix> joints;
        Vec3 seat, muzzle;
        float yaw = 0, pitch = 0, looked = 0;  // yaw in the world
        enum class Phase : uint8_t { Look, Notice, Fire, Rest } phase = Phase::Look;
        float left = 0, shot = 0, woken = 0, since = 0, heard = 0;
        bool sees = false, fallen = false, there = false;
    };

    void find(Game& g) {
        World& w = g.world();
        struck_ = nullptr;
        for (Tower& t : towers_) {
            const Entity* e = w.get(t.entity);
            t.there = e && e->present();
        }
        for (const Entity& e : w.entities()) {
            if (e.className != "idTowerTurret" || !e.active || std::any_of(towers_.begin(), towers_.end(), [&](const Tower& t) { return t.entity == e.id; })) continue;
            Tower t;
            t.entity = e.id, t.name = e.name, t.at = e.origin, t.there = e.present();
            t.facing = t.yaw = t.looked = std::atan2(e.axis.x.y, e.axis.x.x);
            t.place = Mat4::translation(e.origin) * Mat4::rotationZ(t.facing);
            const Field& f = e.fields;
            t.model = g.assets().model(f.text("renderModelInfo.model"));
            if (t.model && t.model->model.bindBounds.valid()) {
                const Aabb& b = t.model->model.bindBounds;
                t.height = std::max(100.0f, b.max.z - 40), t.half = clampf(std::min(b.max.x - b.min.x, b.max.y - b.min.y) * 0.45f, 34, 90);
            }
            t.health = number(f, "health", 1000, 1, 1e6f);
            t.turn = number(f, "turnSpeed", kTurn, 0.05f, 20), t.search = number(f, "searchSpeed", kSearch, 0.05f, 20);
            t.range = number(f, "maxFireRange", number(f, "maxRange", 6000, 100, 50000), 100, 50000);
            t.view = radians(number(f, "turretFOV", 45, 5, 360)) * 0.5f, t.sweep = radians(number(f, "searchAngle", 180, 0, 360)) * 0.5f;
            t.yawJoint = f.text("nameRotation"), t.pitchJoint = f.text("namePitch");
            t.fall = f.text("soundDying"), t.notice = f.text("soundTargetAquired"), t.turning = f.text("soundTurnstart");
            readWeapon(*g.assets().decls, f.text("weapon.decl"), t.weapon);
            t.weapon.interval = clampf(t.weapon.interval, 0.05f, 2);
            if (t.weapon.shotSound.empty()) t.weapon.shotSound = kShot;
            if (const Entity* man = w.find(f.text("towerGunner"))) {
                t.dummy = man->id;
                t.man = g.assets().model(man->fields.text("renderModelInfo.model"));
                t.idle = man->fields.text("idleAnimHandle"), t.death = man->fields.text("deathAnimHandle");
                t.seatJoint = man->fields.text("bindInfo.bindToJoint");
                t.seat = man->origin;
            } else {
                t.gunner = 0;
            }
            if (past_.count(t.name)) t.gunner = 0, t.since = 100;
            pose(g, t);
            towers_.push_back(std::move(t));
        }
    }

    void pose(Game& g, Tower& t) {
        const float turned = std::remainder(t.yaw - t.facing, 2 * kPi);
        if (!t.model) {
            // For levels without models.
            t.seat = t.at + Vec3{0, 0, t.height - 80}, t.muzzle = t.seat + Vec3{std::cos(t.yaw) * 60, std::sin(t.yaw) * 60, 45};
            return;
        }
        const Skeleton& s = t.model->model.skeleton;
        Pose p = s.bind;
        const int yaw = s.find(t.yawJoint), pitch = s.find(t.pitchJoint);
        if (pitch >= 0) turnJoints(s, p, {{pitch, 1}}, axisAngle({0, 1, 0}, -t.pitch));
        if (yaw >= 0) turnJoints(s, p, {{yaw, 1}}, axisAngle({0, 0, 1}, turned));
        modelMatrices(s, p, t.joints);
        if (const JointTag* m = t.model->model.def.tag("_info", "muzzle")) t.muzzle = transformPoint(t.place, tagTransform(*m, s, t.joints).translation);
        // He stands where the map has him, against the joint he is bound to.
        if (const Entity* man = g.world().get(t.dummy)) {
            const int j = s.find(t.seatJoint);
            const Vec3 local = transformPoint(Mat4::rotationZ(-t.facing), man->origin - t.at);
            Vec3 pivot;
            if (yaw >= 0) pivot = {t.joints[size_t(yaw)].m[3], t.joints[size_t(yaw)].m[7], 0};
            const Vec3 arm = local - pivot;
            t.seat = transformPoint(t.place, j >= 0 ? pivot + transformPoint(Mat4::rotationZ(turned), arm) : local);
        }
    }

    void command(Game& g, Tower& t, float far) {
        const bool drives = g.driving() && g.car();
        const Vec3 at = drives ? g.car()->vehicle.middle() : g.playerFeet() + (g.playerEye() - g.playerFeet()) * 0.7f;
        const bool ready = g.playerAlive() && g.phase() == Game::Phase::Playing && far < t.range;
        t.woken = std::max(0.0f, t.woken - kDt);
        const Vec3 d = at - t.muzzle;
        const float to = std::atan2(d.y, d.x), off = std::remainder(to - t.yaw, 2 * kPi);
        if ((ticks_ + uint64_t(t.entity)) % 8 == 0) t.sees = ready && g.solids().sees(t.seat + Vec3{0, 0, 70}, at);
        const bool sees = ready && t.sees && (t.phase != Tower::Phase::Look || t.woken > 0 || std::fabs(off) < t.view || far < 900);
        if (!sees && t.phase != Tower::Phase::Fire) {
            t.phase = Tower::Phase::Look;
            // To and fro.
            t.looked += t.search * kDt * dir(t);
            t.yaw = std::remainder(t.yaw + clampf(std::remainder(t.looked - t.yaw, 2 * kPi), -t.turn * kDt, t.turn * kDt), 2 * kPi);
            t.pitch += (-0.08f - t.pitch) * 0.02f;
            return;
        }
        if (t.phase == Tower::Phase::Look) t.phase = Tower::Phase::Notice, t.left = kNotice, g.sound(t.notice, t.muzzle, uint64_t(t.entity)), g.log(t.name + " has seen the player");
        // The man behind it turns it faster than he looks around, but not at once.
        t.yaw = std::remainder(t.yaw + clampf(off, -t.turn * kDt, t.turn * kDt), 2 * kPi), t.looked = t.yaw;
        const float up = std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y));
        t.pitch += clampf(clampf(up, -1.1f, 0.7f) - t.pitch, -t.turn * kDt, t.turn * kDt);
        t.left -= kDt;
        switch (t.phase) {
        case Tower::Phase::Notice:
        case Tower::Phase::Rest:
            if (t.left <= 0 && std::fabs(off) < 0.2f && sees) t.phase = Tower::Phase::Fire, t.left = kFire * g.random(0.7f, 1.3f), t.shot = 0;
            break;
        case Tower::Phase::Fire:
            t.shot -= kDt;
            if (t.shot <= 0) t.shot += t.weapon.interval, fire(g, t, at);
            if (t.left <= 0) t.phase = Tower::Phase::Rest, t.left = kRest * g.random(0.7f, 1.4f);
            break;
        case Tower::Phase::Look: break;
        }
    }
    float dir(Tower& t) const {
        const float from = std::remainder(t.looked - t.facing, 2 * kPi);
        if (from > t.sweep - 0.05f) t.since = -1;
        else if (from < -t.sweep + 0.05f) t.since = 1;
        return t.since < 0 ? -1.0f : 1.0f;
    }
    void fire(Game& g, Tower& t, Vec3 target) {
        const Vec3 way = forwardFromAngles(t.yaw, t.pitch);
        const Vec3 dir = spreadDirection(way, kSpread + t.weapon.spread * 0.3f, g.rng()), end = t.muzzle + dir * t.range * 1.2f;
        TraceHit wall;
        const bool stopped = g.solids().trace(t.muzzle, end, kShotContents, wall);
        Vec3 stop = stopped ? wall.position : end;
        g.sound(t.weapon.shotSound, t.muzzle, uint64_t(t.entity));
        g.flash(t.muzzle, 30);
        const float reach = length(stop - t.muzzle);
        float along = 0;
        if (g.playerOn(t.muzzle, stop, g.driving() ? 58 : 17, &along) && along < reach) {
            stop = t.muzzle + dir * along;
            g.hurtPlayer(t.weapon.damage * (g.driving() ? kOnVehicle : kOnFoot), t.muzzle, t.entity);
        } else if (stopped && length(stop - target) < 2500) {
            g.impact(wall, g.random(0, 1) < 0.6f);
        }
        g.tracer(t.muzzle, stop);
    }

    void hurt(Game& g, Tower& t, float damage, EntityId by) {
        if (t.fallen || !(damage > 0)) return;
        t.woken = 8;
        t.health -= damage;
        const bool own = by == g.world().player();
        if (own) g.markHit(t.health <= 0);
        if (t.health > 0) return;
        t.fallen = true, t.gunner = 0;
        g.log("tower " + t.name + " falls");
        g.sound(t.fall, t.at + Vec3{0, 0, 200}, uint64_t(t.entity));
        for (float z = 40; z < t.height; z += 110) {
            ProjectileDef dust;  // only to be seen and heard
            dust.name = t.name;
            g.explode(dust, t.at + Vec3{g.random(-40, 40), g.random(-40, 40), z}, by);
        }
        World& w = g.world();
        const Entity* e = w.get(t.entity);
        if (!e) return;
        w.activateTargets(*e, w.player());
        w.setHidden(t.entity, true);
        if (t.dummy != kNoEntity) w.setHidden(t.dummy, true);
    }

    std::vector<Tower> towers_;
    std::set<std::string> past_;
    Tower* struck_ = nullptr;
    bool man_ = false, search_ = false;
    uint64_t ticks_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeTowerPart() { return std::make_unique<TowerPart>(); }

}  // namespace rage::game
