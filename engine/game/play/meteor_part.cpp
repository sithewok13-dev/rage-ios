// Meteors of feltrite that fall when the player drives through a place in the open country. "idVehicleMeteorRunEncounter":
// a row of them, all to be collected before the time is up. "idVehicleMeteorShowerEncounter": as many as he can get,
// while a bandit is after them as well. The job is accepted by the same trigger; its targets for the end are named here.
//
// Guesses: what `time` of a checkpoint means (added to what is left once that one is collected), how often one falls in
// a shower, that one of them is enough there, how close one has to come, and that nobody is hurt by one.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "engine/game/play/car_combat.h"
#include "engine/game/play/part.h"
#include "engine/game/play/run_clock.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kSpeed = 4000;           // units a second, where the map gives none
constexpr float kSeen = 16000;           // units from which one glows
constexpr float kReachMore = 160;        // half a vehicle, more or less
constexpr float kEvery = 4, kLie = 45;   // seconds between two of a shower; how long it goes on after the last
constexpr float kLeft = 16000;           // units from all of a shower, where one has left it
constexpr float kLieFor = 1.5f;          // seconds dead until it is over
constexpr uint64_t kSound = uint64_t(1) << 53;

class MeteorLogic : public EntityLogic {
    void activate(World& w, Entity& self, EntityId by) override { w.emit(Event::Type::Signal, self.id, by, "meteors"); }
};

struct Meteor {
    Vec3 from, ground;
    float speed = kSpeed, at = 0, more = 0;  // seconds from the beginning; seconds that it brings
    float height = 0;                        // over the ground now
    enum class State : uint8_t { Waiting, Falling, Lying, Mine, Theirs } state = State::Waiting;
    size_t looks = 0;
    bool open() const { return state <= State::Lying; }
    Vec3 place() const { return ground + Vec3{0, 0, height}; }
};

class MeteorPart : public GamePart {
public:
    const char* name() const override { return "meteors"; }

    void classes(World& w) override {
        for (const char* c : {"idVehicleMeteorRunEncounter", "idVehicleMeteorShowerEncounter"}) w.registerClass(c, [] { return std::make_unique<MeteorLogic>(); });
    }

