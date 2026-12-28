// The player rides along on something, such as the airship, and can only look around. The level says with an
// idRotatableCamera from where, and how far to each side; what it is bound to carries it. The airship is a mover with a
// model that has joints, which are left as they are made.
#include "engine/game/play/part.h"
#include "engine/anim/pose.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr double kBegins = 1.5;  // seconds
constexpr double kOver = 15;     // so long after it has come to a stop the ride is over, whatever the level says. Guess

class RidePart : public GamePart {
    const char* name() const override { return "ride"; }

    void begin(Game& game) override {
        for (const Entity& e : game.world().entities()) {
            if (e.className != "idMover") continue;
            const CharacterModel* m = game.assets().model(e.fields.text("renderModelInfo.model"));
            if (!m || m->mesh == kNone) continue;
            Shape s{e.id, m->mesh, {}};
            std::vector<JointMatrix> joints;
            modelMatrices(m->model.skeleton, m->model.skeleton.bind, joints);
            skinningPalette(m->model.skeleton, joints, s.palette);
            if (!s.palette.empty()) shapes_.push_back(std::move(s));
        }
    }

    void draw(Game& game, DynamicFrame& frame, float) override {
        for (const Shape& s : shapes_) {
            const Entity* e = game.world().get(s.entity);
            if (!e || !e->present()) continue;
            Mat4 at;
            const Vec3 rows[4] = {e->axis.x, e->axis.y, e->axis.z, e->origin};
            for (int i = 0; i < 4; ++i) at.m[i * 4] = rows[i].x, at.m[i * 4 + 1] = rows[i].y, at.m[i * 4 + 2] = rows[i].z;
            frame.pose(frame.add(s.mesh, at), s.palette.data(), s.palette.size());
        }
    }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        if (e.text == "script hide hud") bare_ = true;
        if (e.text == "shove towards")  // out of the way of a machine
            if (const Entity* const to = game.world().get(e.other)) {
                const Vec3 d = to->origin - game.playerFeet();
                game.knock(normalize(Vec3{d.x, d.y, 0}, {1, 0, 0}) * 220 + Vec3{0, 0, 160});
            }
        if (e.text != "ride camera") return;
        const Entity* const c = game.world().get(e.entity);
        camera_ = e.value > 0 && c ? c->id : kNoEntity, rode_ = true;
        if (camera_ == kNoEntity) return;
        const auto angle = [&](const char* key, float other) { return radians(clampf(float(c->fields.number(key, double(other))), -180, 180)); };
        // The maps have down as positive.
        low_ = {angle("clampedMinAngles.yaw", -180), -angle("clampedMaxAngles.pitch", 80)};
        high_ = {angle("clampedMaxAngles.yaw", 180), -angle("clampedMinAngles.pitch", -80)};
        look_ = hold({angle("startingAngles.yaw", 0), -angle("startingAngles.pitch", 0)});
        now_ = placeOf(*c), movedAt_ = game.seconds();
    }

    void step(Game& game, const GameInput& in) override {
        const Entity* const c = game.world().get(camera_);
        if (!c || !c->present()) return void(camera_ = kNoEntity);
        // Saves were written by players who still sat there though the ship had long landed.
        if (lengthSq(c->origin - now_.at) > 0) movedAt_ = game.seconds();
        if (game.seconds() - movedAt_ > kOver) return void((camera_ = kNoEntity, game.log("the ride is over")));
        now_ = placeOf(*c);
        look_ = hold({look_.yaw + in.yaw, look_.pitch + in.pitch});
    }

    // The ride begins a moment after the player has come there, and he stands right at a way out.
    bool steer(Game& game, GameInput& in) override {
        if (game.seconds() > kBegins || rode_) return false;
        const auto& all = game.world().entities();
        if (std::none_of(all.begin(), all.end(), [](const Entity& e) { return e.className == "idRotatableCamera" && e.present(); })) return false;
        in.forward = in.right = 0, in.jump = in.use = false;
        return true;
    }

    const GameView* seat(float) override {
        if (camera_ == kNoEntity) return nullptr;
        const Vec3 local = forwardFromAngles(look_.yaw, look_.pitch);
        // As things are drawn where they are after the last step, the eye is there too, or they would shake.
        const Vec3 d = now_.axis.toWorld(local);
        view_.eye = now_.at;
        view_.yaw = std::atan2(d.y, d.x), view_.pitch = std::asin(clampf(d.z, -1, 1));
        view_.fovY = 2 * std::atan(std::tan(radians(Game::kHipFov) / 2) * 9 / 16);
        return &view_;
    }

    void hud(const Game&, HudState& h) override {
        if (camera_ != kNoEntity && bare_) h.objective.clear();
    }

    struct Shape {
        EntityId entity;
        uint32_t mesh;
        std::vector<JointMatrix> palette;
    };
    struct Look {
        float yaw = 0, pitch = 0;
    };
    struct Place {
        Vec3 at;
        Axis axis;
    };
    static Place placeOf(const Entity& e) { return {e.origin, e.axis}; }
    Look hold(Look l) const { return {clampf(l.yaw, low_.yaw, std::max(low_.yaw, high_.yaw)), clampf(l.pitch, low_.pitch, std::max(low_.pitch, high_.pitch))}; }

    std::vector<Shape> shapes_;
    EntityId camera_ = kNoEntity;
    Look look_, low_, high_;
    Place now_;
    double movedAt_ = 0;
    GameView view_;
    bool bare_ = false, rode_ = false;
};

}  // namespace

std::unique_ptr<GamePart> makeRidePart() { return std::make_unique<RidePart>(); }

}  // namespace rage::game
