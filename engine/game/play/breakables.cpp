// Things that go off when they are shot at: gas bottles, barrels (idProp_Breakable; its logic is in
// world/entities_deadcity.cpp). In Dead City two doors have to be blown open with them.
#include <algorithm>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kWider = 4;  // units; what of a near miss still counts

class BreakablesPart : public GamePart {
public:
    const char* name() const override { return "breakables"; }

    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) add(g, e);
    }

    void event(Game& g, const Event& e) override {
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        if (e.type == Event::Type::Spawned) add(g, *self);
        if (e.type != Event::Type::Signal) return;
        if (e.text == "noise") g.noise(self->origin, e.value, nullptr);
        if (e.text != "broken") return;
        ProjectileDef blast;
        blast.name = self->name;
        blast.breakSound = self->fields.text("sound_break");
        if (const Field* d = e.text2.empty() ? nullptr : g.assets().decls->find("damage", e.text2)) {
            blast.blast = clampf(float(d->number("edit.maxDamage")), 0, 2000), blast.blastRadius = clampf(float(d->number("edit.radius")), 0, 2000);
            blast.blastOnPlayer = clampf(float(d->number("edit.playerDamageScale", 1)), 0, 10);
        }
        const float up = self->clipBounds.valid() ? 0 : 20;
        g.explode(blast, self->origin + Vec3{0, 0, up}, e.other);
    }

    void step(Game& g, const GameInput&) override {
        for (Thing& t : things_) {
            const Entity* e = g.world().get(t.entity);
            t.there = e && e->present();
            if (t.there) t.origin = e->origin, t.axis = e->axis;
        }
    }

    float onWay(Vec3 a, Vec3 b) override {
        float best = 2;
        aimed_ = -1;
        for (size_t i = 0; i < things_.size(); ++i) {
            const Thing& t = things_[i];
            if (!t.there) continue;
            const Vec3 p = t.axis.toLocal(a - t.origin), d = t.axis.toLocal(b - a);
            float from = 0, to = 1;
            for (int k = 0; k < 3 && from <= to; ++k) {
                const float low = t.box.min[k] - kWider - p[k], high = t.box.max[k] + kWider - p[k];
                if (std::fabs(d[k]) < 1e-6f) {
                    if (low > 0 || high < 0) from = 2;
                    continue;
                }
                from = std::max(from, std::min(low / d[k], high / d[k])), to = std::min(to, std::max(low / d[k], high / d[k]));
            }
            if (from <= to && from < best) best = from, aimed_ = int(i);
        }
        return best;
    }

    void struck(Game& g, Vec3, Vec3, float damage, EntityId by) override {
        if (aimed_ >= 0 && size_t(aimed_) < things_.size()) harm(g, things_[size_t(aimed_)], damage, by);
    }

    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        for (Thing& t : things_) {
            if (!t.there) continue;
            const float d = length(t.origin + t.axis.toWorld(t.box.center()) - at);
            if (d < def.blastRadius) harm(g, t, def.blast * (1 - d / def.blastRadius), by);
        }
    }

private:
    struct Thing {
        EntityId entity = kNoEntity;
        Aabb box;  // in its own space
        float health = 0;
        Vec3 origin;
        Axis axis;
        bool there = false;
    };

    void add(Game& g, const Entity& e) {
        if (e.className != "idProp_Breakable") return;
        if (std::any_of(things_.begin(), things_.end(), [&](const Thing& t) { return t.entity == e.id; })) return;
        Thing t;
        t.entity = e.id, t.health = float(e.fields.number("health", 20)), t.origin = e.origin, t.axis = e.axis, t.there = e.present();
        const auto shape = g.assets().shapes ? g.assets().shapes(e.fields.text("renderModelInfo.model")) : nullptr;
        t.box = shape ? shape->mesh.bounds() : Aabb{{-12, -12, 0}, {12, 12, 60}};
        things_.push_back(std::move(t));
    }

    void harm(Game& g, Thing& t, float damage, EntityId by) {
        t.health -= damage;
        if (t.health > 0) return;
        t.there = false;
        g.world().use(t.entity, by);  // which is how it breaks
    }

    std::vector<Thing> things_;
    int aimed_ = -1;
};

}  // namespace

std::unique_ptr<GamePart> makeBreakablesPart() { return std::make_unique<BreakablesPart>(); }

}  // namespace rage::game
