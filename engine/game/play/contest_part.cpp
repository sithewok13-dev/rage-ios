// A contest in its own level, Mutant Bash TV: while it goes on there are its clock, its prizes and its cards between the rounds. What happens in the arenas is the level's own script.
#include <algorithm>
#include <map>

#include "engine/game/play/deeds.h"
#include "engine/game/play/contest.h"
#include "engine/game/play/part.h"
#include "engine/game/world/contest.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr const char* kDollars = "inventory/currency/currency_unit";
constexpr const char* kRoundSound = "gui/hud/bashtv/phasecomplete";
constexpr const char* kEndSound = "gui/hud/bashtv/areacomplete";
constexpr float kLieDead = 2.5f;  // until he who lost is out again
constexpr float kFastest = 900;   // that he is thrown; inches per second

// The way through Mutant Bash TV: its triggers and gates, and how many rounds are over before each is the next. The level
// itself shows it only here and there.
constexpr struct Stop {
    const char* name;
    int rounds;
} kWay[] = {{"triggers_trigger_5", 0}, {"triggers_trigger_3", 0}, {"triggers_trigger_6", 0},
            {"triggers_trigger_31", 1}, {"triggers_trigger_8", 1}, {"a2doorgate", 2}, {"broomstart_trigger", 2},
            {"triggers_trigger_24", 3}, {"triggers_trigger_13", 3}, {"triggers_trigger_30", 5}, {"triggers_trigger_27", 5},
            {"triggers_trigger_32", 5}, {"triggers_trigger_7", 5}},
  kHome[] = {{"triggers_trigger_28", 0}, {"triggers_trigger_18", 0}};  // once it is won: over the stage and out

class ContestPart : public GamePart {
public:
    const char* name() const override { return "contest"; }

