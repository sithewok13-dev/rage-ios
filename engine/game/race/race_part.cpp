#include "engine/game/race/race_part.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "engine/game/play/bandit_traits.h"
#include "engine/game/race/race_driver.h"
#include "engine/game/race/race_screens.h"
#include "engine/game/vehicle/vehicle_combat.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr float kWait = 2.2f;          // before the first light
constexpr float kResultAfter = 2.2f;   // seconds, after the finish
constexpr float kCrateReach = 95, kCrateBack = 18;  // of a boost crate; seconds until there is another
constexpr float kPitDepth = 420;       // below the road
constexpr float kFarOff = 2600;        // from the road
constexpr float kResetSpeed = 700;
// How the others drive: as well as the first and second say, times the difficulty of the data; and to stay about, slower
// by so much when they are that far ahead of the player, or faster when they are behind.
constexpr float kWorst = 0.8f, kBest = 0.89f;
constexpr float kWaits = 0.22f, kHurries = 0.07f, kGap = 4500;
constexpr float kSecond = 1.1f, kThird = 1.25f;  // of the par time; the data only has that for the first
constexpr uint64_t kAnnouncer = 1ull << 46;

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

class RacePart : public Race {
public:
    const char* name() const override { return "race"; }
    bool on() const override { return state_ != State::None; }
    State phase() const override { return state_; }
    const RaceDef& race() const override { return race_; }
    const RaceCourse& course() const override { return course_; }
    const std::vector<Racer>& racers() const override { return racers_; }
    float seconds() const override { return clock_; }
    void selfDriving(bool on, float skill) override { self_ = on, pilot_ = RaceDriver(course_.line, 0, skill); }

    void classes(World& w) override {
        // Pits: whoever drives into one is put back.
        w.registerClass("idTarget_CollisionDamage", [] { return std::make_unique<PitLogic>(); });
        w.registerClass("idTrigger_Race", [] { return std::make_unique<GateLogic>(); });
    }

