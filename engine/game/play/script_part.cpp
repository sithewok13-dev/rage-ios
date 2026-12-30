// What the scripts of a level want to be heard and seen; see world/script_machine.h.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kSilent = -40;       // decibels; music that fades to less than this ends
constexpr uint32_t kMoveEvery = 6;  // steps

// The rest of the text after `begin`, if it begins like that.
bool after(const std::string& text, const char* begin, std::string& rest) {
    const size_t n = std::char_traits<char>::length(begin);
    if (text.compare(0, n, begin) != 0) return false;
    rest = text.substr(n);
    return true;
}

class ScriptPart : public GamePart {
public:
    const char* name() const override { return "script"; }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        const Entity* self = game.world().get(e.entity);
        if (!self) return;
        SoundCue c;
        c.position = self->id == game.world().player() ? game.playerEye() : self->origin;
        c.positioned = self->id != game.world().player();
        c.owner = uint64_t(self->id), c.sound = e.text2, c.loudspeaker = self->className == "idSound";
        std::string channel;
        if (e.text == "speaker on" || e.text == "speaker off") {
            const std::string flags = self->fields.text("parms.soundShaderFlags");
            if (flags.find("SSF_GLOBAL") != std::string::npos) c.positioned = false;
            c.channel = self->name, c.loop = e.value > 0;
            // Whatever else wants to play the music of the level goes the same way, so there is never more than one.
            const bool on = e.text == "speaker on";
            if (on ? c.sound.find("music/maps/") != std::string::npos : self->id == music_) {
                // One that plays from the start has something else to end.
                if (!self->fields.boolean("waitForTrigger")) hush(game, *self);
                music_ = on ? self->id : kNoEntity, musicBy_ = on ? self->name : std::string();
                musicOf_ = on ? c.sound : std::string(), musicLoops_ = c.loop, musicFaded_ = false;
                return game.levelMusic(c.sound, c.loop);
            }
            if (!on) return hush(game, *self);
            c.kind = SoundCue::Kind::Speaker;
            start(game, c);
        } else if (after(e.text, "script sound ", channel)) {
            // What was on that channel makes way by itself. On "any" nothing has to.
            c.channel = channel == "any" ? "" : channel;
            c.lasts = true;
            c.sound.empty() ? stop(game, c) : start(game, c);
            if (!c.sound.empty() && c.positioned) follow(*self);
        } else if (after(e.text, "script fade ", channel)) {
            c.channel = channel == "any" ? "" : channel;
            // The music of the level has only one voice: it ends, and begins again.
            if (self->id == music_ && !musicOf_.empty() && (e.value > kSilent) == musicFaded_) {
                musicFaded_ = !musicFaded_;
                return game.levelMusic(musicFaded_ ? std::string() : musicOf_, musicLoops_ && !musicFaded_);
            }
            if (self->id == music_) return;
            c.kind = SoundCue::Kind::Fade, c.sound = self->name;
            c.volumeDb = float(e.value), c.seconds = clampf(float(std::atof(e.text2.c_str())), 0.02f, 60);
            game.sound(c);
        } else if (after(e.text, "script say", channel)) {
            if (e.text2.empty()) return;
            if (game.people()) game.people()->announce(game.world(), self->id, e.text2, channel.empty() ? channel : channel.substr(1));
            else game.voice(e.text2, c.position, c.owner);
        } else if (e.text == "flare") {
            game.flare(self->id);
        } else if (e.text == "script pose" && game.people()) {
            game.people()->sendTo(self->id, e.text2);
        } else if ((e.text == "script color" || e.text == "script light") && self->className == "idLight") {
            // One that is thrown on the walls shows by that.
            if (self->fields.text("lightClass") == "LIGHT_BLENDED_ONLY") return game.world().setHidden(self->id, e.text == "script light" && !(e.value > 0));
            const auto [it, fresh] = lamps_.try_emplace(self->id);
            Lamp& l = it->second;
            const auto part = [&](const char* name) { return float(self->fields.number(name, 1)); };
            if (fresh) l.colour = {part("lightColor.r"), part("lightColor.g"), part("lightColor.b")};
            if (e.text == "script light") l.on = e.value > 0;
            else if (std::sscanf(e.text2.c_str(), "%f %f %f", &l.colour.x, &l.colour.y, &l.colour.z) == 3) l.on = true;
        }
    }

    // Who has the music, or it could not be switched off after a load.
    void begin(Game& game) override {
        const Entity* e = musicBy_.empty() ? nullptr : game.world().find(musicBy_);
        if (!e) return musicOf_.clear();
        music_ = e->id;
    }
    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (version != 1) return io.fail();
        std::string by = musicBy_, of = musicOf_;
        bool loops = musicLoops_, faded = musicFaded_;
        io.io(by), io.io(of), io.io(loops), io.io(faded);
        if (!io.failed()) musicBy_ = by, musicOf_ = of, musicLoops_ = loops, musicFaded_ = faded;
    }

    // Sounds go along with what they are fixed to.
    void step(Game& game, const GameInput&) override {
        if (++steps_ % kMoveEvery) return;
        if (!looked_) {
            looked_ = true;
            for (const Entity& e : game.world().entities())
                if (e.className == "idSound" && !e.fields.text("bindInfo.bindParent").empty()) speakers_.emplace_back(e.id, e.origin);
        }
        for (std::vector<std::pair<EntityId, Vec3>>* of : {&speakers_, &sounding_})
            for (auto& [id, at] : *of) {
                const Entity* e = game.world().get(id);
                if (!e || lengthSq(e->origin - at) < 4) continue;
                at = e->origin;
                SoundCue c{SoundCue::Kind::Move, e->name, at, true, uint64_t(id), {}, false};
                game.sound(std::move(c));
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
            // Whoever stands in its light sees what it shines on, not a disc across the whole picture.
            const float away = flat ? 1 : clampf(length(at - eye) / size * 2 - 1, 0, 1);
            if (!(away > 0)) continue;
            Mat4 m;
            for (int i = 0; i < 3; ++i) {
                const float *a = &ahead.x, *s = &side.x, *u = &up.x, *p = &at.x;
                m.m[i] = a[i], m.m[4 + i] = s[i] * size, m.m[8 + i] = u[i] * size, m.m[12 + i] = p[i];
            }
            frame.add(glow, m).tint = {c.x, c.y, c.z, flat ? 0.55f : 0.9f * away};
        }
    }