    void begin(Game& g) override {
        text_ = [&a = g.assets()](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
        for (const Entity& e : g.world().entities()) {
            if (e.active && e.className == "idBashTVEncounter") job_ = lowerName(e.fields.text("bashTvJob"));
        }
        if (const Field* d = job_.empty() ? nullptr : g.assets().decls->find("job", job_))
            for (const Field* c : d->list("edit.completion"))
                if (goal_.empty()) goal_ = text_(c->text("triggerMessage"));
        lead(g, kWay);
        // Only in the very level that was saved, and not when he comes here for another try.
        if (!job_.empty() && g.world().resumed() && was_ && was_->job == job_) {
            contest_ = std::move(was_->contest), brought_ = std::move(was_->brought), earned_ = was_->earned;
            if ((home_ = was_->home)) lead(g, kHome);
            way_.goOnAfter(was_->passed);
        } else if (!job_.empty()) {
            brought_ = usedUp(g.inventory().state(), -1);
        }
        was_.reset();
    }

    bool contest() const override { return !job_.empty(); }

    // A show bars the story: whoever has lost it again and again gets on in the end, as in a place where one falls. Guess.
    float eases(Game& g) override {
        const int lost = g.story() ? g.story()->gameState(Game::kLostShows) : 0;
        return lost < Game::kManyLostShows ? 1 : std::max(0.5f, std::pow(0.8f, float(std::min(lost, 100) - Game::kManyLostShows + 1)));
    }

    bool goal(Game& g, Vec3& to) override {
        shows_ = true, left_ = kNoEntity;
        if (job_.empty()) return false;
        // A round lasts until the last one has fallen, and he may be where neither sees the other.
        if (const Bandit* b = contest_.running() && quiet_ > kQuiet ? nearest(g) : nullptr) return left_ = b->entity(), to = b->feet(), true;
        if (!home_ && g.world().jobs().state(job_) == JobState::ReadyToTurnIn) home_ = true, lead(g, kHome);
        if (way_.done()) return false;
        const auto& r = contest_.rounds();
        const Vec3* next = way_.next(g.playerFeet(), int(std::count_if(r.begin(), r.end(), [](const Contest::Round& x) { return x.paid; })));
        if (way_.done()) return false;
        shows_ = next && !contest_.running();
        to = shows_ ? *next : g.playerFeet();
        return true;
    }

    void event(Game& g, const Event& e) override {
        World& w = g.world();
        const Entity* self = w.get(e.entity);
        const bool starts = e.type == Event::Type::Signal && e.text == "contest start";
        if (e.type == Event::Type::Damaged || starts) quiet_ = 0;
        if (starts || (e.type == Event::Type::Damaged && e.other == w.player() && e.entity != w.player())) dry_ = 0;
        if (e.type == Event::Type::Died && e.entity == w.player()) {
            shut();
            if (g.story() && g.story()->trip() && !job_.empty()) lost_ = kLieDead;
        } else if (e.type == Event::Type::JobChanged && !job_.empty() && sameName(e.text, job_) && e.text2 == jobStateName(JobState::ReadyToTurnIn)) {
            if (Story* s = g.story()) s->setGameState(Game::kLostShows, 0);
        } else if (e.type == Event::Type::Signal && self && e.text == "knock") {
            knock(g, *self, e.text2);
        } else if (e.type == Event::Type::Signal && self && e.text == "show gui") {
            owed_ = {e.entity, e.text2};
            if (g.playerAlive()) asked(g);
        } else if (e.type == Event::Type::Signal && self && e.text.rfind("contest ", 0) == 0) {
            const Field& f = self->fields;
            if (e.text == "contest start") {
                contest_.start(f.text("phaseName"), f.boolean("actuallyTime", true) ? float(f.number("parTime")) * 60 : 0, int(clampf(float(f.number("cashPerScore")), 0, 1000)), int(clampf(float(f.number("numPhases")), 0, 99)), f.text("continueTarget"));
                if (g.mercy() < 1 && contest_.rounds().size() == 1) g.message({}, "The mutants now hit you less hard", 4);
                g.log("contest: round " + std::to_string(contest_.rounds().size()) + " " + text_(f.text("phaseName")));
            } else if (e.text == "contest stop") {
                contest_.stop();
            } else if (e.text == "contest score") {
                contest_.scored();
            } else if (e.text == "contest money") {
                contest_.prize(int(clampf(e.value, 0, 10000)));
                if (contest_.begun() && contest_.rounds().back().paid) pay(g);  // found after the round was over
            }
        }
    }

    void step(Game& g, const GameInput&) override {
        contest_.tick(kDt);
        const Game::Aim aim = g.aim();
        contest_.aimed(aim.shots - aim_.shots, aim.hits - aim_.hits), aim_ = aim;
        quiet_ += kDt;
        // Some of them throw from a ledge that nobody gets up to, and the gates stay shut until they have fallen.
        if ((dry_ += kDt) > kDry) dry_ = 0, contest_.running() && g.playerAlive() && nearest(g) && g.lastMagazine();
        if (const Bandit* b = left_ == kNoEntity ? nullptr : g.banditAt(left_)) leftIs_ = g.whereIs(*b);
        // Not while he may still get up again, and not if he did.
        if (lost_ > 0 && !g.rising() && g.playerAlive()) lost_ = 0;
        // The last one of a round may fall while he lies there himself, and the round does not go on without its card.
        if (owed_.first != kNoEntity && !screen_ && g.playerAlive()) asked(g);
        if (lost_ > 0 && !g.rising() && (lost_ -= kDt) <= 0) {
            lost_ = 0;
            // Once it is won, nobody loses it any more on the way out.
            if (g.world().jobs().state(job_) != JobState::Accepted) return g.respawn();
            owed_ = {kNoEntity, {}};
            // He keeps what the rounds before brought him. That the job is lost takes him home, see Story::trip.
            g.world().applyJob(job_, JobState::Failed);
            if (Story* s = g.story()) s->setGameState(Game::kLostShows, std::min(s->gameState(Game::kLostShows) + 1, 1000));
            g.respawn();
            // What he shot is given back, or each new try would be harder than the one before. What he picked up there stays
            // there, or it would pay to lose.
            std::map<std::string, int> more = brought_;
            for (const auto& [item, n] : usedUp(g.inventory().state(), g.hud().clip)) more[item] -= n;
            for (const auto& [item, n] : more) {
                if (n > 0) g.give(item, n, true);
                if (const int extra = std::min(-n, g.inventory().count(item)); extra > 0) g.spend(item, extra);
            }
            g.log("contest: lost");
        }
    }

    bool holds(Game& g) override {
        if (!screen_) return false;
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
        if (!screen_->closed()) return true;
        screen_.reset();
        owed_ = {kNoEntity, {}};
        g.log("screen closed");
        std::function<void(Game&)> then = std::exchange(then_, nullptr);
        if (then) then(g);
        return screen_ != nullptr;
    }
    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }

    void hud(const Game&, HudState& h) override {
        if (job_.empty()) return;
        const std::string line = contest_.line(text_);
        if (h.way && left_ != kNoEntity) h.wayName = leftIs_;
        h.objective = line.empty() ? goal_ : line, h.way = h.way && shows_ && !h.dead;
    }
    // Nothing is saved on the way there, nor in the middle of it: whoever falls starts over from the entrance. But the app may
    // be put away between the rounds. A card holds what is still to be paid, and what goes on after it.
    bool busy() override { return lost_ > 0 || screen_ || !job_.empty(); }
    bool mayLeave() override { return lost_ <= 0 && !screen_ && owed_.first == kNoEntity && !contest_.running(); }

    void state(StateIo& io) override {
        if (!io.reading() && job_.empty() && !was_) return;
        Was w;
        if (!io.reading()) w = was_ ? *was_ : Was{job_, contest_, brought_, earned_, home_, uint32_t(way_.passed())};
        uint8_t layout = 2;  // 1: without how often he hit
        io.io(layout);
        if (layout < 1 || layout > 2) return io.fail();
        io.io(w.job), w.contest.io(io, layout >= 2), io.map(w.brought, [&](int& n) { io.io(n); }), io.io(w.earned), io.io(w.home), io.io(w.passed);
        if (io.reading() && !io.failed()) w.earned = std::clamp(w.earned, 0, 10000000), was_ = std::move(w);
    }