    void begin(Game& g) override {
        Story* story = g.story();
        const std::optional<RaceTicket> t = story ? raceTicket(*g.assets().decls, *story) : std::nullopt;
        if (!t) return;
        state_ = State::Left;
        std::string error;
        if (!g.assets().race || !g.assets().car) error = t->race + ": the level was loaded without its vehicles";
        else if (!readRace(*g.assets().decls, t->race, race_)) error = t->race + ": no such race";
        else if (readCourse(g.world(), race_, course_, error) && course_.starts.size() < t->rivals.size() + 1) error = t->race + ": not enough places to start";
        if (!error.empty()) {
            problem_ = true;
            g.log("no race: " + error);
            return;
        }
        racers_.resize(1);
        uint32_t seed = 1;
        for (const RaceDef::Rival& r : t->rivals) {
            const auto kind = g.assets().foes.find(r.vehicle);
            if (kind == g.assets().foes.end() || !kind->second) continue;
            Rival one;
            one.car = std::make_unique<Game::Car>(*kind->second, g.assets().solids.model());
            one.car->driven = one.car->started = true;
            RaceLine own = findLap(course_.paths, course_.stops, g.rng()() | 1);
            const float side = (seed % 2 ? 1.0f : -1.0f) * g.random(0.2f, 0.9f);
            one.driver = RaceDriver(own.empty() ? course_.line : std::move(own), side, g.random(kWorst, kBest) * course_.difficulty);
            rivals_.push_back(std::move(one));
            Racer who;
            who.name = r.name.empty() ? "" : g.assets().strings.get(r.name);
            if (who.name.empty()) who.name = "Racer " + std::to_string(seed + 1);
            racers_.push_back(std::move(who));
            ++seed;
        }
        for (const Entity& e : g.world().entities())
            if (e.className == "idProp_Boost" && e.active) crates_.push_back({e.id, e.origin, 0});
        pilot_ = RaceDriver(course_.line, 0, 1);
        text_ = [&a = g.assets()](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
        line_ = "race " + race_.name + ": a lap of " + std::to_string(int(course_.line.length() / 39.37f)) + " m, " + std::to_string(course_.gates.size()) + " gates, " + std::to_string(rivals_.size()) + " rivals";
        g.log(line_);
        // They come to the line in the first step: until then the game itself is still putting the player somewhere.
        state_ = State::Waiting;
    }

    void restart(Game& g) override {
        if (problem_ || state_ == State::None || state_ == State::Left) return;
        screen_.reset();
        state_ = State::Waiting, ready_ = true;
        g.story()->settleVisit(false);
        since_ = clock_ = wrong_ = reset_ = lost_ = 0, shown_ = -1, over_ = false;
        const RaceCourse::Start& first = course_.starts[0];
        g.seat(*g.assets().car, first.at, first.yaw);
        for (size_t i = 0; i < rivals_.size(); ++i) {
            const RaceCourse::Start& s = course_.starts[i + 1];
            Game::Car& c = *rivals_[i].car;
            g.solids().near(s.at, 500, c.ground.placed);
            if (!c.vehicle.place(s.at, s.yaw)) c.vehicle.put({axisAngle({0, 0, 1}, s.yaw), s.at});
            c.vehicle.setBoost(1), c.vehicle.takeEvents();
            c.trail.clear(), c.events.clear();
            rivals_[i].driver.moved(), rivals_[i].reset = 0;
        }
        for (size_t i = 0; i < racers_.size(); ++i) {
            Racer& r = racers_[i];
            r.vehicle = vehicle(g, i), r.passed = 0, r.finished = r.bestLap = 0, r.place = int(i) + 1;
            r.along = course_.line.project(r.vehicle->position());
        }
        lapFrom_.assign(racers_.size(), 0), backs_.assign(racers_.size(), {}), last_.clear();
        for (const Racer& r : racers_) last_.push_back(r.vehicle->position());
        for (Crate& c : crates_) c.wait = 0, g.world().setHidden(c.entity, false);
        pilot_.moved();
        light(g, -1);
        g.music(course_.introMusic, false);
        g.hush(kAnnouncer);
        g.voice(course_.announcer, g.playerEye(), kAnnouncer);
    }

    void leave(Game& g) override {
        if (state_ == State::None || !g.story() || g.story()->leaving()) return;
        state_ = State::Left;
        screen_.reset();
        g.hush(kAnnouncer);
        g.story()->endVisit();
        g.log("the race is left");
    }

    void event(Game& g, const Event& e) override {
        if (state_ != State::None && (e.type == Event::Type::Spawned || e.type == Event::Type::LayerOn)) cleared_ = false;
        if (e.type == Event::Type::Signal && e.text == "race pit" && e.other == g.world().player() && state_ == State::Running && reset_ <= 0) back(g, 0);
    }

    void step(Game& g, const GameInput&) override {
        if (state_ == State::None) return;
        if (state_ == State::Left) {
            if (problem_ && g.story() && !g.story()->leaving()) g.tell("This race cannot be run"), g.story()->endVisit();
            return;
        }
        if (!cleared_) cleared_ = true, clear(g);
        if (!ready_) restart(g);
        since_ += kDt, reset_ = std::max(0.0f, reset_ - kDt);
        if (screen_) {
            screen_->step(kDt);
            for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
            if (screen_->closed()) return screen_->again() ? restart(g) : leave(g);
        }
        if (state_ == State::Waiting && since_ > kWait) state_ = State::Countdown, since_ = 0;
        if (state_ == State::Countdown) {
            const int now = int(since_);
            if (now != shown_) {
                shown_ = now;
                light(g, now < 2 ? 0 : now == 2 ? 1 : 2);
                g.sound(now < 3 ? course_.beep : course_.lastBeep, g.playerEye(), uint64_t(g.world().player()));
                if (now >= 3) {
                    state_ = State::Running, since_ = 0;
                    g.music(course_.music, true);
                    g.log("the race has begun");
                }
            }
        }
        if (state_ == State::Running && since_ > 4 && shown_ >= 0) shown_ = -1, light(g, -1);
        if (state_ == State::Running || state_ == State::Over) clock_ += kDt;
        move(g);
        if (state_ == State::Running || state_ == State::Over) {
            gates(g);
            crates(g);
            rank(g);
        }
        if (state_ == State::Over && !screen_ && since_ > kResultAfter) show(g);
    }

    bool drives(Game& g, DriveInput& in) override {
        if (!ready_ || state_ == State::Left) return state_ == State::Left;
        const Vehicle& v = g.car()->vehicle;
        if (state_ == State::Waiting || state_ == State::Countdown) {
            const float throttle = in.throttle;
            in = {};
            in.engine = true, in.handbrake = true, in.throttle = std::max(0.0f, throttle) * 0.01f;
        } else if (state_ == State::Over || self_) {
            // On his way after the finish.
            in = pilot_.step(v, near(g, 0), state_ == State::Over ? 0.6f : 1);
            if (state_ == State::Over) in.boost = false;
            if (pilot_.lost()) back(g, 0), pilot_.moved();
        } else if (in.recover && reset_ <= 0) {
            in.recover = false;
            back(g, 0);
        }
        return true;
    }

    void hud(const Game& g, HudState& h) override {
        if (!ready_ || state_ == State::Left) return;
        const Racer& me = racers_[0];
        const Vehicle& v = *me.vehicle;
        h.race.on = true, h.race.over = state_ == State::Over;
        h.race.laps = kLaps, h.race.lap = std::min(kLaps, me.passed / int(course_.gates.size()) + 1);
        h.race.place = me.place, h.race.racers = int(racers_.size());
        h.race.seconds = me.finished > 0 ? me.finished : clock_, h.race.par = race_.type == RaceDef::Type::TimeTrial ? race_.par : 0;
        h.race.countdown = state_ == State::Countdown ? 3 - std::min(2, int(since_)) : 0;
        h.race.wrongWay = state_ == State::Running && wrong_ > 1.2f;
        h.stuck = state_ == State::Running && (v.stuck() || lost_ > 2);
        h.vehicleWeapon.clear(), h.vehicleWeapons = 0, h.vehicleHealth = h.vehicleMaxHealth = 0, h.repairs = 0;
        h.offer = false;
        raceTexts(h, clean(text_(race_.kind)) + (race_.track.empty() ? "" : ", " + clean(text_(race_.track))), state_ == State::Waiting ? clean(text_(race_.tip)) : "", state_ == State::Running ? clock_ : -1);
        // To the next gate.
        const RaceCourse::Gate& next = course_.gates[size_t(me.passed) % course_.gates.size()];
        h.way = state_ == State::Running;
        const Vec3 at = course_.line.at(me.along + std::min(1100.0f, left(me))).at, d = at - g.view().eye;
        h.wayYaw = std::remainder(std::atan2(d.y, d.x) - g.view().yaw, 2 * kPi);
        h.wayMeters = length(next.at - v.position()) / g.assets().unitsPerMeter;
        h.wayName = size_t(me.passed) % course_.gates.size() + 1 == course_.gates.size() ? (h.race.lap == kLaps ? "Finish" : "Next lap") : "Checkpoint";
    }

    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }
    bool busy() override { return state_ != State::None; }  // it starts over from a save that was made on the way here; once it is over, see Story::settleVisit
    void vehicles(std::vector<Game::Car*>& out) override {
        for (Rival& r : rivals_) out.push_back(r.car.get());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const uint32_t glow = g.assets().effects.glow;
        const Vec3 eye = g.view().eye;
        for (Rival& r : rivals_) {
            const float away = length(r.car->vehicle.position() - eye);
            if (away > 16000) continue;
            r.car->kind->model.draw(r.car->vehicle, ahead, away < 5000, frame);
            if (glow != kNone && away < 9000) r.car->trail.draw(r.car->kind->model, r.car->vehicle, ahead, eye, glow, frame);
        }
    }

private:
    // Tells that somebody has come to it; everything else about races is here.
    class PitLogic : public EntityLogic {
        void activate(World& w, Entity& self, EntityId by) override { w.emit(Event::Type::Signal, self.id, by, "race pit"); }
    };
    // Loads the shape of the gate.
    class GateLogic : public EntityLogic {
        void spawn(World& w, Entity& self) override { w.useClip(self); }
    };
    struct Rival {
        std::unique_ptr<Game::Car> car;
        RaceDriver driver;
        float reset = 0;
    };
    struct Backs {
        float at = -100, along = 0;
        int times = 0;
    };
    struct Crate {
        EntityId entity;
        Vec3 at;
        float wait = 0;
    };

