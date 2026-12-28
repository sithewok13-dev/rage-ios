// Stanley's deliveries, "idVehicleEncounter_StanleyExpress": in a borrowed vehicle to a number of mailboxes, each of
// which counts as soon as one drives through its place ("idProp_GameStateInt"), before the time is up. The job itself
// brings the player here and is done once all of them count; see story/job_trip.h.
//
// Guesses: the countdown, that the arrow leads the shortest way round, and what a mailbox looks like from afar.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

#include "engine/game/play/car_combat.h"
#include "engine/game/play/part.h"
#include "engine/game/play/run_clock.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kCount = 3, kAfterwards = 4, kLieFor = 1.5f, kLongest = 3600;  // seconds
constexpr float kSeen = 14000;  // units from which a place glows
constexpr uint64_t kSound = uint64_t(1) << 52;
constexpr const char* kTown = "game/wasteland1/wellspring", *kTownSpot = "player_start_stanley";

struct Mailbox {
    EntityId entity;
    std::string counts;  // the gamestateint
    Vec3 at;             // of the bottom
    float radius, height;
    bool holds(Vec3 p) const { return std::hypot(p.x - at.x, p.y - at.y) < radius && p.z > at.z && p.z < at.z + height; }
};

// Before the start and after a failure.
class RunScreen : public Screen {
public:
    std::string title, text, yes, no;
    float count = 0;  // above 0: the countdown is on
    std::string chosen;

    bool pauses() const override { return true; }
    bool moving() const override { return count > 0; }
    bool closable() const override { return false; }
    Page page(const ScreenSize& s) override {
        Page p;
        const float width = std::min(440.0f, s.width - s.left - s.right - 32), x = (s.width - width) / 2;
        if (count > 0) {
            p.widgets.push_back(textAt("count", {x, s.height / 2 - 60, width, 100}, std::to_string(int(std::ceil(count))), 80, 2, Widget::Tone::Accent, 0));
            return finish(std::move(p), "count");
        }
        const float height = 230, y = std::max(s.top + 8, (s.height - height) / 2);
        Widget card;
        card.kind = Widget::Kind::Card, card.id = "card", card.at = {x, y, width, height};
        p.widgets.push_back(card);
        p.widgets.push_back(textAt("title", {x + 20, y + 16, width - 40, 32}, title, 22, 2));
        p.widgets.push_back(textAt("text", {x + 20, y + 54, width - 40, 100}, text, 15, 0, Widget::Tone::Dim, -1, 5));
        const float each = (width - 52) / 2;
        p.widgets.push_back(buttonAt("no", {x + 20, y + height - 62, each, 46}, no, "B", true, Widget::Tone::Dim));
        p.widgets.push_back(buttonAt("yes", {x + 32 + each, y + height - 62, each, 46}, yes, "A"));
        return finish(std::move(p), "yes");
    }

protected:
    void pressed(const std::string& id) override {
        if (count <= 0 && (id == "yes" || id == "no")) chosen = id;
    }
    bool shortcut(PadKey k) override {
        if (k != PadKey::B) return false;
        return pressed("no"), true;
    }
};

class StanleyPart : public GamePart {
public:
    const char* name() const override { return "stanley"; }