    // It goes on with the time that was left. Whoever has the job without that left in the middle of it, or an earlier version saved it.
    void begin(Game& g) override {
        const Was was = std::exchange(was_, {});
        if (const Entity* self = g.world().get(was.self); self && isOne(*self) && g.world().jobs().state(jobOf(g, *self)) == JobState::Accepted) start(g, *self), goOn(g, was);
        for (const Entity& e : g.world().entities())
            if (isOne(e) && e.id != self_ && g.world().jobs().state(jobOf(g, e)) == JobState::Accepted) g.world().applyJob(jobOf(g, e), JobState::Failed);
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::LevelTransition && self_ != kNoEntity) return end(g, false);
        if (e.type != Event::Type::Signal || e.text != "meteors") return;
        // More triggers with the same target lie round the place, and wait until the first was driven through.
        if (self_ != kNoEntity) return e.entity == self_ && since_ > 1 ? end(g, shower_ && mine() > 0) : void();
        const Entity* self = g.world().get(e.entity);
        // Its trigger may be driven through again when all is over.
        if (self && isOne(*self) && g.world().jobs().state(jobOf(g, *self)) == JobState::Accepted) start(g, *self);
    }

    void step(Game& g, const GameInput&) override {
        note_.clear();
        if (self_ == kNoEntity) return;
        passed_ += kStep, since_ += kStep;
        down_ = g.playerAlive() ? 0 : down_ + kStep;
        for (Meteor& m : all_) fall(g, m);
        if (g.playerAlive()) collect(g, g.driving() ? g.car()->vehicle.middle() : g.playerFeet() + Vec3{0, 0, 40}, Meteor::State::Mine);
        if (shower_) rival(g);
        const bool none = std::none_of(all_.begin(), all_.end(), [](const Meteor& m) { return m.open(); });
        if (shower_) {
            const float last = all_.back().at;
            const bool left = std::all_of(all_.begin(), all_.end(), [&](const Meteor& m) { return lengthSq(m.ground - g.playerFeet()) > kLeft * kLeft; });
            if (none || left || down_ > kLieFor || passed_ > last + kLie) return end(g, mine() > 0);
        } else {
            if (none) return end(g, true);
            if (!clock_.step(kStep) || down_ > kLieFor) return end(g, false);
        }
        char text[64];
        const int left = int(std::ceil(clock_.left()));
        if (shower_) std::snprintf(text, sizeof text, "%zu / %zu", mine(), all_.size());
        else std::snprintf(text, sizeof text, "%d:%02d   %zu / %zu", left / 60, left % 60, mine(), all_.size());
        note_ = text + (what_.empty() ? what_ : "   " + what_);
    }

    std::string note() override { return note_; }
    bool hurries() const override { return !shower_; }
    bool busy() override { return self_ != kNoEntity; }
    bool mayLeave() override { return true; }  // it is lost then, see event

    void state(StateIo& io) override {
        if (!io.reading() && self_ == kNoEntity) return;
        Was w;
        if (!io.reading()) w = {self_, passed_, clock_, all_};
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        io.io(w.self), io.io(w.passed), w.clock.state(io);
        w.all.resize(io.count(w.all.size(), 17));
        for (Meteor& m : w.all) io.enumeration(m.state, Meteor::State::Theirs), io.io(m.at), io.io(m.height), io.io(m.looks);
        if (io.reading() && !io.failed()) was_ = std::move(w);
    }

    // In a row the next one, wherever it is by now; of a shower the nearest that has come down.
    bool goal(Game& g, Vec3& to) override {
        if (self_ == kNoEntity) return false;
        const Meteor* best = nullptr;
        for (const Meteor& m : all_)
            if (m.open() && (!best || (shower_ && closer(m, *best, g.playerFeet())))) best = &m;
        if (!best) return false;
        to = best->ground + Vec3{0, 0, 40};
        return true;
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        for (const Meteor& m : all_) {
            if (m.state != Meteor::State::Falling && m.state != Meteor::State::Lying) continue;
            const std::string& name = m.state == Meteor::State::Lying || rocks_.empty() ? lying_ : rocks_[m.looks % rocks_.size()];
            const auto it = g.assets().props.find(name);
            if (it == g.assets().props.end() || it->second == kNone) continue;
            const Vec3 at = m.place();
            const float turn = m.height * 0.002f, c = std::cos(turn) * scale_, s = std::sin(turn) * scale_;
            Mat4 t;
            t.at(0, 0) = c, t.at(0, 1) = 0, t.at(0, 2) = s, t.at(1, 0) = 0, t.at(1, 1) = scale_, t.at(1, 2) = 0, t.at(2, 0) = -s, t.at(2, 1) = 0, t.at(2, 2) = c;
            for (int r = 0; r < 3; ++r) t.at(r, 3) = at[r];
            frame.add(it->second, t);
        }
    }

