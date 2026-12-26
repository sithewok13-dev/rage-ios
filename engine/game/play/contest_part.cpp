// A contest in its own level, Mutant Bash TV: who takes part is brought there and home again, and while it goes on there
// are its clock, its prizes and its cards between the rounds. What happens in the arenas is the level's own script.
#include <algorithm>
#include <map>
#include <optional>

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
constexpr float kBlast = 90;      // inches around a blast that count as hit, if its decl does not say

std::string mapName(std::string m) {
    m = lowerName(m);
    if (const size_t dot = m.rfind(".map"); dot != std::string::npos && dot + 4 == m.size()) m.resize(dot);
    return m;
}

// Where a job sends the player by itself: when he takes it, and when he fails.
struct JobTrip {
    std::string map, spot, home, homeSpot;
    std::vector<std::string> layers;
    float wait = 3;
};
bool readTrip(DeclLibrary& decls, const std::string& job, JobTrip& out) {
    const Field* d = decls.find("job", job);
    if (!d) return false;
    const std::string at = "edit.jobAutoTransitionInfo.acceptSpawnInfo.", back = "edit.jobAutoTransitionInfo.failSpawnInfo.";
    out.map = mapName(d->text(at + "mapName")), out.spot = d->text(at + "spawnSpot");
    out.home = mapName(d->text(back + "mapName")), out.homeSpot = d->text(back + "spawnSpot");
    out.wait = clampf(float(d->number(at + "delayTime", 3000)) / 1000, 0, 20);
    for (const Field* l : d->list(at + "layerList")) out.layers.push_back(l->value);
    return !out.map.empty() && !out.spot.empty();
}

class ContestPart : public GamePart {
public:
    const char* name() const override { return "contest"; }

    void begin(Game& g) override {
        world_ = &g.world();
        text_ = [&a = g.assets()](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
        for (const Entity& e : g.world().entities()) {
            if (e.active && e.className == "idBashTVEncounter") job_ = lowerName(e.fields.text("bashTvJob"));
            targets_ |= e.className == "idTrigger_TakeDamage";
        }
        if (const Field* d = job_.empty() ? nullptr : g.assets().decls->find("job", job_))
            for (const Field* c : d->list("edit.completion"))
                if (goal_.empty()) goal_ = text_(c->text("triggerMessage"));
        if (!g.story()) return;
        // Taken, but he never got there.
        if (!g.story()->visiting())
            for (const auto& [job, state] : std::map<std::string, JobState>(g.world().jobs().states()))
                if (JobTrip t; state == JobState::Accepted && readTrip(*g.assets().decls, job, t) && contestTrip(t) && t.home == lowerName(g.world().map())) g.world().applyJob(job, JobState::Failed);
    }

    void event(Game& g, const Event& e) override {
        World& w = g.world();
        const Entity* self = w.get(e.entity);
        if (e.type == Event::Type::JobChanged && JobState(int(e.value)) == JobState::Accepted && g.story() && !g.story()->visiting()) {
            JobTrip t;
            if (!readTrip(*g.assets().decls, e.text, t) || !contestTrip(t)) return;
            if (const std::string why = g.noWayTo(t.map); !why.empty()) return g.tell(why), w.applyJob(e.text, JobState::Failed);
            trip_ = std::move(t), until_ = trip_->wait;
        } else if (e.type == Event::Type::Died && e.entity == w.player()) {
            shut();
            if (g.story() && g.story()->visiting() && !job_.empty()) lost_ = kLieDead;
        } else if (e.type == Event::Type::Signal && self && e.text == "knock") {
            knock(g, *self, e.text2);
        } else if (e.type == Event::Type::Signal && self && e.text == "show gui") {
            asked(g, *self, e.text2);
        } else if (e.type == Event::Type::Signal && self && e.text.rfind("contest ", 0) == 0) {
            const Field& f = self->fields;
            if (e.text == "contest start") {
                contest_.start(f.text("phaseName"), f.boolean("actuallyTime", true) ? float(f.number("parTime")) * 60 : 0, int(clampf(float(f.number("cashPerScore")), 0, 1000)), int(clampf(float(f.number("numPhases")), 0, 99)), f.text("continueTarget"));
                g.log("contest: round " + std::to_string(contest_.rounds().size()) + " " + text_(f.text("phaseName")));
            } else if (e.text == "contest stop") {
                contest_.stop();
            } else if (e.text == "contest score") {
                contest_.scored();
            } else if (e.text == "contest money") {
                contest_.prize(int(clampf(e.value, 0, 10000)));
            }
        }
    }

    void step(Game& g, const GameInput&) override {
        contest_.tick(kDt);
        if (trip_ && (until_ -= kDt) <= 0) {
            const JobTrip t = *std::exchange(trip_, std::nullopt);
            const std::string home = t.home.empty() ? g.world().map() : t.home;
            g.story()->visit(t.map, t.spot, {t.layers.begin(), t.layers.end()}, home, t.homeSpot);
            g.log("contest: off to " + t.map);
        }
        if (lost_ > 0 && (lost_ -= kDt) <= 0) {
            lost_ = 0;
            // He keeps what the rounds before brought him.
            g.world().applyJob(job_, JobState::Failed);
            g.respawn();
            g.story()->endVisit();
            g.log("contest: lost");
        }
    }

    bool holds(Game& g) override {
        if (!screen_) return false;
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
        if (!screen_->closed()) return true;
        screen_.reset();
        g.log("screen closed");
        std::function<void(Game&)> then = std::exchange(then_, nullptr);
        if (then) then(g);
        return screen_ != nullptr;
    }
    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }

    void hud(const Game&, HudState& h) override {
        if (job_.empty() || h.dead) return;
        const std::string line = contest_.line(text_);
        h.objective = line.empty() ? goal_ : line, h.way = false;
    }
    // Nothing is saved on the way there, nor in the middle of it: one starts over from the entrance.
    bool busy() override { return trip_ || lost_ > 0 || screen_ || !job_.empty(); }

    bool wakes() override { return lost_ > 0; }

    // ---- Things to shoot at.
    float onWay(Vec3 a, Vec3 b) override {
        float along = 2;
        if (targets_) aimed_ = shotTrigger(*world_, a, b, along);
        return along;
    }
    void struck(Game& g, Vec3, Vec3, float, EntityId by) override {
        strikeTrigger(g.world(), std::exchange(aimed_, kNoEntity), by);
        if (by == g.world().player()) g.markHit(false);
    }
    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override { blastTriggers(g.world(), at, def.blastRadius > 0 ? def.blastRadius : kBlast, by); }

private:
    // Other jobs send the player to levels that are not ready for it.
    static bool contestTrip(const JobTrip& t) { return t.map == "game/wasteland1/bash_tv"; }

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

    void asked(Game& g, const Entity& self, const std::string& which) {
        const EntityId id = self.id;
        if (which == "SHOWGUI_BASHTV_INPROGRESS") {
            if (!contest_.begun() || contest_.rounds().back().paid) return;
            const std::string onwards = contest_.rounds().back().onwards;
            open(g, roundCard(contest_, text_), kRoundSound, [this, onwards](Game& to) {
                const int won = contest_.pay();
                if (won > 0) to.give(kDollars, won, true);
                to.log("contest: paid " + std::to_string(won));
                to.world().activateByName(onwards, to.world().player());
            });
        } else if (which == "SHOWGUI_BASHTV_RESULTS") {
            open(g, resultCard(contest_, text_), kEndSound, [id](Game& to) {
                if (const Entity* e = to.world().get(id)) to.world().activateTargets(*e, to.world().player());
            });
        } else if (which == "SHOWGUI_BASHTV_BONUS") {
            ContestCard c;
            c.title = "Bonus round", c.button = "Start";
            c.text = "Each hit on the target makes one wheel stand still. A prize is yours to keep. A mutant ends the game, and then they come. The wheels turn faster each time.";
            const std::string onwards = self.fields.text("acceptTarget");
            open(g, std::move(c), "", [onwards](Game& to) { to.world().activateByName(onwards, to.world().player()); });
        }
    }
    void open(Game& g, ContestCard card, const char* sound, std::function<void(Game&)> then) {
        if (!g.playerAlive()) return;
        screen_ = std::make_unique<ContestScreen>(std::move(card));
        then_ = std::move(then);
        if (*sound) g.sound(sound, g.playerEye());
        g.log("screen opened");
    }
    void shut() { screen_.reset(), then_ = nullptr; }

    ContestText text_;
    Contest contest_;
    World* world_ = nullptr;
    EntityId aimed_ = kNoEntity;
    bool targets_ = false;  // the level has some, as few do
    std::string job_;  // of the contest that this level is; empty: it is none now
    std::string goal_;  // its text for the player
    std::optional<JobTrip> trip_;
    float until_ = 0, lost_ = 0;
    std::unique_ptr<ContestScreen> screen_;
    std::function<void(Game&)> then_;
};

}  // namespace

std::unique_ptr<GamePart> makeContestPart() { return std::make_unique<ContestPart>(); }

}  // namespace rage::game