private:
    struct Lamp {
        Vec3 colour{1, 1, 1};
        bool on = false;
    };
    static void start(Game& game, const SoundCue& c) {
        if (!c.sound.empty()) game.sound(c);
    }
    static void stop(Game& game, SoundCue c) {
        c.kind = SoundCue::Kind::Stop, c.sound.clear();
        game.sound(std::move(c));
    }

    static void hush(Game& game, const Entity& speaker) {
        SoundCue c;
        c.owner = uint64_t(speaker.id), c.channel = "speaker";
        stop(game, c);
        game.sound(SoundCue{SoundCue::Kind::EmitterStop, speaker.name, speaker.origin, true, 0, {}, false});
    }
    void follow(const Entity& e) {
        for (const auto& [id, at] : sounding_)
            if (id == e.id) return;
        if (sounding_.size() >= 32) sounding_.erase(sounding_.begin());
        sounding_.emplace_back(e.id, e.origin);
    }

    std::map<EntityId, Lamp> lamps_;
    EntityId music_ = kNoEntity;  // the loudspeaker that has the music of the level
    std::string musicOf_, musicBy_;
    bool musicLoops_ = false, musicFaded_ = false;
    std::vector<std::pair<EntityId, Vec3>> speakers_, sounding_;  // that can move, and where they were last
    bool looked_ = false;
    uint32_t steps_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeScriptPart() { return std::make_unique<ScriptPart>(); }

}  // namespace rage::game
