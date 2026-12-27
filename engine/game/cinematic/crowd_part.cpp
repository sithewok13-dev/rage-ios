// Those who stand and sit along the race tracks and cheer. Nobody can talk to them or hit them.
#include <cmath>

#include "engine/game/cinematic/actors.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kSeenWithin = 5000;  // units: who drives by hardly sees them farther away
constexpr float kHigh = 80;

class SpectatorLogic : public PosedLogic {
    void spawn(World& world, Entity& self) override {
        PosedLogic::spawn(world, self);
        const std::string web = lowerName(self.fields.text("animWeb")), node = lowerName(self.fields.text("idleAnim"));
        const Field* const decl = web.empty() || node.empty() ? nullptr : world.decls().find("animweb", web);
        if (!decl) return;
        // The name leaves out in which part of the web it is.
        for (const Field& part : decl->child("subWebs") ? decl->child("subWebs")->children : std::vector<Field>())
            for (const Field& n : part.children)
                if (sameName(n.key, "node") && sameName(n.value, node)) to = web + "/" + lowerName(part.value) + "/" + node;
    }
    void state(StateIo&) override {}  // always the same
};

class CrowdPart : public GamePart {
    const char* name() const override { return "crowd"; }

    void classes(World& world) override {
        world.registerClass("idRaceSpectator", [] { return std::make_unique<SpectatorLogic>(); });
    }

    void begin(Game& g) override {
        const GameAssets& a = g.assets();
        CastMember::Sources sources;
        sources.model = [&a](const std::string& def) { return a.model(def); };
        sources.anims = a.anims;
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idRaceSpectator") continue;
            CastMember m(e.id, e, *a.decls, sources);
            if (!m.model()) continue;
            m.follow(g.world(), *a.decls, sources);
            crowd_.push_back(std::move(m));
        }
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const GameView v = g.picture();
        const Vec3 forward = forwardFromAngles(v.yaw, v.pitch);
        for (CastMember& m : crowd_) {
            const Entity* const e = g.world().get(m.entity());
            if (!e || !e->present()) continue;
            const Vec3 d = e->origin - v.eye;
            // Not those behind: moving somebody's bones costs more than to look where he is.
            if (lengthSq(d) > kSeenWithin * kSeenWithin || dot(d, forward) < -kHigh) continue;
            // They do not all clap at once.
            m.pose(g.world(), (1 - ahead) / kTicksPerSecond - float(e->id % 32) * 0.37f, {});
            m.draw(frame, *e);
        }
    }

    std::vector<CastMember> crowd_;
};

}  // namespace

std::unique_ptr<GamePart> makeCrowdPart() { return std::make_unique<CrowdPart>(); }

}  // namespace rage::game
