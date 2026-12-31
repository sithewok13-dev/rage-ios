// The fight against the giant.
//
// How its animations follow upon each other says what it does. From afar it tears a piece out of the wall and throws it,
// and as it lifts that, its heart lies open. Hurt there it drops the rock and comes in: a heavy blow at one of six
// places in the room, then a few quicker ones, and then it has to get its breath back, with its brain in the open. After
// that it steps back again. Before each blow a light of its own picks a target, and goes out just before the arm comes
// down: so it shows where that will be. How much it takes, how long it waits, and that a blow goes to the place nearest
// to where the player stands when the light comes on, so that he can run from it, is ours.
#include "engine/game/play/huge_mutant.h"

#include <algorithm>
#include <array>

#include "engine/game/play/part.h"
#include "engine/render/effects.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kHealth[] = {1400, 2000, 2600, 3200};  // by difficulty
constexpr float kHeartHurts = 0.1f, kBrainHurts = 0.3f;  // of its health: so much on one of them, and it reels
constexpr float kElsewhere = 0.1f;        // of the damage counts where it is not weak
constexpr float kHeart = 120, kBrain = 170;  // units; how near the middle of them counts
constexpr float kRock = 0.75f;            // seconds a rock flies
constexpr float kArm = 90, kFades = 0.4f;  // units around a blow that are hit in full; share of its radius until nothing is left
constexpr float kJab = 0.6f;               // of the harm, for the quicker blows
constexpr const char* kThrows[][3] = {{"throw_into_right", "throw_out", "throw_pain"}, {"throw_into_a2", "throw_out_a2", "throw_pain"}, {"throw_into_b1", "throw_out_b1", "throw_pain_b"}};
constexpr const char* kWeb = "cinematics/deadcity/huge_mutant/combat/";

const std::string* parameter(const AnimEvent& e, const char* kind) {
    for (const auto& [k, v] : e.parameters)
        if (sameName(k, kind)) return &v;
    return nullptr;
}

Mat4 placeOf(const Entity& e) {
    Mat4 m;
    const Vec3 rows[4] = {e.axis.x, e.axis.y, e.axis.z, e.origin};
    for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
    return m;
}

// Fraction of the way from a to b where it comes into the ball; above 1: never.
float ballOnWay(Vec3 a, Vec3 b, Vec3 middle, float radius) {
    const Vec3 d = b - a, m = a - middle;
    const float l2 = lengthSq(d), c = lengthSq(m) - radius * radius;
    if (c <= 0) return 0;
    if (l2 <= 0) return 2;
    const float half = dot(m, d), root = half * half - l2 * c;
    if (root < 0 || half > 0) return 2;
    const float t = (-half - std::sqrt(root)) / l2;
    return t >= 0 && t <= 1 ? t : 2;
}

class GiantPart : public GamePart {
public:
    const char* name() const override { return "giant"; }

    void classes(World& w) override {
        w.registerClass("idHugeMutant", [] { return std::make_unique<PosedLogic>(); });
    }