    void begin(Game& g) override {
        const JobTrip* trip = g.story() ? g.story()->trip() : nullptr;
        if (!trip) return;
        for (const Entity& e : g.world().entities())
            if (e.className == "idVehicleEncounter_StanleyExpress" && e.present() && sameName(e.fields.text("stanleyExpressJob"), trip->job)) self_ = e.id;
        const Entity* e = g.world().get(self_);
        if (!e) return;
        job_ = trip->job;
        time_ = clampf(float(e->fields.number("runTime", 120000)) / 1000, 1, kLongest);
        beep_ = e->fields.text("stanleySounds.countdownBeep"), go_ = e->fields.text("stanleySounds.countdownBeepEnd"), music_ = e->fields.text("inraceMusic");
        const Field* job = g.assets().decls->find("job", job_);
        what_ = job ? g.assets().strings.get(job->text("edit.jobStanleyObjId")) : "";
        for (const Entity& b : g.world().entities()) {
            const std::string counts = lowerName(b.fields.text("gameStateInt"));
            if (b.className != "idProp_GameStateInt" || !b.active || counts.empty()) continue;
            const Vec3 size = b.fields.vector("clipModelInfo.size", {500, 500, 400}), off = b.fields.vector("clipModelInfo.offset", {});
            boxes_.push_back({b.id, counts, b.origin + off, std::max(50.0f, size.x / 2), std::max(50.0f, size.z)});
        }
        vehicle_ = lowerName(e->fields.text("missionVehicle"));
        // Who leaves while he is asked, or before the start, is asked again: he has not been anywhere yet.
        if (known_ && (state_ == State::Ask || state_ == State::Count)) state_ = State::Ask;
        else if (known_) {
            known_ = g.lend(vehicle_, at_, yaw_);
            if (state_ == State::Run) music(g);
            if (state_ == State::Lost) ask(g);
        }
    }

    void step(Game& g, const GameInput&) override {
        if (self_ == kNoEntity) return;
        if (state_ == State::Ask && !screen_) {  // he only just came
            set(g);
            ask(g);
            return;
        }
        if (const Game::Car* car = g.car()) at_ = car->vehicle.position(), yaw_ = car->vehicle.yaw();
        const JobState job = g.world().jobs().state(job_);
        if (state_ == State::Run) {
            const bool late = !clock_.step(kStep);
            down_ = g.playerAlive() ? 0 : down_ + kStep;
            if (g.playerAlive()) collect(g);
            const bool all = std::all_of(boxes_.begin(), boxes_.end(), [&](const Mailbox& b) { return counted(g, b); });
            if (job == JobState::Completed || job == JobState::ReadyToTurnIn) over(g);
            else if (!all && (late || down_ > kLieFor)) lose(g);
        } else if (state_ == State::Won && (wait_ -= kStep) <= 0) {
            state_ = State::Gone;
            toTown(g);
        }
        for (const Mailbox& b : boxes_)
            if (g.world().tick() % 8 == 0 && !counted(g, b) && lengthSq(b.at - g.playerFeet()) < kSeen * kSeen)
                for (int i = 0; i < 4; ++i) g.glow(b.at + Vec3{0, 0, b.height * (0.75f + 0.3f * float(i))}, 130, {1, 0.75f, 0.2f, 0.7f}, 0.3f);
        note_.clear();
        if (state_ != State::Run) return;
        g.hasMusic(1);
        const long done = std::count_if(boxes_.begin(), boxes_.end(), [&](const Mailbox& b) { return counted(g, b); });
        const int left = int(std::ceil(clock_.left()));
        char text[64];
        std::snprintf(text, sizeof text, "%d:%02d   %ld / %zu", left / 60, left % 60, done, boxes_.size());
        note_ = text + (what_.empty() ? what_ : "   " + what_);
    }

    bool holds(Game& g) override {
        if (!screen_) return false;
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye(), kSound);
        if (state_ == State::Count) {
            const int before = int(std::ceil(screen_->count));
            screen_->count -= kStep;
            const int now = int(std::ceil(screen_->count));
            if (now > 0) {
                if (now != before) g.sound(beep_, g.playerEye(), kSound);
                return true;
            }
            g.sound(go_, g.playerEye(), kSound);
            screen_.reset();
            state_ = State::Run;
            music(g);
            g.log("stanley: off");
            return false;
        }
        if (screen_->chosen.empty()) return true;
        const bool again = screen_->chosen == "yes", lost = state_ == State::Lost;
        screen_->chosen.clear();
        if (!g.playerAlive()) g.respawn();
        if (!again) {
            screen_.reset();
            state_ = State::Gone;
            g.world().applyJob(job_, JobState::Failed);
            toTown(g);
            return false;
        }
        if (lost) set(g);
        state_ = State::Count, screen_->count = kCount + kStep / 2;
        g.sound(beep_, g.playerEye(), kSound);
        return true;
    }
    Screen* screen() override { return screen_.get(); }
    std::string note() override { return note_; }

    bool goal(Game& g, Vec3& to) override {
        if (self_ == kNoEntity) return false;
        if (next_ >= boxes_.size() || counted(g, boxes_[next_])) next_ = best(g);
        if (next_ >= boxes_.size()) return false;
        to = boxes_[next_].at + Vec3{0, 0, boxes_[next_].height * 0.75f};
        return true;
    }

    bool hurries() const override { return true; }

    // However he leaves, the rounds that came with the vehicle stay in it.
    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::LevelTransition && self_ != kNoEntity) load(g, false), g.silence(kSound + 1);
    }

    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (version != 1) io.fail();
        bool here = self_ != kNoEntity;
        io.io(here);
        if (!here || io.failed()) return;
        StateIo* const p = &io;
        p->enumeration(state_, State::Gone), clock_.state(io), p->io(wait_), p->io(at_), p->io(yaw_);
        p->map(own_, [&](int& n) { p->io(n); });
        if (io.reading()) known_ = !io.failed();
    }

