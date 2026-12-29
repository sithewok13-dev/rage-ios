// Mounted guns and who fires them.
//
// In the dam a wreck falls into the garage with a gun on it. Something that plays clips (idAnimated_AnimWeb) starts with
// an idVehicleMountedTurret attached; who sits there comes into the level as soon as it moves. When it has come to rest he
// fires long bursts, with rests in between in which he shouts and can be hit, and an idTurretSpawnerControlGroup keeps
// sending him company. Its deathTrigger opens the way on.
//
// What there is to hide behind has places around it (idAICombatHint_SuppressionFirePoint) that lead on to each other. He
// fires at those while the player is out of sight there.
#include "engine/game/play/turret.h"

#include <algorithm>

#include "engine/game/cinematic/actors.h"
#include "engine/game/play/part.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_spawn.h"

namespace rage::game {
namespace {

// Chosen by feel.
constexpr float kSpread = 2.6f, kFirstSpread = 7;    // degrees
constexpr float kFindRange = 3;                      // seconds of a burst until it is as good as it gets
constexpr float kBetweenCompanions = 4;              // seconds
constexpr int kMostCompanions = 24;                  // guess: the levels set no end to them
constexpr float kFollow = 2.4f;                      // of the gun after the player, per second
constexpr float kMostPitch = 0.6f;
constexpr float kPinned = 450;                       // so far from a place whoever went out of sight is behind it
constexpr float kSweep = 9;                          // of the gun along those places, per second
constexpr double kFallen = 12;                       // seconds after which a wreck without a model lies still
constexpr const char* kIdle = "turret/rocket_idle_char";
constexpr const char* kFire = "turret/fire_char";
constexpr const char* kDeath = "turret/rocket_death_char";
constexpr const char* kShouts[] = {"turret/taunt_char", "turret/shoutorders_char", "turret/rage_char"};
constexpr const char* kGunPose = "manned/rocket_idle";
constexpr const char* kPlace = "idAICombatHint_SuppressionFirePoint";
constexpr const char* kShotSound = "weapon/vehicle/mounted_turret/mono_fire_01";

float yawOf(const Mat4& m) { return std::atan2(m.m[1], m.m[0]); }

// The orders themselves do nothing; the part below reads them.
class OrdersLogic : public EntityLogic {};

class TurretPart : public GamePart {
public:
    const char* name() const override { return "turrets"; }
    void classes(World& w) override {
        w.registerClass("idTurretSpawnerControlGroup", [] { return std::make_unique<OrdersLogic>(); });
    }

    void begin(Game& g) override {
        const GameAssets& a = g.assets();
        sources_.model = [&a](const std::string& def) { return a.model(def); };
        sources_.anims = a.anims;
        World& w = g.world();
        for (const Entity& e : w.entities()) {
            if (e.className != "idAnimated_AnimWeb") continue;
            const std::vector<const Field*> items = e.fields.list("startingAttachments");
            for (const Field* item : items) {
                Mount m;
                if (!item->text("entityDef").empty()) m.gun = readMountedGun(*a.decls, item->text("entityDef"));
                if (m.gun.gunner.empty()) continue;
                m.host = e.id, m.tag = item->text("tag");
                m.pose = std::make_unique<CastMember>(e.id, e, *a.decls, sources_);
                m.model = a.model(m.gun.model);
                if (const auto it = a.props.find(lowerName(m.gun.shield)); it != a.props.end()) m.shield = it->second;
                if (m.model && a.anims) m.still = a.anims(m.model->model.def, kGunPose, 0);
                readWeapon(*a.decls, m.gun.weapon, m.weapon);
                m.weapon.hitscan = true, m.weapon.automatic = true, m.weapon.animPrefix = "rifle";
                m.weapon.interval = clampf(m.weapon.interval, 0.05f, 1);
                if (m.weapon.shotSound.empty()) m.weapon.shotSound = kShotSound;
                m.weapon.lastShotSound.clear();
                mounts_.push_back(std::move(m));
            }
        }
        if (mounts_.empty()) return;
        for (const Entity& e : w.entities())
            if (e.className == "idTurretSpawnerControlGroup") orders_.push_back({e.id, readOrders(e.fields)});
        for (const Entity& e : w.entities())
            if (e.className == kPlace) places_.push_back({e.id, e.origin, clampf(float(e.fields.number("sprayTime", 100)) / 1000, 0.05f, 5)});
        for (size_t i = 0; i < mounts_.size() && i < saved_.size(); ++i) {
            const Saved& s = saved_[i];
            const Entity* e = w.find(s.gunner);
            mounts_[i].gunner = e ? e->id : kNoEntity;
            mounts_[i].fights = s.fights, mounts_[i].over = s.over;
        }
        // Where they are now, for those who came back.
        for (Mount& m : mounts_) place(g, m), man(g, m);
    }