    void begin(Game& g) override {
        const GameAssets& a = g.assets();
        sources_.model = [&a](const std::string& def) { return a.model(def); };
        sources_.anims = a.anims;
        for (const Entity& e : g.world().entities())
            if (e.className == "idHugeMutant") self_ = e.id;
        const Entity* e = g.world().get(self_);
        if (!e) return;
        body_ = std::make_unique<CastMember>(e->id, *e, *a.decls, sources_);
        if (body_->model() && a.anims) {
            std::vector<std::string> slow, quick;
            for (char n = '1'; n <= '6'; ++n) slow.push_back(std::string("charge_p") + n), quick.push_back(std::string("melee_p") + n);
            blows_ = readBlows(*e, *body_->model(), *a.decls, a.anims, slow);
            jabs_ = readBlows(*e, *body_->model(), *a.decls, a.anims, quick);
            // This clip goes round and round, and CastMember tells no events of such once it is blended in.
            marksAfter_ = 1e9f;
            if (const auto idle = a.anims(body_->model()->model.def, "combat/melee_idle", 0); idle && idle->framesPerSecond() > 0)
                if (const AnimEvents* events = body_->model()->model.def.eventsOf(idle->name()))
                    for (const AnimEvent& event : events->events)
                        if (event.type == "ae_pickTarget") marksAfter_ = std::min(marksAfter_, float(event.frame) / float(idle->framesPerSecond()));
            for (const GiantBlow& b : blows_) g.log("the giant's " + b.node + " lands at " + std::to_string(int(b.at.x)) + " " + std::to_string(int(b.at.y)) + " " + std::to_string(int(b.at.z)) + " after " + std::to_string(b.seconds));
        }
        rockMesh_ = kNone;
        if (const auto it = a.props.find(kGiantRock); it != a.props.end()) rockMesh_ = it->second;
        rock_ = ProjectileDef();
        rock_.name = "giant's rock", rock_.model = kGiantRock, rock_.range = 1e5f, rock_.gravity = 0, rock_.sparesFriends = true;
        const Field *thrown = a.decls->find("throwable", e->fields.text("throwableDecl")), *flies = thrown ? a.decls->find("projectile", thrown->text("edit.projectileDecl")) : nullptr;
        if (flies) {
            rock_.breakSound = flies->text("edit.notHitscanInfo.explodeSound");
            if (const Field* d = a.decls->find("damage", flies->text("edit.splashDamageDecl"))) rock_.blast = clampf(float(d->number("edit.maxDamage")), 0, 1000), rock_.blastRadius = clampf(float(d->number("edit.radius")), 0, 2000);
        }
        if (whole_ <= 0) whole_ = health_ = kHealth[size_t(clampf(float(g.skill()), 0, 3))];
        // In the middle of the fight nothing is saved; should it be, it goes on with a new blow.
        if (state_ > State::Asleep && state_ < State::Dying) rest(g, 1.5f);
    }