    Vehicle* vehicle(Game& g, size_t racer) { return racer == 0 ? &g.car()->vehicle : &rivals_[racer - 1].car->vehicle; }
    std::vector<const Vehicle*> near(Game& g, size_t racer) {
        std::vector<const Vehicle*> out;
        const Vec3 at = vehicle(g, racer)->position();
        for (size_t i = 0; i < racers_.size(); ++i)
            if (const Vehicle* v = vehicle(g, i); i != racer && lengthSq(v->position() - at) < 900 * 900) out.push_back(v);
        return out;
    }

    // Some races are run where there is war at other times. Nobody shoots at those who race, and no gun tower stands in the
    // middle of the road.
    void clear(Game& g) {
        std::vector<EntityId> gone;
        for (const Entity& e : g.world().entities()) {
            if (!e.active) continue;
            if (e.className == "idTowerTurret") {
                if (const Entity* man = g.world().find(e.fields.text("towerGunner"))) gone.push_back(man->id);
            } else if (e.className != "idVehicleAI" && ((e.className != "idAI2" && e.className != "idTurretGunner") || isFriendly(e) || !hostileToPlayer(*g.assets().decls, e.fields))) {
                continue;
            }
            gone.push_back(e.id);
        }
        for (const EntityId id : gone) g.world().remove(id);
        if (!gone.empty()) g.log(std::to_string(gone.size()) + " others are kept off the track");
    }