    void step(Game& g, const GameInput&) override {
        for (Mount& m : mounts_) {
            place(g, m);
            bring(g, m);
            command(g, m);
            man(g, m);
        }
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        for (Mount& m : mounts_) {
            const Entity* host = g.world().get(m.host);
            if (!host || !host->present() || !m.model || m.model->mesh == kNone || m.joints.empty()) continue;
            std::vector<JointMatrix> palette;
            skinningPalette(m.model->model.skeleton, m.joints, palette);
            frame.pose(frame.add(m.model->mesh, m.at), palette.data(), palette.size());
            if (m.shield != kNone)
                if (const JointTag* t = m.model->model.def.tag(m.gun.shield, m.gun.shieldTag))
                    frame.add(m.shield, m.at * toMat4(toMatrix(tagTransform(*t, m.model->model.skeleton, m.joints))));
        }
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        uint32_t n = uint32_t(io.reading() ? 0 : mounts_.size());
        io.io(n);
        if (n > 16) return io.fail();
        if (io.reading()) saved_.assign(n, {});
        for (uint32_t i = 0; i < n; ++i) {
            Saved s;
            if (!io.reading()) {
                s.gunner = nameOf_.count(mounts_[i].gunner) ? nameOf_[mounts_[i].gunner] : "";
                s.fights = mounts_[i].fights, s.over = mounts_[i].over;
            }
            io.io(s.gunner), io.io(s.fights), io.io(s.over);
            if (io.reading()) saved_[i] = s;
        }
        if (io.failed()) saved_.clear();
    }

private:
    struct Mount {
        MountedGun gun;
        WeaponDef weapon;
        EntityId host = kNoEntity, gunner = kNoEntity;
        std::string tag;
        std::unique_ptr<CastMember> pose;  // of what it is on. The one that draws that is another
        const CharacterModel* model = nullptr;
        std::shared_ptr<const AnimClip> still;
        uint32_t shield = kNone;
        Mat4 at;                  // of the gun
        std::vector<JointMatrix> joints;
        float yaw = 0, pitch = 0;  // of the barrels against the gun
        bool fights = false, over = false;
        // The burst.
        bool firing = false, shouted = false;
        float phase = 2, fired = 0, shot = 0, company = 1;
        int barrel = 0;
        // Where the player was last in sight, and which of the places it fires at instead of him.
        bool known = false;
        Vec3 last;
        int place = -1;
        float stays = 0;
    };
    struct Place {
        EntityId entity;
        Vec3 at;
        float seconds;
    };
    struct Orders {
        EntityId entity;
        GunnerOrders orders;
    };
    struct Saved {
        std::string gunner;
        bool fights = false, over = false;
    };