    void step(Game& g, const GameInput&) override {
        World& w = g.world();
        Entity* e = w.get(self_);
        if (musicIn_ > 0 && (musicIn_ -= kStep) <= 0) {
            musicIn_ = 0;
            if (const std::string& name = g.assets().levelMusic[size_t(musicNext_)]; !name.empty()) g.music(name, true);
        }
        for (Puff& p : puffs_) p.age += kStep;
        flare_ = std::max(0.0f, flare_ - 5 * kStep);
        puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [](const Puff& p) { return p.age >= p.life; }), puffs_.end());
        if (!e || !e->active || !body_) return;
        body_->follow(w, *g.assets().decls, sources_);
        body_->pose(w, 0);
        if (!e->present()) return;
        for (const AnimEvent* event : body_->events(w)) take(g, *e, *event);
        const PosedLogic* posed = posedOf(e);
        const bool over = !posed || posed->over;
        for_ += kStep;
        Mat4 m;
        if (body_->tag(*e, "fx_heart", m)) heart_ = transformPoint(m, {});
        if (body_->tag(*e, "brain", m)) brain_ = transformPoint(m, {});
        const bool fair = g.playerAlive() && g.phase() == Game::Phase::Playing;
        switch (state_) {
        case State::Asleep:
            g.log("the giant comes");
            go(g, State::Entrance, "entrance");
            break;
        case State::Entrance:
            if (over && for_ > 1) go(g, State::Back, "entrance_retreat");
            break;
        case State::Wait:
            if ((wait_ -= kStep) > 0 || !fair) break;
            throw_ = int(g.rng()() % std::size(kThrows)), target_ = g.playerFeet();
            go(g, State::Lift, kThrows[throw_][0]);
            break;
        case State::Lift:
            aim(g, fair);
            if (over) go(g, State::Throw, kThrows[throw_][1]);
            break;
        case State::Throw:
            if (over) rest(g, g.random(0.8f, 1.6f));
            break;
        case State::Hurt:
            if (over) jabsLeft_ = 2 + int(g.rng()() % 2), beat(g, blows_);
            break;
        case State::Blow:
            if (over) go(g, State::Near, "melee_idle"), wait_ = g.random(0.4f, 0.9f);  // the light comes on after 0.37
            break;
        case State::Near:
            if (jabsLeft_ > 0 && for_ >= marksAfter_) mark(g, *e, jabs_);
            if ((wait_ -= kStep) > 0 || !fair) break;
            if (--jabsLeft_ >= 0 && !jabs_.empty()) beat(g, jabs_);
            else go(g, State::Dazed, "rage_idle");
            break;
        case State::Dazed:
            if (over) go(g, State::Back, "retreat");
            break;
        case State::Back:
            if (over) rest(g, 0.8f);
            break;
        case State::Dying:
            if (over) go(g, State::Dead, "death_pose");
            break;
        case State::Dead: break;
        }
    }

    // The wall behind the player opens only when it is dead.
    bool foe(Game&, Vec3& at) override {
        if (!fights()) return false;
        at = brainOpen_ ? brain_ : heart_;
        return true;
    }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::ScriptCall) return;
        const auto play = [&](size_t level) {
            if (!g.assets().levelMusic[level].empty()) g.music(g.assets().levelMusic[level], true);
        };
        if (sameName(e.text, "bossMutantStart")) {
            musicNext_ = 3, musicIn_ = 14.9f;
        } else if (sameName(e.text, "bossMutantDead")) {
            // How the loud one ends is a piece of its own.
            std::string loud = g.assets().levelMusic[3];
            if (loud.size() > 5 && loud.compare(loud.size() - 5, 5, "_loop") == 0) loud.resize(loud.size() - 5);
            if (!loud.empty()) g.music(loud + "_outro", false);
            musicNext_ = 1, musicIn_ = 14;
        }
        if (sameName(e.text, "firstBossActivate")) play(2);
        else if (sameName(e.text, "firstBossDeath")) play(1);
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Entity* e = g.world().get(self_);
        if (!e || !e->present() || !body_ || !body_->model()) return;
        body_->pose(g.world(), (1 - ahead) * kStep);
        body_->draw(frame, *e);
        if (holds_ && rockMesh_ != kNone)
            if (const JointTag* t = body_->model()->model.def.tag(kGiantRock, "right_hand"); t && !body_->joints().empty())
                frame.add(rockMesh_, placeOf(*e) * toMat4(toMatrix(tagTransform(*t, body_->model()->model.skeleton, body_->joints()))));
        const EffectMeshes& m = g.assets().effects;
        if (m.glow == kNone) return;
        const Vec3 eye = g.view().eye;
        const auto sprite = [&](Vec3 at, float size, Vec4 tint) {
            const Vec3 x = normalize(eye - at, {1, 0, 0}), y = normalize(cross({0, 0, 1}, x), {0, 1, 0}) * size, z = cross(x, y);
            Mat4 t = Mat4::translation(at);
            for (int r = 0; r < 3; ++r) t.at(r, 0) = x[r], t.at(r, 1) = y[r], t.at(r, 2) = z[r];
            frame.add(m.glow, t).tint = tint;
        };
        // What is open shines, and flares up when it is hit.
        const float beat = 0.5f + 0.5f * std::sin(for_ * 9);
        for (const auto& [open, at, size] : {std::tuple(heartOpen_, heart_, kHeart), std::tuple(brainOpen_, brain_, kBrain)}) {
            if (!open) continue;
            const Vec3 near = at + normalize(eye - at, {1, 0, 0}) * size * 0.8f;
            sprite(near, size * (1.5f + 0.25f * beat), {1, 0.35f + 0.35f * flare_, 0.12f + 0.3f * flare_, 0.16f + 0.14f * beat + 0.3f * flare_});
        }
        // Where the rock is going to come down.
        if (laser_ && m.streak != kNone) {
            Mat4 tip;
            const Vec3 from = body_->tag(*e, "laser_start", tip) ? transformPoint(tip, {}) : brain_, d = target_ - from;
            const Vec3 x = normalize(d, {1, 0, 0}), y = normalize(cross({0, 0, 1}, x), {0, 1, 0}), z = cross(x, y);
            Mat4 t = Mat4::translation(from);
            for (int r = 0; r < 3; ++r) t.at(r, 0) = d[r], t.at(r, 1) = y[r] * 5, t.at(r, 2) = z[r] * 5;
            frame.add(m.streak, t).tint = {1, 0.1f, 0.08f, 0.6f};
            const bool blow = state_ != State::Lift && state_ != State::Throw;
            const uint32_t mark = g.assets().particles.mark(e->fields.text(blow ? "laserSightInfo.laserDotMtr" : "targetDecal.decalMat"));
            const float wide = blow ? spot_.size : clampf(float(e->fields.number("targetDecal.size.x", 55)), 10, 300);
            if (mark == kNone) sprite(target_ + Vec3{0, 0, 6}, wide + 5 + 14 * beat, {1, 0.12f, 0.08f, 0.8f});
            else {
                // It only adds light, which is not to be seen on bright sand; so there is a dark spot under it.
                Sprite under;
                under.position = target_ + Vec3{0, 0, 1.5f}, under.normal = {0, 0, 1}, under.encoded = true;
                under.size = wide + 45, under.rect = effectRect(EffectPicture::Soft), under.color = {0.22f, 0.02f, 0, 0.9f};
                if (blow) under.over = under_.over, under.gaps = under_.gaps;
                frame.sprites.push_back(under);
                Sprite s;
                s.position = target_ + Vec3{0, 0, 2}, s.normal = {0, 0, 1}, s.material = mark, s.encoded = true, s.glow = 1;
                s.size = wide;
                if (blow) s.over = spot_.over, s.gaps = spot_.gaps;
                s.color.w = 0.75f + 0.25f * beat;
                frame.sprites.push_back(s);
            }
        }
        for (const Puff& p : puffs_) {
            const float t = p.age / p.life;
            sprite(p.at + p.way * t, p.size * (0.5f + t), {0.42f, 0.38f, 0.33f, 0.55f * (1 - t)});
        }
    }

    float onWay(Vec3 a, Vec3 b) override {
        if (!fights()) return 2;
        float best = 2;
        weak_ = false;
        BodyHit hit;
        if (const CharacterModel* m = body_->model(); m && !body_->joints().empty()) {
            const Vec3 la = at_.toLocal(a - origin_), lb = at_.toLocal(b - origin_);
            if (hitBody(m->hitBoxes, body_->joints(), la, lb, hit)) best = hit.fraction;
        }
        // Whoever aims at the light hits what gives it, though a finger may be in the way.
        for (const auto& [open, at, size] : {std::tuple(heartOpen_, heart_, kHeart), std::tuple(brainOpen_, brain_, kBrain)})
            if (open)
                if (const float f = ballOnWay(a, b, at, size); f <= 1) best = std::min(best, f), weak_ = true;
        return best;
    }

    void struck(Game& g, Vec3 at, Vec3 direction, float damage, EntityId by) override {
        hurt(g, damage, weak_, by);
        if (weak_) flare_ = 1, g.flash(at, 40);
        else g.blood(at, direction);
    }

    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        if (!fights() || by == self_) return;
        const auto near = [&](bool open, Vec3 spot, float size) { return open && length(at - spot) < size + 0.5f * def.blastRadius; };
        const bool weak = near(heartOpen_, heart_, kHeart) || near(brainOpen_, brain_, kBrain);
        float d = std::min(length(at - heart_), length(at - brain_));
        if (weak) flare_ = 1, d = 0;
        if (const CharacterModel* m = body_->model())
            for (const HitBox& h : m->hitBoxes)
                if (!weak && size_t(h.joint) < body_->joints().size()) d = std::min(d, length(at - origin_ - at_.toWorld(transformPoint(body_->joints()[size_t(h.joint)], h.box.center()))) - 60);
        if (d < def.blastRadius) hurt(g, def.blast * (weak ? 1 : clampf(1 - d / def.blastRadius, 0, 1)), weak, by);
    }

    void hud(const Game&, HudState& h) override {
        if (state_ == State::Asleep || state_ >= State::Dying) return;
        h.foe = "Giant mutant", h.foeHealth = clampf(health_ / std::max(1.0f, whole_), 0, 1);
        h.foeOpen = heartOpen_ || brainOpen_, h.foeAt = brainOpen_ ? brain_ : heart_;
    }

    bool busy() override { return state_ > State::Asleep && state_ < State::Dead; }

    void state(StateIo& io) override {
        uint8_t layout = 1, s = uint8_t(state_);
        io.io(layout);
        if (layout != 1) return io.fail();
        io.io(s), io.io(health_), io.io(whole_), io.io(musicIn_), io.io(musicNext_);
        if (s > uint8_t(State::Dead) || !(whole_ >= 0 && whole_ < 1e6f) || !(health_ >= 0 && health_ <= whole_) || musicNext_ < 0 || musicNext_ > 3 || !(musicIn_ >= 0 && musicIn_ < 60)) {
            state_ = State::Asleep, health_ = whole_ = musicIn_ = 0, musicNext_ = 0;
            return io.fail();
        }
        state_ = State(s);
    }