private:
    struct Was {
        EntityId self = kNoEntity;
        float passed = 0;
        RunClock clock;
        std::vector<Meteor> all;  // only what start() does not know
    };
    // What start() has set up, as it was when it was saved. What does not fit begins anew.
    void goOn(Game& g, const Was& was) {
        if (self_ == kNoEntity || was.all.size() != all_.size() || !std::isfinite(was.passed)) return;
        std::vector<Meteor> now;
        for (const Meteor& w : was.all) {
            const auto m = std::find_if(all_.begin(), all_.end(), [&](const Meteor& a) { return a.looks == w.looks; });
            if (m == all_.end() || !std::isfinite(w.at) || !std::isfinite(w.height)) return;
            now.push_back(*m);
            now.back().state = w.state, now.back().at = clampf(w.at, 0, 600), now.back().height = clampf(w.height, 0, 20000);
        }
        all_ = std::move(now), clock_ = was.clock, passed_ = clampf(was.passed, 0, 7200);
        for (const Meteor& m : all_)
            if (m.state == Meteor::State::Falling) g.sound(falling_, m.ground, kSound + m.looks);
        g.log("meteors: they go on");
    }

    size_t mine() const { return size_t(std::count_if(all_.begin(), all_.end(), [](const Meteor& m) { return m.state == Meteor::State::Mine; })); }
    static bool isOne(const Entity& e) { return e.className == "idVehicleMeteorRunEncounter" || e.className == "idVehicleMeteorShowerEncounter"; }
    static bool closer(const Meteor& a, const Meteor& b, Vec3 to) {
        const bool lies = a.state == Meteor::State::Lying, other = b.state == Meteor::State::Lying;
        return lies != other ? lies : lies ? lengthSq(a.ground - to) < lengthSq(b.ground - to) : a.at < b.at;
    }
    static std::string jobOf(Game& g, const Entity& e) {
        const Entity* t = g.world().find(e.fields.text("jobCompleted"));
        return t ? lowerName(t->fields.text("jobDecl")) : "";
    }

    void start(Game& g, const Entity& e) {
        shower_ = e.className == "idVehicleMeteorShowerEncounter";
        all_.clear(), rocks_.clear(), rivals_ = e.fields.names("ai"), away_ = e.fields.text("runawayPoint");
        passed_ = since_ = down_ = 0, sent_ = SIZE_MAX;
        for (const Field* f : e.fields.list(shower_ ? "meteorInfo" : "checkpoints")) {
            const Entity* spot = g.world().find(f->text("info"));
            if (!spot || all_.size() >= 64) continue;
            Meteor m;
            m.from = spot->origin;
            TraceHit hit;
            if (!g.solids().trace(m.from, m.from - Vec3{0, 0, 20000}, kContentsSolid, hit)) continue;  // there is nothing to fall on
            m.ground = hit.position, m.height = m.from.z - m.ground.z;
            m.speed = clampf(float(f->number("dropSpeed", kSpeed)), 200, 1e5f), m.at = clampf(float(f->number("dropTime", 0)), 0, 600), m.more = clampf(float(f->number("time", 0)), 0, 600);
            m.looks = all_.size();
            all_.push_back(m);
        }
        if (all_.empty()) return g.log("meteors: none falls at " + e.name);
        if (shower_) {
            std::shuffle(all_.begin(), all_.end(), g.rng());
            for (size_t i = 0; i < all_.size(); ++i) all_[i].at = kEvery * float(i);
        }
        clock_.start(clampf(float(e.fields.number("totalTime", 60)), 1, 3600));
        const Field* def = g.assets().decls->entityDef(e.fields.text("declMeteorite", "prop/vehicle/meteorite"));
        const auto text = [&](const char* key) { return def ? def->text(std::string("edit.") + key) : std::string(); };
        item_ = lowerName(text("inventoryDecl")), lying_ = lowerName(text("renderModelInfo.model"));
        falling_ = text("fallingSound"), landed_ = text("landedSound"), taken_ = text("sound_pickup");
        const Vec3 one{1, 1, 1}, size = def ? def->vector("edit.renderModelInfo.scale", one) : one;
        scale_ = clampf(size.x, 0.1f, 20), reach_ = clampf(def ? def->vector("edit.clipModelInfo.size", {240, 240, 240}).x : 240, 50, 1000) / 2 * scale_ + kReachMore;
        if (const Field* models = e.fields.find("meteorModel"))
            for (const Field& f : models->children)
                if (!f.value.empty()) rocks_.push_back(lowerName(f.value));
        const Field* job = g.assets().decls->find("job", jobOf(g, e));
        what_ = job ? g.assets().strings.get(job->text("edit.jobNameId")) : "";
        self_ = e.id;
        g.log("meteors: " + std::to_string(all_.size()) + " begin to fall");
    }

    void fall(Game& g, Meteor& m) {
        if (m.state == Meteor::State::Waiting && passed_ >= m.at) {
            m.state = Meteor::State::Falling;
            g.sound(falling_, m.ground, kSound + m.looks);
        }
        if (m.state == Meteor::State::Falling) {
            m.height = std::max(0.0f, m.height - m.speed * kStep);
            const Vec3 at = m.place();
            g.glow(at, 320, {1, 0.55f, 0.15f, 0.8f}, 0.25f), g.glow(at, 700, {1, 0.3f, 0.05f, 0.25f}, 0.5f);
            if (m.height <= 0) {
                m.state = Meteor::State::Lying;
                g.burst(m.ground + Vec3{0, 0, 30}, true);
                g.silence(kSound + m.looks);  // its falling goes on and on
                g.sound(landed_, m.ground, kSound + m.looks);
            }
        }
        // It smokes in the colour of the crystals, to be found from afar.
        if (m.state == Meteor::State::Lying && g.world().tick() % 8 == m.looks % 8 && lengthSq(m.ground - g.playerFeet()) < kSeen * kSeen)
            for (int i = 0; i < 4; ++i) g.glow(m.ground + Vec3{0, 0, 60 + 110 * float(i)}, 170 - 25 * float(i), {0.3f, 0.65f, 1, 0.6f}, 0.3f);
    }

    void collect(Game& g, Vec3 who, Meteor::State as) {
        for (Meteor& m : all_) {
            if (m.state != Meteor::State::Lying || std::hypot(who.x - m.ground.x, who.y - m.ground.y) > reach_ || std::fabs(who.z - m.ground.z) > reach_) continue;
            m.state = as;
            if (as != Meteor::State::Mine) {
                g.log("meteors: a bandit has one");
                continue;
            }
            clock_.start(clock_.left() + m.more);
            if (!item_.empty()) g.give(item_);
            g.sound(taken_, g.playerEye(), kSound);
            g.log("meteors: one collected");
        }
    }

    // The bandit goes for the one that is nearest to him, and away when there are no more.
    void rival(Game& g) {
        CarCombat* cars = CarCombat::of(g);
        if (!cars || rivals_.empty()) return;
        for (const CarCombat::Foe& f : cars->foes()) {
            if (f.state != CarCombat::Foe::State::Driving || !sameName(f.name, rivals_[0])) continue;
            collect(g, f.at, Meteor::State::Theirs);
            size_t best = all_.size();
            for (size_t i = 0; i < all_.size(); ++i)
                if (all_[i].state == Meteor::State::Lying && (best == all_.size() || closer(all_[i], all_[best], f.at))) best = i;
            if (best == sent_) continue;
            sent_ = best;
            if (best < all_.size()) cars->send(f.name, all_[best].ground);
        }
    }

    void end(Game& g, bool good) {
        const Entity* e = g.world().get(self_);
        g.log(std::string("meteors: ") + (good ? "done" : "lost"));
        if (CarCombat* cars = CarCombat::of(g); cars && shower_ && !rivals_.empty())
            if (const Entity* to = g.world().find(away_)) cars->send(rivals_[0], to->origin);
        for (const Meteor& m : all_)
            if (m.state == Meteor::State::Falling) g.silence(kSound + m.looks);
        self_ = kNoEntity, all_.clear();
        if (e) g.world().activateByName(e->fields.text(good ? "jobCompleted" : "jobFailed"), g.world().player());
    }

    EntityId self_ = kNoEntity;  // the one that goes on now
    bool shower_ = false;
    std::vector<Meteor> all_;
    std::vector<std::string> rocks_, rivals_;
    std::string lying_, item_, falling_, landed_, taken_, away_, what_, note_;
    RunClock clock_;
    Was was_;  // until begin()
    float since_ = 0;  // seconds since it began, or was loaded
    float passed_ = 0, down_ = 0, scale_ = 1, reach_ = 280;
    size_t sent_ = SIZE_MAX;  // where the bandit was sent last
};

}  // namespace

std::unique_ptr<GamePart> makeMeteorPart() { return std::make_unique<MeteorPart>(); }

}  // namespace rage::game
