// What enemies are told to do, step by step, and by whom:
//   their own list, from when they are there (aiEditable.spawnSettings.actionScript),
//   scenes of the level that have them as actors (idTarget_ActionScript; People goes through those),
//   the level's script, one step at a time (signals "script action_...").
// Whoever comes last has them. How one does a step is in bandit_scene.cpp.
#include "engine/game/play/bandit.h"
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
        for (const Entity& e : game.world().entities())
            if (e.present()) start(game, e, late);
        for (auto it = runs_.begin(); it != runs_.end();) it = it->second.steps.empty() && !it->second.over && game.world().find(it->first) == nullptr ? runs_.erase(it) : std::next(it);
    }

    void event(Game& game, const Event& e) override {
        const Entity* self = game.world().get(e.entity);
        if (!self || !self->actor || self->actor->dead) return;
        if (e.type == Event::Type::Spawned || e.type == Event::Type::Shown) return start(game, *self, false);
        if (e.type != Event::Type::Signal || e.text.compare(0, 14, "script action_") != 0) return;
        const SceneStep step = readOrder(e.text.substr(7), e.text2);
        if (step.kind == SceneStep::Kind::Skip) return game.log("order left out: " + step.name);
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
                endScenes(game, *e);
                if (const auto r = runs_.find(e->name); r != runs_.end()) r->second.over = true;
            }
            it = had_.erase(it);
        }
        // Where there are no settlers nobody else goes through the scenes.
        if (!game.people())
            for (const Entity& e : world.entities())
                if (SceneLogic* const s = e.className == "idTarget_ActionScript" ? sceneOf(world.get(e.id)) : nullptr) {
                    s->setStaged();
                    if (s->running()) s->perform(world, *world.get(e.id), this);
                }
        std::set<EntityId> acting;
        for (const Entity& e : world.entities())
            if (const SceneLogic* s = e.className == "idTarget_ActionScript" ? sceneOf(world.get(e.id)) : nullptr; s && s->running())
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
            r.over = playScene(world, r.steps, r.step, r.ticks, *e, stage);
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
        uint8_t version = 1;
        io.io(version);
        if (version != 1) return io.fail();
        std::map<std::string, Run> runs;
        // Of what a script said only the script knows the rest.
        for (const auto& [name, r] : runs_)
            if (!r.script) runs[name].step = r.step, runs[name].ticks = r.ticks, runs[name].over = r.over;
        io.map(runs, [&](Run& r) { io.io(r.step), io.io(r.ticks), io.io(r.over); });
        if (!io.reading()) return;
        if (io.failed() || io.left() || runs.size() > kMostRuns) return;
        runs_ = std::move(runs), restored_ = true;
    }

private:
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
    static void endScenes(Game& game, const Entity& actor) {
        for (const Entity& s : game.world().entities())
            if (SceneLogic* const scene = s.className == "idTarget_ActionScript" ? sceneOf(game.world().get(s.id)) : nullptr) scene->drop(lowerName(actor.name));
    }

    // Reads what somebody has to do, and lets him begin or go on with it.
    void start(Game& game, const Entity& e, bool late) {
        if (!e.actor || e.actor->dead || e.actor->kind != ActorKind::Ai) return;
        std::vector<SceneStep> steps = readScene(e.fields.list("aiEditable.spawnSettings.actionScript"));
        if (steps.empty() || (!runs_.count(e.name) && runs_.size() >= kMostRuns)) return;
        const auto [it, fresh] = runs_.try_emplace(e.name);
        Run& r = it->second;
        if (r.script || !r.steps.empty()) return;  // shown again
        r.steps = std::move(steps);
        if (fresh) r.over = late;
        if (r.over || r.step == 0) return;
        // In the middle of it. How he was to do things came before; where he stood is not known, so that he walks anew.
        for (size_t i = 0; i < std::min<size_t>(r.step, r.steps.size()); ++i)
            switch (r.steps[i].kind) {
            case SceneStep::Kind::Abort:
            case SceneStep::Kind::Gait:
            case SceneStep::Kind::Ready:
            case SceneStep::Kind::Know:
            case SceneStep::Kind::Harm:
            case SceneStep::Kind::Focus:
                if (Bandit* const b = find(game, e.id)) b->obey(game, r.steps[i], 0), had_.insert(e.id);
                break;
            default: break;
            }
        if (r.step < r.steps.size() && r.steps[r.step].kind != SceneStep::Kind::Wait) r.ticks = 0;
    }

    Game* game_ = nullptr;
    std::map<std::string, Run> runs_;  // by the name of the entity
    std::set<EntityId> had_;           // enemies that do as they are told
    bool restored_ = false;
};

}  // namespace

std::unique_ptr<GamePart> makeOrderPart() { return std::make_unique<OrderPart>(); }

}  // namespace rage::game
