// What enemies are told to do, step by step, and by whom:
//   their own list, from when they are there (aiEditable.spawnSettings.actionScript),
//   scenes of the level that have them as actors (idTarget_ActionScript; People goes through those),
//   the level's script, one step at a time (signals "script action_...").
// Whoever comes last has them. How one does a step is in bandit_scene.cpp.
#include <algorithm>

#include "engine/game/play/bandit.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/part.h"
#include "engine/game/story/action_script.h"

namespace rage::game {
namespace {

constexpr uint32_t kMostRuns = 512, kMostOrders = 256;

class OrderPart : public GamePart, public SceneStage {
public:
    const char* name() const override { return "orders"; }

    void begin(Game& game) override {
        game_ = &game;
        if (game.people()) game.people()->setOthers(this);
        // Saved before there was this part: what they had to do is long done.
        const bool late = !restored_ && game.story() && game.story()->extras().count("part scenes " + game.world().map());
        for (const auto& b : game.bandits())
            if (const Entity* e = game.world().get(b->entity()); e && e->present())
                if (const auto a = acting_.find(e->name); a != acting_.end() && b->actsOn(game, a->second)) had_.insert(e->id);
        acting_.clear();
        for (const Entity& e : game.world().entities())
            if (e.present()) start(game, e, late);
        if (restored_)
            for (const Entity& e : game.world().entities())
                if (const SceneLogic* const s = isScene(e) ? sceneOf(game.world().get(e.id)) : nullptr) s->remind(game.world(), *this);
        for (const auto& b : game.bandits())
            if (const Entity* e = game.world().get(b->entity()); e && unarmed_.count(e->name)) b->setUnarmed(true);
        for (auto it = runs_.begin(); it != runs_.end();) it = it->second.steps.empty() && !it->second.over && game.world().find(it->first) == nullptr ? runs_.erase(it) : std::next(it);
    }

    void event(Game& game, const Event& e) override {
        Entity* const self = game.world().get(e.entity);
        if (!self || !self->actor) return;
        if (e.type == Event::Type::Died) return hasten(game, *self);
        if (self->actor->dead) return;
        if (e.type == Event::Type::Spawned || e.type == Event::Type::Shown) {
            // One whose model is a corpse is only there to fall. But someone alive looks like that as well: whose death matters.
            if (self->present() && self->fields.text("aiEditable.death.trigger").empty() && lowerName(self->fields.text("renderModelInfo.model")).compare(0, 16, "settlers/corpse/") == 0) return game.world().damage(self->id, 1e6f, kNoEntity);
            // Who comes hidden begins when he is shown, as those do who are hidden from the start of the level.
            if (self->present()) start(game, *self, false);
            return;
        }
        if (e.type != Event::Type::Signal) return;
        if (e.text == "script drops orders") {
            if (const auto r = runs_.find(self->name); r != runs_.end() && r->second.script) r->second.steps.clear(), r->second.step = 0;
            return;
        }
        if (e.text.compare(0, 14, "script action_") != 0) return;
        const SceneStep step = readOrder(e.text.substr(7), e.text2);
        if (step.kind == SceneStep::Kind::Skip) {
            if (self->actor->order == Actor::Order::Given) self->actor->order = Actor::Order::None;
            return game.log("order left out: " + step.name);
        }
        if (self->actor->order == Actor::Order::Given) self->actor->order = Actor::Order::Taken;
        Run& r = runs_[self->name];
        if (!r.script) {
            endScenes(game, *self);
            r = {};
            r.script = true;
        }
        if (r.step > 0) r.steps.erase(r.steps.begin(), r.steps.begin() + std::ptrdiff_t(std::min<size_t>(r.step, r.steps.size()))), r.step = 0;
        // What goes on for ever has an end when there is something else to do.
        if (!r.steps.empty() && r.steps.back().seconds < 0) r.steps.pop_back();
        if (r.steps.empty()) r.ticks = 0;
        if (r.steps.size() < kMostOrders) r.steps.push_back(step);
        r.over = false;
    }