    // Follows what the gun is on, and poses it.
    void place(Game& g, Mount& m) {
        World& w = g.world();
        const Entity* host = w.get(m.host);
        if (!host || !host->active) return;
        m.pose->follow(w, *g.assets().decls, sources_);
        m.pose->pose(w, 0);
        if (!m.pose->tag(*host, m.tag, m.at)) m.at = Mat4::translation(host->origin + Vec3{0, 0, 60}) * Mat4::rotationZ(std::atan2(host->axis.x.y, host->axis.x.x));
        if (!m.model) return;
        const Skeleton& skeleton = m.model->model.skeleton;
        Pose p = skeleton.bind;
        if (m.still) m.still->sample(0, skeleton, p);
        const int yaw = skeleton.find(m.gun.yawJoint), pitch = skeleton.find(m.gun.pitchJoint);
        // The barrels first: the turn of the gun carries them along.
        if (pitch >= 0) turnJoints(skeleton, p, {{pitch, 1}}, axisAngle({0, 1, 0}, -m.pitch));
        if (yaw >= 0) turnJoints(skeleton, p, {{yaw, 1}}, axisAngle({0, 0, 1}, m.yaw));
        modelMatrices(skeleton, p, m.joints);
    }
    Mat4 tagOf(const Mount& m, const char* name, Vec3 otherwise) const {
        if (m.model && !m.joints.empty())
            if (const JointTag* t = m.model->model.def.tag("_info", name)) return m.at * toMat4(toMatrix(tagTransform(*t, m.model->model.skeleton, m.joints)));
        return m.at * Mat4::rotationZ(m.yaw) * Mat4::translation(otherwise);
    }

    // The gunner, once the thing has begun to move.
    void bring(Game& g, Mount& m) {
        World& w = g.world();
        Entity* host = w.get(m.host);
        const PosedLogic* posed = posedOf(host);
        if (!posed || !host->present() || m.over) return;
        const std::string first = lowerName(host->fields.text("animWebParms.initialWebNode"));
        const bool moved = posed->to != first && !(posed->to.empty());
        if (!moved) return;
        if (m.gunner == kNoEntity) {
            Field over;
            over.block = true;
            const GunnerOrders* o = ordersFor();
            const auto put = [](Field& block, const char* key, std::string value) {
                Field& f = block.children.emplace_back();
                f.key = key, f.value = std::move(value);
            };
            put(over, "health", std::to_string(o ? o->health : 100)), put(over, "maxHealth", std::to_string(o ? o->health : 100));
            Field ai, death;
            ai.key = "aiEditable", death.key = "death", ai.block = death.block = true;
            put(death, "trigger", o ? o->deathTrigger : "");
            ai.children.push_back(death), over.children.push_back(ai);
            const Mat4 seat = tagOf(m, "npc_seat_weapon", {});
            m.gunner = w.spawn(m.gun.gunner, transformPoint(seat, {}), Axis(), {}, over);
            if (m.gunner == kNoEntity) return m.over = true, void();
            nameOf_[m.gunner] = w.get(m.gunner)->name;
        }
        if (!m.fights && (posed->over || posed->seconds(w) > kFallen)) {
            m.fights = true;
            // Orders that are not for a gunner bring somebody once.
            for (const Orders& o : orders_)
                if (o.orders.health <= 0)
                    if (const Entity* e = w.get(o.entity); e && e->active) w.activateTargets(*e, w.player());
        }
    }
    const GunnerOrders* ordersFor() const {
        for (const Orders& o : orders_)
            if (o.orders.health > 0) return &o.orders;
        return nullptr;
    }

