// Small things that the makers of a level stage: shots without a shooter (idTarget_DummyFire, idTrigger_DummyFire), a
// level that comes up out of the black slowly (idInfoLevelFadeIn), and settlers for whom the player turns his head
// (idInteractionCamera).
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/game/story/people.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr const char* kFires = "staged shots";

struct FireTargetLogic : EntityLogic {
    void activate(World& world, Entity& self, EntityId by) override { world.emit(Event::Type::Signal, self.id, by, kFires); }
};
struct FireTriggerLogic : TriggerLogic {
    void go(World& world, Entity& self, EntityId by) override { world.emit(Event::Type::Signal, self.id, by, kFires); }
};

// Guesses: that a shot goes from the first target to the second, or to the thing itself without one, as the places of
// all three suggest; and that it harms nobody, for no harm is stated.
class StagedPart : public GamePart {
    struct Shots {
        WeaponDef gun;
        ProjectileDef missile;
        bool flies = false;
        Vec3 from, to;
        int left = 0;
        float wait = 0;
    };
    struct Camera {
        EntityId settler = kNoEntity, at = kNoEntity;
        Vec3 place;           // of `at`, if that is nobody who has a head
        float turning = 0;    // seconds left
        bool talked = false;
    };
    static constexpr float kFar = 2000, kSeen = 4000, kNear = 450;  // Kvasir is spoken to across his railing
    static constexpr float kTurns = 0.8f, kEases = 7, kFastest = 2.5f;  // seconds, per second, radians per second

    const char* name() const override { return "staged"; }

    void classes(World& w) override {
        w.registerClass("idTarget_DummyFire", [] { return std::make_unique<FireTargetLogic>(); });
        w.registerClass("idTrigger_DummyFire", [] { return std::make_unique<FireTriggerLogic>(); });
    }

    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) {
            if (e.className == "idInfoLevelFadeIn" && e.present()) g.comesUp(clampf(float(e.fields.number("fadeInMS")) / 1000, 0, 5));
            look(g, e);
        }
    }

    void look(Game& g, const Entity& e) {
        if (std::any_of(cameras_.begin(), cameras_.end(), [&](const Camera& c) { return c.settler == e.id; })) return;
        for (const std::string& name : e.fields.names("aiEditable.interactions.interactionCameras")) {
            const Entity* const camera = g.world().find(name);
            const Entity* const at = !camera || camera->className != "idInteractionCamera" || camera->targets.empty() ? nullptr : g.world().find(camera->targets[0]);
            if (at) cameras_.push_back({e.id, at->id, at->origin, 0, false});
        }
    }

    void event(Game& g, const Event& e) override {
        // Some settlers come with a layer.
        if (const Entity* const fresh = e.type == Event::Type::Spawned ? g.world().get(e.entity) : nullptr) look(g, *fresh);
        // A script switches one on: for whoever is near it is as if he began to speak.
        if (const Entity* const camera = e.type == Event::Type::Signal && e.text == "interaction camera" ? g.world().get(e.entity) : nullptr) {
            const Entity* const at = g.world().get(e.other);
            if (!at || lengthSq(at->origin - g.playerFeet()) > kNear * kNear || g.senses().shaking() < 1) return;
            const auto same = std::find_if(cameras_.begin(), cameras_.end(), [&](const Camera& c) { return c.settler == camera->id; });
            Camera& c = same != cameras_.end() ? *same : (cameras_.push_back({camera->id, at->id, at->origin, 0, false}), cameras_.back());
            c.turning = kTurns;
            return;
        }
        const Entity* const self = e.type == Event::Type::Signal && e.text == kFires ? g.world().get(e.entity) : nullptr;
        if (!self) return;
        std::vector<Vec3> at;
        for (const std::string& t : self->targets)
            if (const Entity* const there = g.world().find(t)) at.push_back(there->origin);
        Shots s;
        if (at.empty() || !readWeapon(*g.assets().decls, self->fields.text("weaponDecl"), s.gun)) return;
        s.from = at[0], s.to = at.size() > 1 ? at[1] : self->origin;
        s.left = int(clampf(float(self->fields.number("numShots", 1)), 0, 30));
        s.flies = !s.gun.hitscan && readProjectile(*g.assets().decls, s.gun.projectile, s.missile);
        s.missile.damage = s.missile.blast = 0, s.missile.children = 0, s.missile.shock = {0, 0};
        if (lengthSq(s.to - s.from) > 1 && lengthSq(s.from - g.playerEye()) < kSeen * kSeen) shots_.push_back(std::move(s));
    }

    void step(Game& g, const GameInput&) override {
        for (Shots& s : shots_)
            if (s.left > 0 && (s.wait -= 1.0f / kTicksPerSecond) <= 0) fire(g, s);
        shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [](const Shots& s) { return s.left <= 0; }), shots_.end());
    }

    void fire(Game& g, Shots& s) {
        --s.left, s.wait += clampf(s.gun.interval, 0.05f, 3);
        const Vec3 way = normalize(s.to - s.from);
        if (!s.gun.shotSound.empty()) g.sound(s.gun.shotSound, s.from);
        if (s.flies) {
            const float speed = std::max(s.missile.speed, 100.0f);
            g.launch(s.missile, kNoEntity, s.from, lobVelocity(s.from, s.to, s.missile.gravity, length(s.to - s.from) / speed));
            return;
        }
        g.flash(s.from, 20, way);
        TraceHit wall;
        const bool stopped = g.solids().trace(s.from, s.from + way * kFar, kShotContents, wall);
        g.tracer(s.from, stopped ? wall.position : s.from + way * kFar);
        if (stopped) g.impact(wall, false, true, s.gun.impactTable);
    }

    // Once when he begins to speak. Whoever looks elsewhere himself or walks on is let be, and so are those who want no such movement.
    bool steer(Game& g, GameInput& in) override {
        for (Camera& c : cameras_) {
            const Person* const who = g.people() ? g.people()->find(c.settler) : nullptr;
            const bool talks = who && (who->talking() || g.people()->offer()) && lengthSq(who->feet() - g.playerFeet()) < kNear * kNear;
            if (talks && !c.talked && g.senses().shaking() >= 1) c.turning = kTurns;
            c.talked = talks;
            if (c.turning <= 0) continue;
            c.turning -= 1.0f / kTicksPerSecond;
            if (in.yaw != 0 || in.pitch != 0 || in.forward != 0 || in.right != 0 || in.fire || in.aim) {
                c.turning = 0;
                continue;
            }
            const Person* const face = g.people() ? g.people()->find(c.at) : nullptr;
            const Vec3 d = (face ? face->head() : c.place) - g.playerEye();
            if (d.x * d.x + d.y * d.y < 1) continue;
            const float most = kFastest / kTicksPerSecond, ease = kEases / kTicksPerSecond;
            in.yaw = clampf(std::remainder(std::atan2(d.y, d.x) - g.yaw(), 2 * kPi) * ease, -most, most);
            in.pitch = clampf((std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) - g.pitch()) * ease, -most, most);
        }
        return false;
    }

    std::vector<Shots> shots_;
    std::vector<Camera> cameras_;
};

}  // namespace

std::unique_ptr<GamePart> makeStagedPart() { return std::make_unique<StagedPart>(); }

}  // namespace rage::game