    void step(Game& game, const GameInput&) override {
        World& world = game.world();
        // Who has a fight instead has left whatever told him what to do.
        for (auto it = had_.begin(); it != had_.end();) {
            const Entity* e = world.get(*it);
            Bandit* const b = find(game, *it);
            if (e && b && b->ordered()) {
                ++it;
                continue;
            }
            if (e) {
                if (e->actor && e->actor->scripted) world.get(*it)->actor->order = Actor::Order::BrokenOff;
                endScenes(game, *e);
                if (const auto r = runs_.find(e->name); r != runs_.end()) r->second.over = true;
            }
            it = had_.erase(it);
        }
        // Where there are no settlers nobody else goes through the scenes.
        if (!game.people())
            for (size_t i = 0; i < scenesOf(world).size(); ++i)
                if (SceneLogic* const s = sceneOf(world.get(scenes_[i]))) {
                    s->setStaged();
                    if (s->running()) s->perform(world, *world.get(scenes_[i]), this);
                }
        std::set<EntityId> acting;
        for (const EntityId id : scenesOf(world))
            if (const SceneLogic* s = sceneOf(world.get(id)); s && s->running())
                // Not its targets: those may be the spawners that brought them.
                for (const std::string& name : s->actors())
                    if (const Entity* who = world.find(name)) acting.insert(who->id);
        std::map<EntityId, bool> told;
        for (auto& [name, r] : runs_) {
            if (r.over) continue;
            const Entity* e = world.find(name);
            if (!e || !e->actor || e->actor->dead || acting.count(e->id)) {
                r.over = true;
                continue;
            }
            SceneStage* stage = this;
            if (!moves(e->id) && game.people() && game.people()->moves(e->id)) stage = game.people();
            const EntityId id = e->id;
            const bool held = r.script && e->actor->scripted;
            if (held && !e->present()) continue;  // does it once he is there
            r.over = playScene(world, r.steps, r.step, r.ticks, *e, stage);
            if (r.over && held) {
                // Stays as he is until his script goes on.
                r.over = false, r.steps.clear(), r.step = 0;
                if (Entity* now = world.get(id); now && now->actor && now->actor->order == Actor::Order::Taken) now->actor->order = Actor::Order::None;
                SceneStep still;
                still.kind = SceneStep::Kind::Wait;
                stage->waits(world, id, still);
            }
            if (r.over) continue;
            acting.insert(id);
            if (stage != this) told[id] = r.step < r.steps.size() && r.steps[r.step].seconds >= 0;
        }
        if (game.people()) game.people()->setTold(std::move(told));
        for (auto it = had_.begin(); it != had_.end();) {
            if (acting.count(*it)) {
                ++it;
                continue;
            }
            if (Bandit* const b = find(game, *it)) b->release(game);
            it = had_.erase(it);
        }
    }

    bool moves(EntityId actor) const override { return game_ && find(*game_, actor) != nullptr; }
    bool act(World&, EntityId actor, const SceneStep& step, float seconds) override {
        Bandit* const b = find(*game_, actor);
        if (!b) return true;
        if (!b->ordered() && had_.count(actor)) return false;  // see step()
        const bool done = b->obey(*game_, step, seconds);
        if (b->ordered() || done) had_.insert(actor);
        return done;
    }
    void waits(World&, EntityId actor, const SceneStep& step) override {
        Bandit* const b = find(*game_, actor);
        if (!b || (!b->ordered() && had_.count(actor))) return;
        if (!b->ordered()) b->obey(*game_, step, 0);
        if (b->ordered()) had_.insert(actor);
        if (step.seconds < 0) b->rest();
    }

    void state(StateIo& io) override {
        uint8_t version = 3;  // 1: without who has no weapon in his hands; 2: without what they were in the middle of
        io.io(version);
        if (version < 1 || version > 3) return io.fail();
        std::map<std::string, Run> runs;
        // Of what a script said only the script knows the rest.
        for (const auto& [name, r] : runs_)
            if (!r.script) runs[name].step = r.step, runs[name].ticks = r.ticks, runs[name].over = r.over;
            // But then what he came with is over.
            else if (const Entity* e = game_ && !io.reading() ? game_->world().find(name) : nullptr; e && !ownSteps(game_->world(), *e).empty()) runs[name].over = true;
        io.map(runs, [&](Run& r) { io.io(r.step), io.io(r.ticks), io.io(r.over); });
        std::vector<std::string> unarmed;
        if (!io.reading() && game_)
            for (const auto& b : game_->bandits())
                if (const Entity* e = b->unarmed() && !b->dead() ? game_->world().get(b->entity()) : nullptr) unarmed.push_back(e->name);
        if (version > 1) io.io(unarmed);
        std::map<std::string, Bandit::Acting> acting;
        if (!io.reading() && game_)
            for (const auto& b : game_->bandits())
                if (const Entity* e = game_->world().get(b->entity()); e && e->present() && acting.size() < kMostRuns)
                    if (Bandit::Acting a = b->acting(); !a.clip.empty()) acting.emplace(e->name, std::move(a));
        if (version > 2) io.map(acting, [&](Bandit::Acting& a) { a.io(io); });
        if (!io.reading()) return;
        if (io.left()) return io.fail();
        if (io.failed() || runs.size() > kMostRuns) return;
        runs_ = std::move(runs), restored_ = true, acting_ = std::move(acting), unarmed_ = {unarmed.begin(), unarmed.end()};
    }

private:
    // The scenes among all that is there. Nothing leaves the list of the level's things, and what comes is at its end.
    const std::vector<EntityId>& scenesOf(const World& world) {
        for (; looked_ < world.entities().size(); ++looked_)
            if (isScene(world.entities()[looked_])) scenes_.push_back(world.entities()[looked_].id);
        return scenes_;
    }
    std::vector<EntityId> scenes_;
    size_t looked_ = 0;

    struct Run {
        std::vector<SceneStep> steps;  // read again from the entity after loading
        uint32_t step = 0, ticks = 0;
        bool over = false, script = false;
    };