    void light(Game& g, int which) {
        for (int i = 0; i < 3; ++i)
            if (course_.lights[i] != kNoEntity) g.world().setHidden(course_.lights[i], i != which);
    }

    // Units to the next gate.
    float left(const Racer& r) const {
        const RaceCourse::Gate& next = course_.gates[size_t(r.passed) % course_.gates.size()];
        float d = std::fmod(next.along - r.along, course_.line.length());
        if (d < 0) d += course_.line.length();
        // Just past it by the line, but not through it yet.
        return d > course_.line.length() * 0.75f ? 0 : d;
    }
    // One number for how far everybody is.
    float progress(const Racer& r) const {
        const int gates = int(course_.gates.size()), k = r.passed % gates;
        // Between the last gate and the next one.
        const float from = course_.gates[size_t((k + gates - 1) % gates)].along;
        float whole = std::fmod(course_.gates[size_t(k)].along - from, course_.line.length());
        if (whole <= 0) whole += course_.line.length();
        return float(r.passed) + (r.passed == 0 && left(r) == 0 ? 0 : clampf(1 - left(r) / whole, 0, 0.999f));
    }

    // Back onto the road, where he was last.
    void back(Game& g, size_t racer) {
        Racer& r = racers_[racer];
        const RaceLine& line = racer == 0 ? course_.line : rivals_[racer - 1].driver.line();
        float s = racer == 0 ? r.along : rivals_[racer - 1].driver.along();
        // Not for the first time here: with a longer run-up, as at the foot of a steep slope.
        Backs& b = backs_[racer];
        b.times = clock_ - b.at < 14 && std::fabs(std::remainder(s - b.along, line.length())) < 2200 ? b.times + 1 : 0;
        b.at = clock_, b.along = s;
        s -= 700 * float(std::min(b.times, 4));
        Vehicle& v = *vehicle(g, racer);
        // Not on top of somebody.
        RaceLine::Place p = line.at(s);
        for (int i = 0; i < 6; ++i) {
            bool taken = false;
            for (size_t k = 0; k < racers_.size(); ++k) taken |= k != racer && length(vehicle(g, k)->position() - p.at) < 200;
            if (!taken) break;
            p = line.at(s - 220 * float(i + 1));
        }
        const float yaw = std::atan2(p.ahead.y, p.ahead.x);
        if (!v.place(p.at + Vec3{0, 0, 30}, yaw)) v.put({axisAngle({0, 0, 1}, yaw), p.at + Vec3{0, 0, 40}});
        v.shove(v.middle(), p.ahead * kResetSpeed);
        last_[racer] = v.position();
        if (racer == 0) reset_ = 1.5f, lost_ = 0, g.car()->camera.reset(v), g.car()->trail.clear(), pilot_.moved();
        else rivals_[racer - 1].driver.moved(), rivals_[racer - 1].reset = 0;
        g.log((racer == 0 ? std::string("the player") : r.name) + " is put back on the road, " + std::to_string(int(s)) + " along");
    }
    bool offRoad(const Racer& r) const {
        const RaceLine::Place p = course_.line.at(r.along);
        const Vec3 d = r.vehicle->position() - p.at;
        return d.z < -kPitDepth || flat(d) > kFarOff;
    }