    // What he does, and his company.
    void command(Game& g, Mount& m) {
        constexpr float dt = 1.0f / kTicksPerSecond;
        Bandit* who = g.banditAt(m.gunner);
        const Entity* e = g.world().get(m.gunner);
        if (!m.fights || m.over || !e) return;
        static const GunnerOrders usual;
        const GunnerOrders& o = ordersFor() ? *ordersFor() : usual;
        if (e->actor && !e->actor->dead && !who) return;  // he has only just come
        if (!who || !e->actor || e->actor->dead) {
            if (m.firing) g.sound(o.endSound, e->origin, uint64_t(m.gunner), "motor");
            m.firing = false, m.over = true;
            return;
        }
        const Vec3 eye = who->chest();
        const Vec3 target = g.playerFeet() + (g.playerEye() - g.playerFeet()) * 0.7f;
        const bool ready = g.playerAlive() && g.phase() == Game::Phase::Playing && length(target - eye) < m.weapon.range;
        const bool sees = ready && (g.solids().sees(eye, g.playerEye()) || g.solids().sees(eye, target));
        who->attend(g, ready && (sees || m.firing || (who->fighting() && m.phase > 0)));
        if (sees) point(m, eye, target, kFollow * dt);
        if (sees || !ready) m.known = sees, m.last = target, m.place = -1;
        else if (m.known) pin(g, m, eye, dt);
        m.phase -= dt;
        if (m.firing) {
            m.fired += dt;
            who->perform(g, kFire, true);
            m.shot -= dt;
            const Vec3 aim = m.place >= 0 ? places_[size_t(m.place)].at : ready ? target : g.playerFeet();
            if (m.shot <= 0) {
                m.shot += m.weapon.interval;
                m.barrel ^= 1;
                const Vec3 from = transformPoint(tagOf(m, m.barrel ? "muzzle1" : "muzzle2", {50, m.barrel ? 8.0f : -8.0f, 30}), {});
                // It fires where it points, not where he looks.
                const float yaw = yawOf(m.at) + m.yaw, off = std::fabs(std::remainder(std::atan2(aim.y - from.y, aim.x - from.x) - yaw, 2 * kPi));
                const float far = length(aim - from);
                const Vec3 at = off < 0.35f ? Vec3{from.x + std::cos(yaw) * far, from.y + std::sin(yaw) * far, aim.z} : from + forwardFromAngles(yaw, m.pitch) * far;
                who->fireFrom(g, from, at, kSpread + (kFirstSpread - kSpread) * std::max(0.0f, 1 - m.fired / kFindRange));
            }
            if (m.phase <= 0) {
                m.firing = false, m.shouted = false;
                m.phase = std::max(1.5f, g.random(o.everyMin, o.everyMax) - m.fired);
                g.sound(o.endSound, eye, uint64_t(m.gunner), "motor");
                who->perform(g, kIdle, true);
            }
        } else {
            if (!m.shouted && m.phase > 2.5f) {
                m.shouted = true;
                who->perform(g, kShouts[g.rng()() % std::size(kShouts)], false);
            } else if (who->performed() || !m.shouted) {
                who->perform(g, kIdle, true, 0.3f);
            }
            if (m.phase <= 0 && (sees || m.place >= 0)) {
                m.firing = true, m.fired = 0, m.shot = 0.4f;
                m.phase = g.random(o.fireMin, o.fireMax);
                g.sound(o.startSound, eye, uint64_t(m.gunner), "motor");
            }
        }
        if ((m.company -= dt) > 0) return;
        m.company = 0.5f;
        for (const Orders& each : orders_) {
            const Entity* group = g.world().get(each.entity);
            if (each.orders.health <= 0 || !group || !group->active) continue;
            int alive = 0, all = 0;
            for (const std::string& t : group->targets)
                if (const Entity* spawner = g.world().find(t)) {
                    const Entity* last = g.world().get(lastSpawned(g.world(), spawner->id));
                    alive += last && last->actor && !last->actor->dead;
                    all += spawnedBy(g.world(), spawner->id);
                }
            if (alive >= each.orders.companions || all >= kMostCompanions || group->targets.empty()) continue;
            const std::string next = group->targets[g.rng()() % group->targets.size()];
            g.world().activateByName(next, g.world().player());
            m.company = kBetweenCompanions;
        }
    }

    void point(Mount& m, Vec3 eye, Vec3 at, float rate) const {
        const Vec3 d = at - eye;
        const float k = 1 - std::exp(-rate);
        m.yaw = std::remainder(m.yaw + std::remainder(std::atan2(d.y, d.x) - yawOf(m.at) - m.yaw, 2 * kPi) * k, 2 * kPi);
        m.pitch += (clampf(std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)), -kMostPitch, kMostPitch) - m.pitch) * k;
    }
    // Along the places around where the player went out of sight.
    void pin(Game& g, Mount& m, Vec3 eye, float dt) {
        World& w = g.world();
        const auto there = [&](size_t i) { const Entity* e = w.get(places_[i].entity); return e && e->active; };
        if (m.place < 0) {
            float best = kPinned;
            for (size_t i = 0; i < places_.size(); ++i)
                if (const float d = length(places_[i].at - m.last); d < best && there(i)) best = d, m.place = int(i);
            if (m.place < 0) return;
            m.stays = places_[size_t(m.place)].seconds;
        } else if (m.firing && (m.stays -= dt) <= 0) {
            std::vector<int> next;
            if (const Entity* e = w.get(places_[size_t(m.place)].entity))
                for (const std::string& t : e->targets)
                    for (size_t i = 0; i < places_.size(); ++i)
                        if (const Entity* o = w.get(places_[i].entity); o && lowerName(o->name) == lowerName(t) && there(i)) next.push_back(int(i));
            if (!next.empty()) m.place = next[g.rng()() % next.size()];
            m.stays = places_[size_t(m.place)].seconds;
        }
        point(m, eye, places_[size_t(m.place)].at, kSweep * dt);
    }