private:
    enum class State : uint8_t { Asleep, Entrance, Wait, Lift, Throw, Hurt, Blow, Near, Dazed, Back, Dying, Dead };
    struct Puff {
        Vec3 at, way;
        float size, life, age = 0;
    };

    bool fights() const { return body_ && shown_ && state_ > State::Asleep && state_ < State::Dying; }

    void go(Game& g, State s, const char* node) {
        g.log("the giant: " + std::string(node));
        state_ = s, for_ = 0, done_ = false;
        if (Entity* e = g.world().get(self_)) {
            if (PosedLogic* p = posedOf(e)) p->change(g.world(), *e, "", std::string(kWeb) + node);
            if (body_) body_->follow(g.world(), *g.assets().decls, sources_);
            origin_ = e->origin, at_ = e->axis, shown_ = true;
        }
        if (s != State::Lift && s != State::Throw) holds_ = false;
        if (s != State::Lift && s != State::Throw && s != State::Blow) laser_ = false;
        if (s != State::Lift && s != State::Throw && s != State::Entrance) heartOpen_ = false;
        if (s != State::Dazed) brainOpen_ = false;
        taken_ = s == State::Throw ? taken_ : 0;
    }

    void rest(Game& g, float seconds) { go(g, State::Wait, "idle"), wait_ = seconds; }

    // Which of these blows comes down nearest to the player.
    static const GiantBlow* nearest(const Game& g, const std::vector<GiantBlow>& list) {
        const Vec3 feet = g.playerFeet();
        const GiantBlow* best = nullptr;
        float d = 1e9f;
        for (const GiantBlow& b : list)
            if (const float l = length(Vec3{b.at.x - feet.x, b.at.y - feet.y, 0}); l < d) d = l, best = &b;
        return best;
    }

    // The light on the place of the next blow.
    void mark(Game& g, const Entity& self, const std::vector<GiantBlow>& list) {
        const GiantBlow* const b = laser_ || !g.playerAlive() ? nullptr : nearest(g, list);
        if (!b) return;
        now_ = *b, laser_ = true, target_ = b->at;
        TraceHit floor;
        if (g.solids().trace(b->at + Vec3{0, 0, 60}, b->at - Vec3{0, 0, 300}, kContentsSolid, floor)) target_ = floor.position;
        // It is so large that it has to lie on the ground as that is.
        spot_ = under_ = Sprite();
        spot_.position = under_.position = target_, spot_.normal = under_.normal = {0, 0, 1};
        spot_.size = clampf(float(self.fields.number("laserSightInfo.laserDotSize", 333)), 20, 600), under_.size = spot_.size + 45;
        g.layOnGround(spot_), g.layOnGround(under_);
        g.sound(self.fields.text("laserOnSound"), brain_, uint64_t(self.id) | kLaserSound);
        g.log("the giant marks " + now_.node);
    }

    void darken(Game& g, const Entity& self) {
        if (!laser_) return;
        laser_ = false;
        g.silence(uint64_t(self.id) | kLaserSound);
        g.sound(self.fields.text("laserOffSound"), brain_, uint64_t(self.id));
    }

    // A blow of these: the one that is marked, or else the one nearest to the player.
    void beat(Game& g, const std::vector<GiantBlow>& list) {
        if (!laser_) {
            const GiantBlow* const b = nearest(g, list);
            if (!b) return rest(g, 1);
            now_ = *b;
        }
        if (&list == &jabs_) now_.least *= kJab, now_.most *= kJab;
        go(g, State::Blow, now_.node.c_str());
    }

    // The light goes after him, and stays where it is shortly before the throw.
    void aim(Game& g, bool follow) {
        if (!laser_ || !follow) return;
        const Vec3 feet = g.playerFeet();
        target_ = target_ + (feet - target_) * (1 - std::exp(-3.0f * kStep));
    }

    void take(Game& g, const Entity& self, const AnimEvent& e) {
        World& w = g.world();
        if (e.type.compare(0, 8, "ae_sound") == 0) {
            if (const std::string* s = parameter(e, "sound")) g.sound(*s, state_ == State::Blow && (e.type == "ae_soundBody3" || e.type == "ae_soundItem") ? now_.at : brain_, uint64_t(self.id), e.type);
        } else if (e.type == "ae_trigger") {
            if (const std::string* s = parameter(e, "string")) w.activateByName(*s, w.player());
        } else if (e.type == "ae_radiusDamage") {
            if (!done_ && state_ == State::Blow && for_ + 2 * kStep >= now_.seconds) land(g);
        } else if (e.type == "ae_heartExposed") {
            // In its entrance as well, but what was done to it then would be lost on somebody who only watches.
            if (state_ == State::Lift || state_ == State::Entrance) heartOpen_ = true;
        } else if (e.type == "ae_heartProtected") {
            heartOpen_ = false;
        } else if (e.type == "ae_brainExposed") {
            if (state_ == State::Dazed) brainOpen_ = true;
        } else if (e.type == "ae_showAttachment") {
            holds_ = state_ == State::Lift;
        } else if (e.type == "ae_pickTarget") {
            if (state_ == State::Lift) laser_ = true, target_ = g.playerFeet(), g.sound(self.fields.text("laserOnSound"), brain_, uint64_t(self.id) | kLaserSound);
            else if (state_ == State::Hurt) mark(g, self, blows_);
        } else if (e.type == "ae_hideLaser") {
            if (state_ == State::Blow) darken(g, self);
        } else if (e.type == "ae_throwItem") {
            if (state_ == State::Throw && !done_) hurl(g, self);
        }
    }

    void land(Game& g) {
        done_ = true;
        for (int i = 0; i < 14; ++i) {
            const Vec3 way{g.looks(-1, 1), g.looks(-1, 1), g.looks(0.1f, 0.8f)};
            puffs_.push_back({now_.at + Vec3{way.x, way.y, 0} * 90, way * 150, g.looks(90, 190), g.looks(0.8f, 1.6f)});
        }
        if (!g.playerAlive()) return;
        // The arm covers some ground; from there on it is less and less.
        const Vec3 d = g.playerFeet() - now_.at;
        const float far = std::max(0.0f, length(Vec3{d.x, d.y, 0.5f * d.z}) - kArm), share = 1 - far / std::max(1.0f, kFades * now_.radius);
        if (share > 0) g.hurtPlayer(now_.least * 0.5f + (now_.most - now_.least * 0.5f) * share, now_.at, self_, now_.how);
        g.log("the giant's " + now_.node + " lands, " + std::to_string(int(far)) + " away");
    }

    void hurl(Game& g, const Entity& self) {
        done_ = true, holds_ = false;
        darken(g, self);
        Mat4 m;
        Vec3 from = body_->tag(self, "right_hand", m) ? transformPoint(m, {}) : brain_;
        // It must not break on the wall that the giant stands behind.
        const Vec3 to = target_ + Vec3{0, 0, 24};
        for (int i = 0; i < 8 && !g.solids().sees(from, to); ++i) from = lerp(from, to, 0.1f);
        g.launch(rock_, self_, from, (to - from) * (1 / kRock));
        g.log("the giant throws");
    }

    void hurt(Game& g, float damage, bool weak, EntityId by) {
        if (!fights() || !(damage > 0)) return;
        const float lost = giantDamage(damage, weak);
        health_ = std::max(0.0f, health_ - lost);
        if (by == g.world().player()) g.markHit(health_ <= 0);
        g.log("the giant is hit for " + std::to_string(int(lost)) + (weak ? " where it hurts" : "") + ", " + std::to_string(int(health_)) + " left");
        if (health_ <= 0) return die(g, by);
        if (!weak || (taken_ += lost) < (state_ == State::Dazed ? kBrainHurts : kHeartHurts) * whole_) return;
        g.sound("npc/monster/mutant/huge/pain", brain_, uint64_t(self_));
        if (state_ == State::Lift || state_ == State::Throw) {
            if (holds_)
                for (int i = 0; i < 6; ++i) puffs_.push_back({heart_, {g.random(-90, 90), g.random(-90, 90), g.random(-120, 0)}, 120, 1});
            g.silence(uint64_t(self_) | kLaserSound);
            go(g, State::Hurt, kThrows[throw_][2]);
        } else {
            g.silence(uint64_t(self_) | kLaserSound);
            go(g, State::Back, state_ == State::Dazed ? "stagger" : "entrance_stagger");
        }
    }

    void die(Game& g, EntityId by) {
        World& w = g.world();
        g.silence(uint64_t(self_) | kLaserSound), g.silence(uint64_t(self_));
        g.log("the giant is dead");
        go(g, State::Dying, "death");
        if (const Entity* e = w.get(self_))
            if (const std::string trigger = e->fields.text("deathTrigger"); !trigger.empty()) w.activateByName(trigger, by);
    }

    static constexpr uint64_t kLaserSound = 1ull << 45;

    CastMember::Sources sources_;
    EntityId self_ = kNoEntity;
    std::unique_ptr<CastMember> body_;
    std::vector<GiantBlow> blows_, jabs_;
    GiantBlow now_;
    Sprite spot_, under_;            // of the light on the ground, where a blow comes down
    ProjectileDef rock_;
    uint32_t rockMesh_ = kNone;
    Vec3 origin_, heart_, brain_, target_;
    Axis at_;
    bool shown_ = false;

    State state_ = State::Asleep;
    float health_ = 0, whole_ = 0;
    float for_ = 0, wait_ = 0;       // seconds in this state; until the next attack
    float marksAfter_ = 1e9f;        // seconds in front of the player until it picks its next target
    float taken_ = 0;                // on the weak spot that is open now
    int jabsLeft_ = 0, throw_ = 0;   // blows until it is out of breath; which of its throws it is
    bool done_ = false, holds_ = false, laser_ = false, heartOpen_ = false, brainOpen_ = false, weak_ = false;
    float flare_ = 0;
    float musicIn_ = 0;
    int musicNext_ = 0;
    std::vector<Puff> puffs_;
};

}  // namespace

