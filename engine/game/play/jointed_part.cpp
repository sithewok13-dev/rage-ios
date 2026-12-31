#include "engine/game/play/jointed_part.h"

#include <algorithm>
#include <cmath>

#include "engine/anim/pose.h"
#include "engine/game/play/balloon_part.h"
#include "engine/game/play/part.h"

namespace rage::game {

bool standsJointed(std::string_view className, std::string_view model) {
    // Not idAnimatedInteractable: those levers are the makers' own, outside the walls. Nor idSpringEntity: toys in a car that is gone.
    constexpr std::string_view kKinds[] = {"idProp_Moveable", "idDynamicEntity", "idAnimated"};
    return model.size() > 4 && lowerName(std::string(model.substr(model.size() - 4))) == ".md6" && std::find(std::begin(kKinds), std::end(kKinds), className) != std::end(kKinds);
}

bool hasOwnLamps(const Entity& e) {
    // Not what one is to find and take: a crossbow and its bolts were all but gone on a dark floor.
    return e.fields.boolean("renderModelInfo.privateLightOnly") && e.fields.text("inventoryDecl").empty() && e.fields.text("scriptObject.s_InventoryItem").empty();
}

bool isScenery(World& world, const Entity& e) {
    constexpr std::string_view kKinds[] = {"idStaticEntity", "idDynamicEntity", "idProp_Static", "idRegimeTile", "idFuncRotate", "idFuncSwing"};
    const Entity* at = &e;
    for (int deep = 0; at && deep < 8; ++deep) {
        if (at->script || at->fields.boolean("damageable") || std::find(std::begin(kKinds), std::end(kKinds), at->className) == std::end(kKinds)) return false;
        // Nothing is bound yet in a layer that is off.
        const std::string parent = at->bindParent == kNoEntity && !at->loose ? at->fields.text("bindInfo.bindParent") : std::string();
        if (at->bindParent == kNoEntity && parent.empty()) return true;
        at = parent.empty() ? world.get(at->bindParent) : world.find(parent);
    }
    return false;  // on something that is not known, or too deep
}

namespace {

constexpr float kSeenWithin = 4000;

// All in the pose that the model was made in. Theirs would be in clips, which are not looked for.
// Also what the level ties to a hand, a head or a leg of somebody: it goes with that, not with where he stands.
class JointedPart : public GamePart {
    const char* name() const override { return "jointed things"; }

    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) add(g, e);
    }

    // Those of a layer that is switched on later.
    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Spawned) return;
        if (const Entity* const self = g.world().get(e.entity)) add(g, *self);
    }

    void step(Game& g, const GameInput&) override {
        World& w = g.world();
        for (const Tied& t : tied_) {
            const Entity *const e = w.get(t.id), *const on = e && e->active ? w.get(e->bindParent) : nullptr;
            if (!on || !on->present() || lowerName(on->name) != t.parent || lengthSq(on->origin - g.playerFeet()) > kSeenWithin * kSeenWithin) continue;
            Bandit* const who = g.banditAt(on->id);
            Mat4 bone;
            if (!who || !who->model() || !who->bone(who->model()->model.skeleton.find(t.joint), 1, bone)) continue;
            const auto turned = [&](Vec3 v) { return normalize(transformPoint(bone, v) - transformPoint(bone, {}), v); };
            const Axis& a = t.axis;
            w.setTransform(t.id, transformPoint(bone, t.at), e->bindTurns ? Axis{turned(a.x), turned(a.y), turned(a.z)} : e->axis);
        }
    }

    // The level was made with everybody in the pose of his model: that is where it is on the joint.
    void tie(Game& g, const Entity& e) {
        const std::string joint = e.fields.text("bindInfo.bindToJoint"), parent = lowerName(e.fields.text("bindInfo.bindParent"));
        if (joint.empty() || parent.empty() || std::any_of(tied_.begin(), tied_.end(), [&](const Tied& t) { return t.id == e.id; })) return;
        const Entity* const on = g.world().find(parent);
        if (!on || on->className != "idAI2") return;
        const auto axisOf = [](const Entity& of) {
            const Field* const m = of.fields.find("spawnOrientation.mat");
            return m ? Axis{m->vector("mat[0]", {1, 0, 0}), m->vector("mat[1]", {0, 1, 0}), m->vector("mat[2]", {0, 0, 1})} : Axis();
        };
        const Axis stood = axisOf(*on), own = axisOf(e);
        tied_.push_back({e.id, parent, joint, stood.toLocal(e.fields.vector("spawnPosition") - on->fields.vector("spawnPosition")), {stood.toLocal(own.x), stood.toLocal(own.y), stood.toLocal(own.z)}});
    }

    void add(Game& g, const Entity& e) {
        tie(g, e);
        const std::string model = e.fields.text("renderModelInfo.model");
        if ((!standsJointed(e.className, model) && !drifts(e)) || std::any_of(things_.begin(), things_.end(), [&](const Thing& t) { return t.id == e.id; })) return;
        const CharacterModel* const m = g.assets().model(model);
        if (!m || m->mesh == kNone) return;
        Thing t;
        t.id = e.id, t.mesh = m->mesh, t.scenery = isScenery(g.world(), e), t.ownLamps = hasOwnLamps(e);
        std::vector<JointMatrix> joints;
        modelMatrices(m->model.skeleton, m->model.skeleton.bind, joints);
        skinningPalette(m->model.skeleton, joints, t.joints);
        const auto scale = [&](const char* axis) {
            const float s = float(e.fields.number(std::string("renderModelInfo.scale.") + axis, 1));
            return std::isfinite(s) && s != 0 ? clampf(s, -10, 10) : 1;
        };
        t.scale = {scale("x"), scale("y"), scale("z")};
        if (!t.joints.empty()) things_.push_back(std::move(t));
    }

    void draw(Game& g, DynamicFrame& frame, float) override {
        const Vec3 eye = g.picture().eye;
        for (const Thing& t : things_) {
            const Entity* const e = g.world().get(t.id);
            if (!e || !e->present() || lengthSq(e->origin - eye) > kSeenWithin * kSeenWithin) continue;
            Mat4 m;
            const Vec3 rows[4] = {e->axis.x * t.scale.x, e->axis.y * t.scale.y, e->axis.z * t.scale.z, e->origin};
            for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
            DynamicInstance& drawn = frame.add(t.mesh, m);
            drawn.scenery = t.scenery, drawn.ownLamps = t.ownLamps;
            frame.pose(drawn, t.joints.data(), t.joints.size());
        }
    }

    struct Thing {
        EntityId id = kNoEntity;
        uint32_t mesh = kNone;
        Vec3 scale;
        bool scenery = false;
        bool ownLamps = false;
        std::vector<JointMatrix> joints;
    };
    std::vector<Thing> things_;
    struct Tied {
        EntityId id = kNoEntity;
        std::string parent, joint;
        Vec3 at;    // on him as he stood
        Axis axis;
    };
    std::vector<Tied> tied_;
};

}  // namespace

std::unique_ptr<GamePart> makeJointedPart() { return std::make_unique<JointedPart>(); }

}  // namespace rage::game
