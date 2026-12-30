// Things that break into pieces, and bodies that come apart: by explosions as a whole, by heavy hits a head or an arm. Which hits do it, and what is left,
// is for the gore, breakable and damage decls to say. All of it is only to be seen and heard.
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/game/play/tumble.h"

namespace rage::game {
namespace {

constexpr size_t kMost = 90;                    // pieces at a time
constexpr float kLies = 14, kShrinks = 1;       // seconds (the data have them move for 7 at most)
constexpr float kSeenWithin = 3000;
// An explosion far away kills in one piece. How far is a guess: this is the damage that it still has to do.
constexpr float kTearsFrom = 45;
constexpr float kTrailEvery = 14, kTrailFrom = 90;  // units; units per second
constexpr float kHard = 3000;                   // impulses from here on: walls and roofs, against a gas tank's 800
constexpr float kFireEvery = 30;                // of burning pieces, at least: more would crowd out everything else
constexpr uint32_t kAll = 1u << 31;

constexpr const char *kBurst = "gore/body_explode", *kHeadShot = "gore/headshot01", *kSpray = "gore/neck_spray", *kTrickle = "gore/neck_spray_trickle", *kTrail = "gore/gib_trail",
                     *kSplash = "gore/gib_splash";

// From the way the pieces look to the way a body does: along x.
const Mat4 kTurned = Mat4::rotationZ(kPi / 2);

struct Loose : Tumbling {
    uint32_t mesh = kNone;
    float age = 0, trail = 0, lasts = kLies;
    const GoreDef::Piece* piece = nullptr;
    bool landed = false;
};

struct Wound {
    EntityId id;
    int holder;        // the joint
    uint32_t stub;     // mesh or kNone
    Mat4 place;        // in the bind pose
    float age = 0;
    int sprayed = 3;   // how much of the spray is over
};

Vec3 apply(const Mat4& m, Vec3 v, float w) {
    return {m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12] * w, m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13] * w, m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14] * w};
}

class GorePart : public GamePart {
    const char* name() const override { return "gore"; }

    // As it was when the game was saved, without the pieces that lay about.
    void begin(Game& g) override {
        for (const auto& [id, lost] : lost_) {
            Bandit* b = g.banditAt(id);
            const GoreDef* def = b && b->dead() ? defOf(g, *b) : nullptr;
            if (!def) continue;
            if (lost & kAll) b->blownUp = true;
            for (size_t i = 0; i < def->limbs.size(); ++i)
                if (lost >> i & 1) cut(g, *b, def->limbs[i], false);
        }
    }

    bool slain(Game& g, Bandit& who, const HitBox* where, float damage, Vec3 at, Vec3 direction, uint32_t kinds) override {
        const GoreDef* def = defOf(g, who);
        if (!def || !who.model()) return false;
        if ((kinds & kHarmGibs) && damage >= kTearsFrom && !def->body.empty()) {
            lost_[who.entity()] |= kAll;
            who.blownUp = true;
            g.sound(def->bodySound, who.chest());
            g.particle(kBurst, who.chest(), {0, 0, 1});
            const Skeleton& bones = who.model()->model.skeleton;
            std::vector<JointMatrix> rest;
            modelMatrices(bones, bones.bind, rest);
            for (const GoreDef::Piece& p : def->body) {
                // Each piece is where the nearest joint has taken that part of the body.
                const Mat4 place = kTurned * p.place;
                const Vec3 in = apply(place, {}, 1);
                int nearest = -1;
                float best = 1e9f;
                for (size_t i = 0; i < rest.size(); ++i)
                    if (const float d = lengthSq(transformPoint(rest[i], {}) - in); d < best) best = d, nearest = int(i);
                if (Mat4 bone; who.bone(nearest, 1, bone)) {
                    const Mat4 now = bone * place;
                    const Vec3 out = normalize(apply(now, {}, 1) - who.chest(), {0, 0, 1});
                    throwOne(g, p, now, who.velocity() * 0.5f + direction * g.looks(80, 330) + out * g.looks(60, 220) + Vec3{0, 0, g.looks(60, 260)}, 14);
                }
            }
            g.log("torn to pieces: " + g.world().get(who.entity())->name);
            return true;
        }
        const Entity* e = g.world().get(who.entity());
        if (!where || !e || !e->fields.boolean("aiEditable.death.hasDismemberment", true)) return false;
        std::vector<size_t> may;
        for (size_t i = 0; i < def->limbs.size(); ++i) {
            const GoreDef::Limb& l = def->limbs[i];
            const bool by = ((kinds & kHarmDismembers) && l.dismembers) || ((kinds & kHarmBeheads) && l.beheads);
            if (by && damage >= l.needs && who.model()->model.skeleton.find(l.joint) >= 0 && std::find(l.groups.begin(), l.groups.end(), where->damageGroup) != l.groups.end()) may.push_back(i);
        }
        if (may.empty()) return false;
        const size_t i = may[std::min(may.size() - 1, size_t(g.random(0, float(may.size()))))];
        const GoreDef::Limb& l = def->limbs[i];
        if (g.random(0, 1) >= l.chance) return false;
        lost_[who.entity()] |= 1u << i;
        const int joint = who.model()->model.skeleton.find(l.joint);
        if (Mat4 bone; who.bone(joint, 1, bone))
            for (const GoreDef::Piece& p : l.pieces) {
                const Mat4 now = bone * (l.whole ? Mat4::translation(restOf(who, joint)) * kTurned : kTurned * p.place);
                const Vec3 toss = l.whole ? direction * g.looks(40, 110) + Vec3{g.looks(-40, 40), g.looks(-40, 40), g.looks(170, 260)}
                                          : direction * g.looks(60, 260) + Vec3{g.looks(-110, 110), g.looks(-110, 110), g.looks(30, 220)};
                throwOne(g, p, now, who.velocity() * 0.5f + toss, l.whole ? 9 : 14);
            }
        g.sound(l.sound, at);
        cut(g, who, l, true);
        g.log("lost " + l.joint + ": " + e->name);
        return true;
    }

