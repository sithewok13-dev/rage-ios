// What the scripts of a level want to be heard and seen; see world/script_machine.h.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

class ScriptPart : public GamePart {
public:
    const char* name() const override { return "script"; }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        const uint64_t owner = uint64_t(self->id);
        if (starts(e.text, "script sound ")) {
            const std::string channel = channelOf(e.text.substr(13));
            if (e.text2.empty()) quiet(g, owner, channel);
            // What belongs to the player is music and the like.
            const Vec3 at = self->id == g.world().player() ? g.playerEye() : self->clip ? self->clipBounds.center() : self->origin;
            if (!e.text2.empty()) g.sound(e.text2, at, owner, channel);
        } else if (starts(e.text, "script say ")) {
            if (g.people()) g.people()->announce(g.world(), self->id, e.text2, e.text.substr(11));
            else g.voice(e.text2, self->origin, owner);
        } else if (e.text == "speaker on" || e.text == "speaker off") {
            if (e.text == "speaker off" || e.text2.empty()) quiet(g, owner, kSpeaker);
            else g.sound(SoundCue{SoundCue::Kind::Play, e.text2, self->origin, true, owner, kSpeaker, e.value > 0});
            // It may have played something else from the start.
            g.sound(SoundCue{SoundCue::Kind::EmitterStop, self->name, self->origin, true, 0, {}, false});
        } else if (starts(e.text, "script fade ")) {
            if (e.value < -30) quiet(g, owner, channelOf(e.text.substr(12)));
        } else if (e.text == "script color" || e.text == "script light") {
            if (self->className != "idLight") return;
            Lamp& l = lamps_[self->id];
            if (e.text == "script light") l.on = e.value > 0;
            else if (std::sscanf(e.text2.c_str(), "%f %f %f", &l.colour.x, &l.colour.y, &l.colour.z) == 3) l.on = true;
        }
    }

    // The light of the level cannot change; lamps that scripts switch glow instead, and what they shine on.
    void draw(Game& g, DynamicFrame& frame, float) override {
        const uint32_t glow = g.assets().effects.glow;
        if (glow == kNone) return;
        const Vec3 eye = g.view().eye;
        for (const auto& [id, l] : lamps_) {
            const Entity* e = g.world().get(id);
            const float strength = std::max({l.colour.x, l.colour.y, l.colour.z});
            if (!l.on || !e || !e->active || !(strength > 0.01f) || lengthSq(e->origin - eye) > 4000.0f * 4000) continue;
            const Vec3 c = l.colour * (1 / std::max(1.0f, strength));
            const float radius = float(e->fields.number("lightRadius.x", 64));
            const bool flat = e->fields.number("lightRadius.z", 64) < 16;  // painted on the floor
            const Vec3 ahead = flat ? Vec3{0, 0, 1} : normalize(eye - e->origin);
            const Vec3 side = flat ? Vec3{0, 1, 0} : normalize(cross({0, 0, 1}, ahead)), up = cross(ahead, side);
            if (!(lengthSq(side) > 0.5f)) continue;
            const float size = clampf(flat ? radius * 2.6f : radius * 1.6f, 8, 400);
            const Vec3 at = e->origin + Vec3{0, 0, flat ? 4.0f : 0.0f};
            Mat4 m;
            for (int i = 0; i < 3; ++i) {
                const float *a = &ahead.x, *s = &side.x, *u = &up.x, *p = &at.x;
                m.m[i] = a[i], m.m[4 + i] = s[i] * size, m.m[8 + i] = u[i] * size, m.m[12 + i] = p[i];
            }
            frame.add(glow, m).tint = {c.x, c.y, c.z, flat ? 0.55f : 0.9f};
        }
    }

private:
    static constexpr const char* kSpeaker = "speaker";
    struct Lamp {
        Vec3 colour{1, 1, 1};
        bool on = false;
    };
    static std::string channelOf(const std::string& c) { return c == "any" ? "" : c; }
    static void quiet(Game& g, uint64_t owner, const std::string& channel) { g.sound(SoundCue{SoundCue::Kind::Stop, {}, {}, false, owner, channel, false}); }

    std::map<EntityId, Lamp> lamps_;
};

}  // namespace

std::unique_ptr<GamePart> makeScriptPart() { return std::make_unique<ScriptPart>(); }

}  // namespace rage::game