    static Bandit* find(Game& game, EntityId id) {
        for (const auto& b : game.bandits())
            if (b->entity() == id) return b.get();
        return nullptr;
    }
    // A way that no fight ends, with things to do at its stops, is such a list too: the man with the bomb cars runs to
    // where he steers them from. Other ways are walked round and round, see Bandit::think.
    static std::vector<SceneStep> alongTheWay(World& world, const Entity& e) {
        std::vector<SceneStep> steps;
        if (!onlyPosted(e.layers) || e.targets.empty()) return steps;
        std::set<EntityId> seen;
        bool does = false;
        for (const Entity* at = world.find(e.targets[0]); at && at->className == "idInfoPath" && seen.insert(at->id).second; at = at->targets.empty() ? nullptr : world.find(at->targets[0])) {
            if (at->fields.boolean("abortForCombat", true)) return {};
            SceneStep gait, go;
            gait.kind = SceneStep::Kind::Gait, gait.name = "walkState", gait.number = at->fields.text("walkState") == "WALKSTATE_RUNNING" ? 2 : 1;
            go.kind = SceneStep::Kind::MoveTo, go.name = "path", go.entity = at->name;
            go.number = at->fields.boolean("alignToNode") ? 3 : 2;
            if (steps.empty()) steps.emplace_back().kind = SceneStep::Kind::Abort;
            steps.push_back(std::move(gait)), steps.push_back(std::move(go));
            for (SceneStep& s : readScene(at->fields)) does = true, steps.push_back(std::move(s));
        }
        return does ? steps : std::vector<SceneStep>();
    }
    static std::vector<SceneStep> ownSteps(World& world, const Entity& e) {
        std::vector<SceneStep> steps = readScene(e.fields.list("aiEditable.spawnSettings.actionScript"));
        return steps.empty() ? alongTheWay(world, e) : steps;
    }
    static void endScenes(Game& game, const Entity& actor) {
        for (const Entity& s : game.world().entities())
            if (SceneLogic* const scene = isScene(s) ? sceneOf(game.world().get(s.id)) : nullptr) scene->drop(lowerName(actor.name));
    }

    // Mutants break a gate or a wall as they come, and the way on may hang on it. What one had yet to set off by his own
    // list happens when he dies at the latest, each once. Others would only have called for help.
    void hasten(Game& game, const Entity& e) {
        if (const Bandit* b = find(game, e.id); !b || !b->mutant()) return;
        const auto r = runs_.find(e.name);
        if (r == runs_.end() || r->second.script || r->second.step >= r->second.steps.size()) return;
        std::vector<std::string> what;
        for (size_t i = r->second.step; i < r->second.steps.size(); ++i)
            if (const SceneStep& s = r->second.steps[i]; s.kind == SceneStep::Kind::Trigger && std::find(what.begin(), what.end(), s.text) == what.end()) what.push_back(s.text);
        r->second.over = true, r->second.step = uint32_t(r->second.steps.size());
        const EntityId id = e.id;
        for (const std::string& name : what) game.log("set off in dying: " + name), game.world().activateByName(name, id);
    }

    // Reads what somebody has to do, and lets him begin or go on with it.
    void start(Game& game, const Entity& e, bool late) {
        if (!e.actor || e.actor->dead || e.actor->kind != ActorKind::Ai) return;
        std::vector<SceneStep> steps = ownSteps(game.world(), e);
        if (steps.empty() || (!runs_.count(e.name) && runs_.size() >= kMostRuns)) return;
        const auto [it, fresh] = runs_.try_emplace(e.name);
        Run& r = it->second;
        if (r.script || !r.steps.empty()) return;  // shown again
        r.steps = std::move(steps);
        if (fresh) r.over = late;
        if (r.over)
            for (const SceneStep& s : r.steps)
                if (const Entity* foe = s.kind == SceneStep::Kind::Know && !s.entity.empty() ? game.world().find(s.entity) : nullptr)
                    if (Bandit* const b = find(game, e.id)) b->goesFor(foe->id);
        if (r.over || r.step == 0) return;
        // In the middle of it. How he was to do things came before; where he stood is not known, so that he walks anew.
        for (size_t i = 0; i < std::min<size_t>(r.step, r.steps.size()); ++i)
            if (isManner(r.steps[i]))
                if (Bandit* const b = find(game, e.id)) b->obey(game, r.steps[i], 0), had_.insert(e.id);
        if (r.step < r.steps.size() && r.steps[r.step].kind != SceneStep::Kind::Wait) r.ticks = 0;
    }

    Game* game_ = nullptr;
    std::map<std::string, Run> runs_;  // by the name of the entity
    std::set<EntityId> had_;           // enemies that do as they are told
    bool restored_ = false;
    std::set<std::string> unarmed_;    // when it was saved
    std::map<std::string, Bandit::Acting> acting_;  // the same
};

}  // namespace

std::unique_ptr<GamePart> makeOrderPart() { return std::make_unique<OrderPart>(); }

}  // namespace rage::game