    // How fast the pieces are is a guess: the decls give an impulse, but no weights.
    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal || e.text != "break") return;
        const Entity* self = g.world().get(e.entity);
        if (const std::string dust = self ? lowerName(self->fields.text("effectsDef.lootParticle")) : std::string(); !dust.empty()) g.particle(dust.c_str(), self->origin, {0, 0, 1});
        const auto def = self ? g.assets().breakables.find(breaksInto(self->fields)) : g.assets().breakables.end();
        if (def == g.assets().breakables.end()) return;
        const BreakDef& into = def->second;
        const Vec3 o = self->origin;
        const Axis& a = self->axis;
        const Mat4 place{{a.x.x, a.x.y, a.x.z, 0, a.y.x, a.y.y, a.y.z, 0, a.z.x, a.z.y, a.z.z, 0, o.x, o.y, o.z, 1}};
        const float force = into.push >= kHard || !self->fields.text("explodeDamage").empty() ? 1 : 0.4f, spin = clampf(4 + 0.08f * into.turns, 4, 20);
        const bool aside = lengthSq(into.from) > 1;
        const Vec3 from = apply(place, into.from, 1), way = normalize(o - from, {0, 0, 1});
        for (const GoreDef::Piece& p : into.pieces) {
            const Mat4 now = place * p.place;
            const Vec3 out = normalize(apply(now, {}, 1) - from + Vec3{g.looks(-6, 6), g.looks(-6, 6), 0}, {0, 0, 1});
            throwOne(g, p, now, aside ? (out + way) * g.looks(80, 230) + Vec3{0, 0, g.looks(0, 120)} : (out * g.looks(110, 280) + Vec3{0, 0, g.looks(140, 340)}) * force, spin);
            if (loose_.empty() || loose_.back().piece != &p) continue;
            Loose& l = loose_.back();
            l.radius = 0.5f, l.half = p.half, l.gravity = into.gravity, l.bounce = into.bounce, l.lasts = std::max(into.seconds, 4.0f) + kShrinks;
        }
    }

    void step(Game& g, const GameInput&) override {
        constexpr float dt = 1.0f / kTicksPerSecond;
        for (Loose& l : loose_) {
            l.age += dt;
            TraceHit hit;
            if (l.step(g.solids(), dt, hit) && !std::exchange(l.landed, true)) {
                if (l.piece && !l.piece->stain.empty()) g.stain(l.piece->stain, hit, g.looks(l.piece->stainMin, l.piece->stainMax));
                if (l.piece && l.piece->trails) g.particle(kSplash, hit.position + hit.normal, hit.normal);
            }
            if (l.piece && !l.piece->trail.empty()) {
                if (l.rests || l.age > l.piece->trailFor) continue;
                const float fast = length(l.speed);
                if (l.trail += fast * dt; fast >= l.piece->trailFrom && l.trail > std::max(l.piece->trailEvery, kFireEvery)) l.trail = 0, g.particle(l.piece->trail.c_str(), l.at, {0, 0, 1});
                continue;
            }
            if (l.rests || l.landed || !l.piece || !l.piece->trails) continue;
            if (const float fast = length(l.speed); fast > kTrailFrom && (l.trail += fast * dt) > kTrailEvery) l.trail = 0, g.particle(kTrail, l.at, normalize(-l.speed));
        }
        loose_.erase(std::remove_if(loose_.begin(), loose_.end(), [](const Loose& l) { return l.age > l.lasts || (!l.rests && l.age > 7); }), loose_.end());
        for (Wound& w : wounds_) {
            // Out of the neck, for as long as the heart does not know better.
            static constexpr float kWhen[] = {0, 0.1f, 1};
            static constexpr const char* kWhat[] = {kHeadShot, kSpray, kTrickle};
            if (w.sprayed > 2) continue;
            w.age += dt;
            Bandit* b = w.age >= kWhen[w.sprayed] ? g.banditAt(w.id) : nullptr;
            Mat4 bone;
            if (!b || !b->bone(w.holder, 1, bone)) continue;
            const Mat4 now = bone * w.place;
            g.particle(kWhat[w.sprayed++], apply(now, {}, 1), normalize(apply(now, {0, 0, 1}, 0), {0, 0, 1}));
        }
        wounds_.erase(std::remove_if(wounds_.begin(), wounds_.end(), [&](const Wound& w) { return !g.banditAt(w.id); }), wounds_.end());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Vec3 eye = g.picture().eye;
        for (const Loose& l : loose_)
            if (lengthSq(l.at - eye) < kSeenWithin * kSeenWithin) frame.add(l.mesh, l.place(ahead, clampf((l.lasts - l.age) / kShrinks, 0, 1)));
        for (const Wound& w : wounds_) {
            Bandit* b = w.stub == kNone ? nullptr : g.banditAt(w.id);
            const Entity* e = b ? g.world().get(w.id) : nullptr;
            Mat4 bone;
            if (!e || !e->present() || b->gone() || b->blownUp || lengthSq(b->feet() - eye) > kSeenWithin * kSeenWithin || !b->bone(w.holder, ahead, bone)) continue;
            frame.add(w.stub, bone * w.place);
        }
    }

    void state(StateIo& io) override {
        std::vector<std::pair<EntityId, uint32_t>> all(lost_.begin(), lost_.end());
        all.resize(io.count(all.size(), sizeof(EntityId) + sizeof(uint32_t)));
        for (auto& [id, lost] : all) io.io(id), io.io(lost);
        if (io.reading()) lost_ = io.failed() ? std::map<EntityId, uint32_t>() : std::map<EntityId, uint32_t>(all.begin(), all.end());
    }

    static const GoreDef* defOf(Game& g, const Bandit& b) {
        const Entity* e = g.world().get(b.entity());
        const auto it = e ? g.assets().gore.find(lowerName(e->fields.text("aiEditable.death.goreDef"))) : g.assets().gore.end();
        return it == g.assets().gore.end() ? nullptr : &it->second;
    }

    static Vec3 restOf(const Bandit& b, int joint) {
        std::vector<JointMatrix> rest;
        const Skeleton& bones = b.model()->model.skeleton;
        modelMatrices(bones, bones.bind, rest);
        return transformPoint(rest[size_t(joint)], {});
    }

    static uint32_t meshOf(Game& g, const std::string& model) {
        const auto it = g.assets().props.find(model);
        return it == g.assets().props.end() ? kNone : it->second;
    }

    void cut(Game& g, Bandit& b, const GoreDef::Limb& l, bool fresh) {
        const Skeleton* bones = b.model() ? &b.model()->model.skeleton : nullptr;
        const int joint = bones ? bones->find(l.joint) : -1;
        if (joint < 0) return;
        b.sever(joint);
        const int holder = bones->find(l.holder);
        if (holder >= 0) wounds_.push_back({b.entity(), holder, l.stub.empty() ? kNone : meshOf(g, l.stub), Mat4::translation(restOf(b, holder)) * kTurned, 0, fresh && l.sprays ? 0 : 3});
    }

    void throwOne(Game& g, const GoreDef::Piece& p, const Mat4& from, Vec3 speed, float spin) {
        const uint32_t mesh = meshOf(g, p.model);
        if (mesh == kNone) return;
        if (loose_.size() >= kMost) loose_.pop_front();
        Loose l;
        l.mesh = mesh, l.piece = &p;
        l.at = l.before = apply(from, {}, 1), l.speed = speed;
        l.axis = {normalize(apply(from, {1, 0, 0}, 0), {1, 0, 0}), normalize(apply(from, {0, 1, 0}, 0), {0, 1, 0}), normalize(apply(from, {0, 0, 1}, 0), {0, 0, 1})};
        l.spin = {g.looks(-spin, spin), g.looks(-spin, spin), g.looks(-spin, spin)};
        l.radius = 2.5f, l.bounce = 0.3f, l.slides = 0.6f;
        loose_.push_back(l);
    }

    std::map<EntityId, uint32_t> lost_;  // limbs of the def, one bit each, or kAll
    std::deque<Loose> loose_;
    std::vector<Wound> wounds_;
};

}  // namespace

std::unique_ptr<GamePart> makeGorePart() { return std::make_unique<GorePart>(); }

}  // namespace rage::game
