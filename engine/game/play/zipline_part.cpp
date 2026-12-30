// What is to be seen of ziplines: the cable, and the grip that runs along it. Game moves the player.
#include <cmath>

#include "engine/anim/pose.h"
#include "engine/game/play/part.h"
#include "engine/game/play/zipline.h"

namespace rage::game {
namespace {

constexpr float kTightens = 0.35f;     // seconds until the cable bears him, and until it is slack again
constexpr float kPixel = 1.0f / 900;   // of the height of the picture; the game does not know how fine it is
constexpr float kGripWithin = 6000;
constexpr float kGripReaches = -54;    // its lowest point, in the model
constexpr uint64_t kHumKey = 0x5a49500000000000ull;

struct Line {
    EntityId id = kNoEntity;
    Zipline zip;
    uint32_t cable = kNone, grip = kNone;
    float scale = 1;
    std::vector<JointMatrix> joints;
    float weight = 0, before = 0;      // on the cable, now and a step ago
    float along = 0, alongBefore = 0;  // share of the way that the grip has covered
    float rest = 0;                    // seconds since it was let go
    float waits = 2;                   // before it runs back
    std::string down;                  // what is heard while it runs, louder the faster it is
    float quiet = 0, loud = 0, slow = 0, fast = 1;  // decibels at these speeds
};

class ZiplinePart : public GamePart {
    const char* name() const override { return "ziplines"; }

    void begin(Game& g) override {
        const auto find = [&](const std::string& name) -> const Entity* { return g.world().find(name); };
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idProp_Zipline") continue;
            Line l;
            l.id = e.id, l.zip = readZipline(e.fields, find);
            if (l.zip.taut.empty()) continue;
            if (const auto it = g.assets().cables.find({l.zip.material, l.zip.sides}); it != g.assets().cables.end()) l.cable = it->second;
            if (const CharacterModel* m = g.assets().model(e.fields.text("renderModelInfo.model")); m && m->mesh != kNone) {
                std::vector<JointMatrix> joints;
                modelMatrices(m->model.skeleton, m->model.skeleton.bind, joints);
                skinningPalette(m->model.skeleton, joints, l.joints);
                if (!l.joints.empty()) l.grip = m->mesh;
            }
            const float scale = float(e.fields.number("renderModelInfo.scale.z", 1));
            l.waits = clampf(float(e.fields.number("ziplineTimings.waitTime", 2000)) / 1000, 0, 60);
            const auto of = [&](const char* key, double otherwise) { return clampf(float(e.fields.number(std::string("ziplineSounds.") + key, otherwise)), -60, 5000); };
            l.down = e.fields.text("ziplineSounds.sndMoveDown");
            l.quiet = std::min(0.0f, of("sndMoveMinVolume", 0)), l.loud = std::min(0.0f, of("sndMoveMaxVolume", 0));
            l.slow = of("sndMoveMinVolumeSpeed", 0), l.fast = std::max(l.slow + 1, of("sndMoveMaxVolumeSpeed", 1));
            l.scale = std::isfinite(scale) ? clampf(scale, 0.05f, 5) : 1;
            lines_.push_back(std::move(l));
        }
    }

    void step(Game& g, const GameInput&) override {
        constexpr float dt = 1.0f / kTicksPerSecond;
        for (Line& l : lines_) {
            l.before = l.weight, l.alongBefore = l.along;
            const bool ridden = g.riding() && g.ridesOn() == l.id;
            l.weight = clampf(l.weight + (ridden ? dt : -dt) / kTightens, 0, 1);
            if (ridden) l.along = nearest(l, g.playerFeet()), l.rest = 0;
            else if (l.along > 0 && (l.rest += dt) > l.waits) l.along = std::max(0.0f, l.along - dt / l.zip.returnSeconds);
            // The way back is a matter of milliseconds in the data: nobody would hear that.
            if (ridden && !l.down.empty()) g.hum(kHumKey + uint64_t(l.id), l.down, g.playerEye(), l.quiet + (l.loud - l.quiet) * clampf((g.rideSpeed() - l.slow) / (l.fast - l.slow), 0, 1), 0);
        }
    }

    // Goes on from where it was: the way is only covered forwards.
    static float nearest(const Line& l, Vec3 p) {
        const auto away = [&](float s) {
            const Vec3 d = l.zip.at(s, 1) - p;
            return d.x * d.x + d.y * d.y;
        };
        const float step = 2 / std::max(1.0f, l.zip.taut.length());
        float s = l.along;
        while (s < 1 && away(s + step) < away(s)) s += step;
        return std::min(s, 1.0f);
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const GameView v = g.picture();
        for (const Line& l : lines_) {
            const Entity* const e = g.world().get(l.id);
            if (!e || !e->present()) continue;
            const float weight = lerp1(l.before, l.weight, ahead), along = lerp1(l.alongBefore, l.along, ahead);
            if (l.cable != kNone) {
                l.zip.pose(weight, v.eye, 2 * std::tan(v.fovY / 2) * kPixel, palette_);
                frame.pose(frame.add(l.cable, Mat4()), palette_.data(), palette_.size());
            }
            if (l.grip == kNone) continue;
            const Vec3 at = along > 0 ? l.zip.at(along, weight) : e->origin;
            if (lengthSq(at - v.eye) > kGripWithin * kGripWithin) continue;
            // Where he takes hold and lets go his head is beside it.
            const Vec3 d = v.eye - at;
            if (g.riding() && g.ridesOn() == l.id && d.x * d.x + d.y * d.y < 40 * 40 && d.z > kGripReaches * l.scale - 8) continue;
            Mat4 m;
            const Vec3 rows[4] = {e->axis.x * l.scale, e->axis.y * l.scale, e->axis.z * l.scale, at};
            for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
            frame.pose(frame.add(l.grip, m), l.joints.data(), l.joints.size());
        }
    }

    static float lerp1(float a, float b, float t) { return a + (b - a) * t; }

    std::vector<Line> lines_;
    std::vector<PaletteMatrix> palette_;
};

}  // namespace

std::unique_ptr<GamePart> makeZiplinePart() { return std::make_unique<ZiplinePart>(); }

}  // namespace rage::game