    bool wakes() override { return lost_ > 0; }

private:
    static constexpr float kQuiet = 30, kDry = 30;
    static const Bandit* nearest(Game& g) {
        const Bandit* best = nullptr;
        float least = 1e9f;
        for (const auto& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || !b->quarry()) continue;
            if (const float d = length(b->feet() - g.playerFeet()); d < least) least = d, best = b.get();
        }
        return best;
    }

    // All that a fight uses up, the rounds in the guns included. `clip`: in the one in his hands, if that is not kept count of.
    static std::map<std::string, int> usedUp(const Inventory::State& s, int clip) {
        std::map<std::string, int> out;
        for (const auto& [item, n] : s.items)
            if (n > 0 && (isAmmo(item) || isThrowable(item) || isBandage(item))) out[item] = n;
        for (const Inventory::Weapon& w : s.weapons)
            if (isAmmo(w.ammo)) out[w.ammo] += clip >= 0 && w.name == s.held ? clip : w.clip;
        return out;
    }

    template <size_t N>
    void lead(Game& g, const Stop (&stops)[N]) {
        std::vector<ContestWay::Place> places;
        const bool boss = g.world().find("bossdeath_relay") != nullptr;  // the second episode ends without one, and so a round earlier
        // Where they were put, not where they are: a gate that has gone down lies deep under the floor when he goes on from a save.
        for (const Stop& s : stops)
            if (const Entity* e = job_.empty() ? nullptr : g.world().find(s.name)) places.push_back({e->fields.vector("spawnPosition", e->origin), boss ? s.rounds : std::min(s.rounds, 4), e->className == "idTrigger" ? e->clipBounds : Aabb{}});
        way_.set(std::move(places));
    }
    // Away from the middle of what hit him, or toward what it points at.
    static void knock(Game& g, const Entity& by, const std::string& heard) {
        const Field* d = g.assets().decls->find("damage", by.fields.text("damageDecl"));
        if (!d) return;
        const Entity* to = by.targets.empty() ? nullptr : g.world().find(by.targets[0]);
        Vec3 away = to ? to->origin - by.origin : g.playerFeet() - by.origin;
        away.z = 0;
        if (lengthSq(away) < 1) away = Vec3{} - forwardFromAngles(g.yaw(), 0);
        g.knock(normalize(away) * clampf(float(d->number("edit.knockBack")), 0, kFastest) + Vec3{0, 0, clampf(float(d->number("edit.knockUp")), 0, kFastest / 2)});
        if (!heard.empty()) g.sound(heard, g.playerFeet());
    }

    void pay(Game& g) {
        const int won = contest_.pay();
        if (won > 0) g.give(kDollars, won, true);
        earned_ += won;
        if (g.deeds() && g.story()) g.deeds()->most("RAGE_STAT_BASH_TV_BUCKS_HIGHSCORE", earned_);
        g.log("contest: paid " + std::to_string(won));
    }

    void asked(Game& g) {
        const auto [id, which] = owed_;
        const Entity* const by = g.world().get(id);
        if (!by) return void(owed_ = {kNoEntity, {}});
        const Entity& self = *by;
        if (which == "SHOWGUI_BASHTV_INPROGRESS") {
            if (!contest_.begun() || contest_.rounds().back().paid) return void(owed_ = {kNoEntity, {}});
            const std::string onwards = contest_.rounds().back().onwards;
            open(g, roundCard(contest_, text_), kRoundSound, [this, onwards](Game& to) {
                pay(to);
                to.world().activateByName(onwards, to.world().player());
            });
        } else if (which == "SHOWGUI_BASHTV_RESULTS") {
            open(g, resultCard(contest_, text_), kEndSound, [id = id](Game& to) {
                if (const Entity* e = to.world().get(id)) to.world().activateTargets(*e, to.world().player());
            });
        } else if (which == "SHOWGUI_BASHTV_BONUS") {
            ContestCard c;
            c.title = "Bonus round", c.button = "Start";
            c.text = "Each hit on the target stops one wheel. You keep every prize. A mutant ends the game, and then the mutants come. The wheels turn faster each time.";
            const std::string onwards = self.fields.text("acceptTarget");
            open(g, std::move(c), "", [onwards](Game& to) { to.world().activateByName(onwards, to.world().player()); });
        } else {
            owed_ = {kNoEntity, {}};
        }
    }
    void open(Game& g, ContestCard card, const char* sound, std::function<void(Game&)> then) {
        screen_ = std::make_unique<ContestScreen>(std::move(card));
        then_ = std::move(then);
        if (*sound) g.sound(sound, g.playerEye());
        g.log("screen opened");
    }
    void shut() { screen_.reset(), then_ = nullptr; }

    struct Was {
        std::string job;
        Contest contest;
        std::map<std::string, int> brought;
        int earned = 0;
        bool home = false;
        uint32_t passed = 0;  // places on the way
    };
    std::optional<Was> was_;  // read, until it is known whether he goes on with it
    std::map<std::string, int> brought_;
    ContestText text_;
    Contest contest_;
    Game::Aim aim_;  // when it was last counted
    ContestWay way_;
    bool home_ = false;
    float quiet_ = 0;              // seconds since anybody was hurt
    float dry_ = 0;                // since the player hurt anybody, or was asked whether he still can
    EntityId left_ = kNoEntity;    // whom the arrow leads to then
    std::string leftIs_;           // and where he is
    bool shows_ = false;  // whether there is somewhere to go now
    int earned_ = 0;  // in all its rounds
    std::string job_;  // of the contest that this level is; empty: it is none now
    std::string goal_;  // its text for the player
    float lost_ = 0;
    std::unique_ptr<ContestScreen> screen_;
    std::function<void(Game&)> then_;
    std::pair<EntityId, std::string> owed_{kNoEntity, {}};  // which card was asked for, by whom, until he is through with it
};

}  // namespace

std::unique_ptr<GamePart> makeContestPart() { return std::make_unique<ContestPart>(); }

}  // namespace rage::game