private:
    enum class State : uint8_t { Ask, Count, Run, Won, Lost, Gone };

    static bool counted(Game& g, const Mailbox& b) { return g.story()->gameState(b.counts) != 0; }

    // Everything as at the beginning.
    void set(Game& g) {
        for (const Mailbox& b : boxes_) g.story()->setGameState(b.counts, 0), g.world().setHidden(b.entity, false);
        const Entity& from = start(g);
        if (!g.lend(vehicle_, from.origin, std::atan2(from.axis.x.y, from.axis.x.x))) g.log("stanley: there is no vehicle " + vehicle_);
        if (CarCombat* cars = CarCombat::of(g)) cars->renew();
        load(g, true);
        clock_.start(time_), down_ = 0, next_ = boxes_.size();
    }

    const Entity& start(Game& g) const {
        const Entity* spot = g.world().find(g.story()->spot());
        return spot && spot->className == "idPlayerStart" ? *spot : *g.world().get(self_);
    }

    // Whether that way leads over an edge somewhere: only a driver who knows it is fast enough there.
    bool leaps(Game& g) {
        Vec3 from = start(g).origin;
        std::vector<size_t> left;
        for (size_t i = 0; i < boxes_.size(); ++i) left.push_back(i);
        while (!left.empty()) {
            const size_t to = best(g, from, left);
            const RoadNetwork& roads = g.assets().roads;
            if (WayGuide::effort(roads, from, boxes_[to].at, true, {}, true) < WayGuide::effort(roads, from, boxes_[to].at, true) - 1) return true;
            from = boxes_[to].at, left.erase(std::find(left.begin(), left.end(), to));
        }
        return false;
    }

    // The first of those left on the shortest way through all of them.
    size_t best(Game& g) {
        std::vector<size_t> left;
        for (size_t i = 0; i < boxes_.size(); ++i)
            if (!counted(g, boxes_[i])) left.push_back(i);
        return best(g, g.playerFeet(), std::move(left));
    }
    size_t best(Game& g, Vec3 at, std::vector<size_t> left) {
        if (left.size() > 7) left.resize(7);
        if (left.size() < 2) return left.empty() ? boxes_.size() : left[0];
        const auto effort = [&](Vec3 a, Vec3 b) { return WayGuide::effort(g.assets().roads, a, b, true, {}, true); };
        if (between_.empty())
            for (const Mailbox& a : boxes_)
                for (const Mailbox& b : boxes_) between_.push_back(&a == &b ? 0 : effort(a.at, b.at));
        std::vector<float> from(boxes_.size());
        for (const size_t i : left) from[i] = effort(at, boxes_[i].at);
        size_t first = left[0];
        float least = FLT_MAX;
        do {
            float all = from[left[0]];
            for (size_t k = 1; k < left.size() && all < least; ++k) all += between_[left[k - 1] * boxes_.size() + left[k]];
            if (all < least) least = all, first = left[0];
        } while (std::next_permutation(left.begin(), left.end()));
        return first;
    }

    // The rounds that belong to the vehicle; `on` false: as many as he had before.
    void load(Game& g, bool on) {
        const Field* def = g.assets().decls->entityDef(vehicle_);
        if (!def) return;
        for (const Field* f : def->list("edit.startingInventory")) {
            const std::string item = lowerName(f->text("inventoryDecl"));
            if (item.compare(0, 5, "ammo/") != 0) continue;
            const int has = g.inventory().count(item);
            if (on) own_.emplace(item, has);
            const auto before = own_.find(item);
            if (before == own_.end()) continue;
            const int want = on ? std::max(before->second, int(clampf(float(f->number("count", 1)), 0, 1000))) : before->second;
            if (has > want) g.spend(item, has - want);
            else if (has < want) g.give(item, want - has, true);
        }
        if (!on) own_.clear();
    }

    void collect(Game& g) {
        const Vec3 at = g.driving() ? g.car()->vehicle.middle() : g.playerFeet() + Vec3{0, 0, 40};
        for (const Mailbox& b : boxes_) {
            if (counted(g, b) || !b.holds(at)) continue;
            g.story()->setGameState(b.counts, 1);
            const Entity* e = g.world().get(b.entity);
            if (e) g.sound(e->fields.text("sound_pickup"), g.playerEye(), kSound);
            g.world().setHidden(b.entity, true);
            g.log("stanley: " + b.counts + " with " + std::to_string(int(clock_.checkpoint())) + " s left");
        }
    }

    void over(Game& g) {
        state_ = State::Won, wait_ = kAfterwards;
        g.silence(kSound + 1);
        g.log("stanley: done with " + std::to_string(int(clock_.finish())) + " s left");
    }

    void lose(Game& g) {
        state_ = State::Lost;
        g.silence(kSound + 1);
        g.log("stanley: lost");
        ask(g);
    }

    void ask(Game& g) {
        const Entity* e = g.world().get(self_);
        const auto text = [&](const std::string& key, const char* otherwise) { return key.empty() ? std::string(otherwise) : g.assets().strings.get(key, otherwise); };
        const Field* job = g.assets().decls->find("job", job_);
        const Field* about = g.assets().decls->find("tutorialevent", e->fields.text("tutorialEvent"));
        screen_ = std::make_unique<RunScreen>();
        screen_->no = text(e->fields.text("toTownString"), "To town");
        if (state_ == State::Lost) {
            screen_->title = text(e->fields.text("failureString"), "Failed");
            screen_->text = text(job ? job->text("edit.jobNameId") : "", "");
            screen_->yes = text(e->fields.text("retryString"), "Retry");
        } else {
            state_ = State::Ask;
            screen_->title = text(job ? job->text("edit.jobNameId") : "", "Delivery");
            screen_->text = text(about ? about->text("edit.bodyText") : "", "");
            screen_->yes = "Start";
        }
        if (leaps(g)) screen_->text += std::string(screen_->text.empty() ? "" : "\n\n") + "The arrow leads over a jump. Drive fast there.";
    }

    void music(Game& g) {
        if (!music_.empty()) g.sound({SoundCue::Kind::Play, music_, {}, false, kSound + 1, {}, true});
    }

    void toTown(Game& g) { g.world().emit(Event::Type::LevelTransition, g.world().player(), kNoEntity, kTown, kTownSpot); }

    EntityId self_ = kNoEntity;
    std::string job_, vehicle_, beep_, go_, music_, what_, note_;
    std::vector<Mailbox> boxes_;
    std::unique_ptr<RunScreen> screen_;
    State state_ = State::Ask;
    RunClock clock_;
    float time_ = 0, wait_ = 0, down_ = 0, yaw_ = 0;
    Vec3 at_;
    size_t next_ = SIZE_MAX;
    bool known_ = false;
    std::vector<float> between_;      // the effort from each mailbox to each
    std::map<std::string, int> own_;  // rounds that he had of those that the vehicle brings
};

}  // namespace

std::unique_ptr<GamePart> makeStanleyPart() { return std::make_unique<StanleyPart>(); }

}  // namespace rage::game