    void move(Game& g) {
        const bool go = state_ == State::Running || state_ == State::Over;
        const float mine = progress(racers_[0]);
        for (size_t i = 0; i < rivals_.size(); ++i) {
            Rival& r = rivals_[i];
            Racer& who = racers_[i + 1];
            Vehicle& v = r.car->vehicle;
            if ((ticks_ + i) % 10 == 0) g.solids().near(v.position(), 700, r.car->ground.placed);
            DriveInput in;
            in.engine = true, in.handbrake = !go;
            if (go) {
                // In units of road, near enough.
                const float lead = (progress(who) - mine) * course_.line.length() / float(course_.gates.size());
                const float pace = state_ == State::Over && who.finished > 0 ? 0.7f : lead > 0 ? 1 - kWaits * std::min(1.0f, lead / kGap) : 1 + kHurries * std::min(1.0f, -lead / kGap);
                in = r.driver.step(v, near(g, i + 1), pace);
            }
            v.step(in);
            for (const VehicleEvent& e : v.takeEvents())
                if (r.car->events.size() < 32) r.car->events.push_back(e);
            r.car->trail.step(v);
            r.reset = offRoad(who) ? r.reset + kDt : 0;
            if (r.driver.lost() || r.reset > 1.5f) back(g, i + 1);
        }
        ++ticks_;
        Collision hit;
        for (size_t a = 0; a < racers_.size(); ++a)
            for (size_t b = a + 1; b < racers_.size(); ++b)
                if (collide(*vehicle(g, a), *vehicle(g, b), 1, 1, hit) && hit.speed > 120 && ticks_ - crash_ > 12) {
                    crash_ = ticks_;
                    g.sound(vehicle(g, a)->spec().sounds.crash, hit.at);
                }
        Racer& me = racers_[0];
        const Vehicle& v = *me.vehicle;
        const RaceLine::Place p = course_.line.at(me.along);
        if (state_ != State::Running) return;
        wrong_ = dot(v.velocity(), p.ahead) < -150 ? wrong_ + kDt : 0;
        lost_ = flat(v.position() - p.at) > 900 || offRoad(me) ? lost_ + kDt : 0;
        if (offRoad(me) && lost_ > 2.5f && v.groundedWheels() > 0) back(g, 0);
    }

    void gates(Game& g) {
        for (size_t i = 0; i < racers_.size(); ++i) {
            Racer& r = racers_[i];
            const Vec3 at = r.vehicle->position(), from = std::exchange(last_[i], at);
            r.along = course_.line.project(at, r.along, 1600);
            if (r.finished > 0 || length(at - from) > 400) continue;
            const size_t next = size_t(r.passed) % course_.gates.size();
            if (!course_.passes(g.world(), next, from, at)) continue;
            // The finish is where they stand at the start; no shape is so long that one could be in two at once.
            ++r.passed;
            r.along = course_.gates[next].along;
            if (next + 1 < course_.gates.size()) {
                if (i == 0) g.log("gate " + std::to_string(next + 1));
                continue;
            }
            const float lap = clock_ - lapFrom_[i];
            lapFrom_[i] = clock_;
            if (r.bestLap <= 0 || lap < r.bestLap) r.bestLap = lap;
            char text[48];
            std::snprintf(text, sizeof text, "lap %d in %.2f s", r.passed / int(course_.gates.size()), double(lap));
            g.log((i == 0 ? std::string("the player") : r.name) + ": " + text);
            if (r.passed < kLaps * int(course_.gates.size())) {
                if (i == 0) g.sound(course_.beep, g.playerEye(), uint64_t(g.world().player()));
                continue;
            }
            r.finished = std::max(clock_, kDt);
            if (i == 0) finish(g);
        }
    }

    void rank(Game&) {
        if (over_) return;
        // Of two that are just as far, as at a gate, one is still first.
        const auto ahead = [&](const Racer& a, const Racer& b) {
            const float x = progress(a), y = progress(b);
            return x > y || (x == y && &a < &b);
        };
        for (Racer& r : racers_) {
            r.place = 1;
            for (const Racer& o : racers_) {
                if (&o == &r) continue;
                const bool before = r.finished > 0 || o.finished > 0 ? o.finished > 0 && (r.finished <= 0 || o.finished < r.finished || (o.finished == r.finished && &o < &r)) : ahead(o, r);
                r.place += before;
            }
        }
    }