float giantDamage(float damage, bool weakSpot) { return damage * (weakSpot ? 1 : kElsewhere); }

std::vector<GiantBlow> readBlows(const Entity& self, const CharacterModel& model, DeclLibrary& decls, const AnimSource& anims, const std::vector<std::string>& nodes) {
    std::vector<GiantBlow> out;
    for (const std::string& node : nodes) {
        const std::shared_ptr<const AnimClip> clip = anims ? anims(model.model.def, "combat/" + node, 0) : nullptr;
        const AnimEvents* events = clip ? model.model.def.eventsOf(clip->name()) : nullptr;
        if (!events || clip->framesPerSecond() <= 0) continue;
        GiantBlow b;
        b.node = node;
        int n = 0, frame = 0;
        Vec3 sum;
        std::vector<JointMatrix> joints;
        Pose pose;
        for (const AnimEvent& e : events->events) {
            const std::string *tag = parameter(e, "string"), *harm = parameter(e, "damage");
            const Field* decl = e.type == "ae_radiusDamage" && harm ? decls.find("damage", *harm) : nullptr;
            const JointTag* t = tag ? model.model.def.tag("_info", *tag) : nullptr;
            if (!t && tag)
                for (const JointTag& any : model.model.def.tags)
                    if (!t && sameName(any.name, *tag)) t = &any;
            if (!decl || !t) continue;
            const float radius = clampf(float(decl->number("edit.radius")), 0, 5000);
            if (!n || e.frame != frame) {
                frame = e.frame;
                clip->sample(float(frame), model.model.skeleton, pose);
                if (pose.empty()) break;
                modelMatrices(model.model.skeleton, pose, joints);
            }
            sum = sum + tagTransform(*t, model.model.skeleton, joints).translation, ++n;
            b.how = *harm;
            b.seconds = float(e.frame) / float(clip->framesPerSecond());
            b.radius = std::max(b.radius, radius), b.least = std::max(b.least, clampf(float(decl->number("edit.minDamage")), 0, 1000)), b.most = std::max(b.most, clampf(float(decl->number("edit.maxDamage")), 0, 1000));
        }
        if (!n) continue;
        b.at = self.origin + self.axis.toWorld(sum * (1 / float(n)));
        out.push_back(b);
    }
    return out;
}

std::unique_ptr<GamePart> makeGiantPart() { return std::make_unique<GiantPart>(); }

}  // namespace rage::game