    // Keeps him in his seat.
    void man(Game& g, Mount& m) {
        Bandit* who = g.banditAt(m.gunner);
        if (!who) return;
        const Mat4 seat = tagOf(m, "npc_seat_weapon", {});
        if (who->weapon().name != m.weapon.name || who->weapon().animPrefix != m.weapon.animPrefix) who->arm(m.weapon, kDeath), nameOf_[m.gunner] = g.world().get(m.gunner)->name;
        who->sit(g, transformPoint(seat, {}), yawOf(seat));
        if (m.fights) return;
        who->perform(g, kIdle, true);
        // Nobody gets him before he has arrived.
        if (Entity* e = g.world().get(m.gunner); e->actor && !e->actor->dead) e->actor->health = e->actor->maxHealth;
    }

    CastMember::Sources sources_;
    std::vector<Mount> mounts_;
    std::vector<Orders> orders_;
    std::vector<Place> places_;
    std::vector<Saved> saved_;
    std::map<EntityId, std::string> nameOf_;
};

}  // namespace

MountedGun readMountedGun(DeclLibrary& decls, const std::string& name) {
    MountedGun g;
    const Field* def = decls.entityDef(name);
    if (!def || def->text("class") != "idVehicleMountedTurret") return g;
    g.model = def->text("edit.renderModelInfo.model");
    g.gunner = def->text("edit.gunnerDef");
    if (const Field* who = g.gunner.empty() ? nullptr : decls.entityDef(g.gunner)) g.gunnerModel = who->text("edit.renderModelInfo.model");
    else g.gunner.clear();
    g.shield = def->text("edit.shieldModels.shieldModels[0]");
    g.shieldTag = def->text("edit.shieldModelTags.shieldModelTags[0]");
    g.yawJoint = def->text("edit.yawJointName"), g.pitchJoint = def->text("edit.pitchJointName");
    g.weapon = def->text("edit.weaponDecl");
    return g;
}

std::vector<std::string> mountedGuns(const Field& fields) {
    std::vector<std::string> out;
    for (const Field* a : fields.list("startingAttachments"))
        if (std::string def = a->text("entityDef"); !def.empty()) out.push_back(std::move(def));
    return out;
}

GunnerOrders readOrders(const Field& f) {
    GunnerOrders o;
    // Some levels have rubbish where nobody filled anything in.
    const auto span = [&](const char* least, const char* most, float& a, float& b) {
        const double x = f.number(least, a), y = f.number(most, b);
        if (x >= 0.05 && y >= x && y <= 120) a = float(x), b = float(y);
    };
    o.health = clampf(float(f.number("gunnerStartingHitPoints")), 0, 5000);
    span("minTriggerDownDuration", "maxTriggerDownDuration", o.fireMin, o.fireMax);
    span("minFireInterval", "maxFireInterval", o.everyMin, o.everyMax);
    const double n = f.number("maxLivingMinions");
    o.companions = n >= 1 && n <= 8 ? int(n) : 0;
    o.startSound = f.text("startTurretSound"), o.endSound = f.text("endTurretSound"), o.deathTrigger = f.text("deathTrigger");
    return o;
}

std::unique_ptr<GamePart> makeTurretPart() { return std::make_unique<TurretPart>(); }

}  // namespace rage::game