    void finish(Game& g) {
        rank(g);
        over_ = true;
        Racer& me = racers_[0];
        if (race_.type == RaceDef::Type::TimeTrial && race_.par > 0) me.place = me.finished <= race_.par ? 1 : me.finished <= race_.par * kSecond ? 2 : me.finished <= race_.par * kThird ? 3 : 4;
        state_ = State::Over, since_ = 0;
        pilot_.moved();
        g.sound(course_.endSound, g.playerEye(), uint64_t(g.world().player()));
        // At once, so that nothing is lost whatever comes next.
        won_.clear();
        for (const RaceDef::Prize& p : race_.prizes)
            if (me.place == 1 && g.story()->count(p.item) == 0) won_.push_back(p.item);
        g.story()->raceOver(race_.name, me.place, &g.world());
        if (me.place == 1) g.deed("won/" + race_.name);
        g.story()->settleVisit(true);
        g.wishSave();
        g.log("the race is over: place " + std::to_string(me.place));
    }

    void show(Game& g) {
        const Racer& me = racers_[0];
        RaceResult r;
        r.track = text_(race_.track), r.kind = text_(race_.kind);
        r.trial = race_.type == RaceDef::Type::TimeTrial;
        r.place = me.place, r.seconds = me.finished, r.par = race_.par, r.bestLap = me.bestLap;
        r.certificates = me.place <= 3 ? race_.certificates[me.place - 1] : 0;
        r.haveCertificates = g.inventory().count(race_.certificate);
        for (const std::string& item : won_)
            for (const Game::Thing& t : g.things())
                if (t.item == item) r.prizes.push_back(t.name);
        if (r.prizes.size() < won_.size())
            for (const std::string& item : won_)
                if (const Field* d = findGoods(*g.assets().decls, item)) r.prizes.push_back(text_(d->text("displayName")));
        std::sort(r.prizes.begin(), r.prizes.end());
        r.prizes.erase(std::unique(r.prizes.begin(), r.prizes.end()), r.prizes.end());
        std::vector<const Racer*> order;
        for (const Racer& o : racers_) order.push_back(&o);
        std::sort(order.begin(), order.end(), [](const Racer* a, const Racer* b) { return a->place < b->place; });
        if (!r.trial)
            for (const Racer* o : order) r.field.push_back({o->name.empty() ? "You" : o->name, o->finished, o->name.empty()});
        screen_ = std::make_unique<ResultScreen>(std::move(r));
        g.log("screen opened");
    }

    State state_ = State::None;
    bool problem_ = false, ready_ = false, self_ = false, over_ = false, cleared_ = false;
    RaceDef race_;
    RaceCourse course_;
    std::string line_;
    std::vector<Rival> rivals_;
    std::vector<Racer> racers_;
    std::vector<Crate> crates_;
    std::vector<Backs> backs_;
    std::vector<float> lapFrom_;
    std::vector<Vec3> last_;
    std::vector<std::string> won_;
    RaceDriver pilot_;
    TextSource text_;
    float since_ = 0, clock_ = 0, wrong_ = 0, reset_ = 0, lost_ = 0;
    int shown_ = -1;
    uint64_t ticks_ = 0, crash_ = 0;
    std::unique_ptr<ResultScreen> screen_;

    void crates(Game& g) {
        for (Crate& c : crates_) {
            if (c.wait > 0) {
                if ((c.wait -= kDt) <= 0) g.world().setHidden(c.entity, false);
                continue;
            }
            for (size_t i = 0; i < racers_.size(); ++i) {
                Vehicle& v = *vehicle(g, i);
                if (lengthSq(v.position() - c.at) > kCrateReach * kCrateReach) continue;
                v.setBoost(1);
                c.wait = kCrateBack;
                const Entity* e = g.world().get(c.entity);
                if (e) g.sound(e->fields.text("sound_pickup"), i == 0 ? g.playerEye() : c.at);
                g.world().setHidden(c.entity, true);
                if (i == 0) g.log("boost crate");
                break;
            }
        }
    }
};

}  // namespace

std::unique_ptr<GamePart> makeRacePart() { return std::make_unique<RacePart>(); }

}  // namespace rage::game
