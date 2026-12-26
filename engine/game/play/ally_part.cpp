// Settlers who fight beside the player, and armed people of either side in the scenes of a level. What they do by
// themselves is in bandit.cpp; here is who tells them where to go. bandit_foe.cpp has how they do it.
#include <algorithm>
#include <cfloat>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

class AllyPart : public GamePart, private SceneStage {
public:
    const char* name() const override { return "allies"; }

    void begin(Game& g) override {
        game_ = &g;
        if (g.people()) g.people()->setOthers(this);
        for (const Entity& e : g.world().entities())
            if (e.active && e.className == "idTarget_ActionScript") scenes_.push_back(e.id);
        for (const auto& b : g.bandits()) atWork(g, *b);
    }

    void event(Game& g, const Event& e) override {
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        if (e.type == Event::Type::Shown || e.type == Event::Type::Spawned) {
            if (e.type == Event::Type::Spawned && self->className == "idTarget_ActionScript") scenes_.push_back(self->id);
            // One whose model is a corpse is only there to fall.
            if (self->actor && !self->actor->dead && self->present() && lowerName(self->fields.text("renderModelInfo.model")).compare(0, 16, "settlers/corpse/") == 0) return g.world().damage(self->id, 1e6f, kNoEntity);
            if (Bandit* b = g.banditAt(self->id)) atWork(g, *b);
        }
        if (e.type == Event::Type::Signal && e.text == "combat stage") sendToPosts(g, *self);
    }

    void step(Game& g, const GameInput&) override {
        for (size_t i = 0; i < acting_.size();) {
            Bandit* b = g.banditAt(acting_[i]);
            const Entity* e = b ? g.world().get(acting_[i]) : nullptr;
            const bool in = e && !b->dead() && inScene(g, lowerName(e->name));
            // An enemy has come between: that was it.
            if (in && !b->directed()) leaveScenes(g, lowerName(e->name));
            else if (in) { ++i; continue; }
            if (b && !b->endless()) b->letGo();
            acting_.erase(acting_.begin() + std::ptrdiff_t(i));
        }
    }

private:
    bool moves(EntityId actor) const override {
        const Bandit* b = game_->banditAt(actor);
        return b && !b->dead() && !b->seated();
    }

    bool act(World& world, EntityId actor, const SceneStep& s, float t) override {
        Bandit* b = game_->banditAt(actor);
        if (std::find(acting_.begin(), acting_.end(), actor) == acting_.end()) acting_.push_back(actor);
        if (s.kind != SceneStep::Kind::Say && s.kind != SceneStep::Kind::SayNear) return b->act(*game_, s, t);
        if (t <= 0) {
            game_->people()->announce(world, actor, s.text, "");
            return !s.flag;
        }
        return !game_->people()->announcing(actor);
    }

    bool inScene(Game& g, const std::string& who) const {
        return std::any_of(scenes_.begin(), scenes_.end(), [&](EntityId id) {
            const SceneLogic* s = sceneOf(g.world().get(id));
            return s && s->has(who);
        });
    }
    void leaveScenes(Game& g, const std::string& who) {
        for (const EntityId id : scenes_)
            if (SceneLogic* s = sceneOf(g.world().get(id))) s->drop(who);
    }

    // Some of them come with work that they do not leave for a fight: the last step of their own script goes on for ever.
    static void atWork(Game& g, Bandit& b) {
        const Entity* e = g.world().get(b.entity());
        if (!b.friendly() || b.dead() || !e || !e->present() || b.directed()) return;
        const Field *ai = e->fields.child("aiEditable"), *settings = ai ? ai->child("spawnSettings") : nullptr;
        if (!settings) return;
        for (const SceneStep& s : readScene(*settings))
            if (s.kind == SceneStep::Kind::Loop && s.seconds < 0) b.act(g, s, 0);
    }

    // A new stage of the fight names a group of places. For the enemies it makes no difference here.
    void sendToPosts(Game& g, const Entity& order) {
        World& w = g.world();
        const std::string group = order.fields.text("groupName"), stage = order.fields.text("combatStage");
        std::string hints;
        for (const Entity& e : w.entities()) {
            if (e.className != "idEncounterGroupMgr") continue;
            for (const Field* f : e.fields.list("groups"))
                if (sameName(f->text("groupName"), group))
                    for (const Field* s : f->list("combatStages"))
                        if (sameName(s->text("name"), stage)) hints = s->text("hintGroup");
        }
        const Entity* places = hints.empty() ? nullptr : w.find(hints);
        if (!places) return;
        std::vector<Bandit*> who;
        for (const auto& b : g.bandits()) {
            const Entity* e = w.get(b->entity());
            if (b->friendly() && !b->dead() && !b->endless() && e && e->present() && sameName(e->fields.text("aiEditable.groupName"), group) && !inScene(g, lowerName(e->name))) who.push_back(b.get());
        }
        for (const std::string& t : places->targets) {
            const Entity* at = w.find(t);
            if (!at || who.empty()) continue;
            const auto nearest = std::min_element(who.begin(), who.end(), [&](const Bandit* a, const Bandit* b) { return lengthSq(a->feet() - at->origin) < lengthSq(b->feet() - at->origin); });
            if (const Entity* e = w.get((*nearest)->entity())) g.log("post " + e->name + " " + at->name);
            (*nearest)->post(g, at->origin, std::atan2(at->axis.x.y, at->axis.x.x));
            who.erase(nearest);
        }
    }

    Game* game_ = nullptr;
    std::vector<EntityId> scenes_, acting_;
};

}  // namespace

std::unique_ptr<GamePart> makeAllyPart() { return std::make_unique<AllyPart>(); }

}  // namespace rage::game
