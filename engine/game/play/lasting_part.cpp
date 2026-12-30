// What goes on and on because something set it off once: the motor of a gate on its way, what a script lets sound at a
// machine, a loudspeaker that was switched on, or off. Nothing would ask for it again after a load, and nothing would be
// quiet that was switched off. So it is written down who sounds, and told anew when the level begins.
//
// Whatever is asked for in every step (Game::hum) comes back by itself, and what a fighter or a gun lets sound belongs to
// what he does, which a save does not keep. Neither is in here: only cues with SoundCue::lasts, and loudspeakers.
#include <algorithm>
#include <cmath>
#include <map>

#include "engine/game/play/part.h"

namespace rage::game {

namespace {

constexpr size_t kMostGoing = 64, kMostSpeakers = 1024;

class LastingPart : public GamePart {
public:
    const char* name() const override { return "lasting sounds"; }

    void heard(Game& g, const SoundCue& c) override {
        using Kind = SoundCue::Kind;
        switch (c.kind) {
        case Kind::Play: {
            const Entity* who = c.owner ? g.world().get(EntityId(c.owner)) : nullptr;
            if (!who || uint64_t(who->id) != c.owner) return;
            const SoundNature n = g.natureOf(c.sound);
            const std::string& channel = c.channel.empty() ? n.channel : c.channel;
            drop([&](const Going& o) { return o.who == who->name && (o.sound == c.sound || (!channel.empty() && o.channel == channel)); });
            if (c.lasts && n.loops && going_.size() < kMostGoing) going_.push_back({who->name, channel, c.sound, c.positioned, 0});
            return;
        }
        case Kind::Stop:
        case Kind::StopLoops: {
            if (going_.empty()) return;
            const Entity* who = g.world().get(EntityId(c.owner));
            if (who && uint64_t(who->id) == c.owner) drop([&](const Going& o) { return o.who == who->name && (c.channel.empty() || o.channel == c.channel); });
            return;
        }
        case Kind::Fade: {
            if (const Entity* who = g.world().get(EntityId(c.owner)))
                for (Going& o : going_)
                    if (o.who == who->name && (c.channel.empty() || o.channel == c.channel)) o.db = c.volumeDb;
            if (!g.world().find(c.sound) || g.world().find(c.sound)->className != "idSound") return;
            if (Speaker* s = speaker(c.sound)) s->db = c.volumeDb;
            return;
        }
        case Kind::EmitterStart:
            if (Speaker* s = speaker(c.sound)) s->set = Set::On, s->sound.clear();
            return;
        case Kind::EmitterStop:
            if (Speaker* s = speaker(c.sound)) s->set = Set::Off, s->sound.clear();
            return;
        case Kind::Speaker:
            // One that says something once is quiet afterwards.
            if (Speaker* s = speaker(c.channel)) *s = {c.loop || g.natureOf(c.sound).loops ? Set::On : Set::Off, c.sound, 0};
            return;
        case Kind::Voice:
        case Kind::Speech:
        case Kind::Announce:
        case Kind::Move: return;
        }
    }

    // The level's own logic says first which loudspeakers it thinks are on; it does not know what a script has done to them.
    void step(Game& g, const GameInput&) override {
        if (!std::exchange(begins_, false)) return;
        const std::vector<Going> going = std::exchange(goingThen_, {});
        const std::map<std::string, Speaker> speakers = std::exchange(speakersThen_, {});
        for (const Going& o : going) {
            const Entity* who = g.world().find(o.who);
            if (!who || !who->active || who->hidden) continue;
            SoundCue c;
            c.sound = o.sound, c.position = who->origin, c.positioned = o.positioned, c.owner = uint64_t(who->id), c.channel = o.channel;
            c.follows = who->id == g.world().player() ? kNoEntity : who->id, c.lasts = true;
            g.sound(c);
            if (o.db != 0) fade(g, *who, o.channel, "", o.db);
        }
        for (const auto& [name, s] : speakers) {
            const Entity* who = g.world().find(name);
            if (!who || !who->active) continue;
            const bool atOnce = !who->fields.boolean("waitForTrigger");
            const std::string own = who->fields.text("soundShader");
            SoundCue c{SoundCue::Kind::EmitterStop, name, who->origin, true, 0, {}, false};
            if (s.set == Set::Off) {
                g.keepSilent(who->id);
                if (atOnce) g.sound(c);
            } else if (s.set == Set::On && !s.sound.empty()) {
                c.kind = SoundCue::Kind::Speaker, c.sound = s.sound, c.channel = name, c.owner = uint64_t(who->id), c.loop = c.loudspeaker = true;
                c.positioned = who->fields.text("parms.soundShaderFlags").find("SSF_GLOBAL") == std::string::npos;
                g.sound(c);
            } else if (s.set == Set::On && !atOnce && (g.natureOf(own).loops || who->fields.text("parms.soundShaderFlags").find("SSF_LOOPING") != std::string::npos)) {
                // What comes again and again has a clock of its own that was saved.
                c.kind = SoundCue::Kind::EmitterStart;
                g.sound(c);
            }
            if (s.db != 0) fade(g, *who, "", name, s.db);
        }
    }

    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (version != 1) return io.fail();
        std::vector<Going> going = begins_ ? goingThen_ : going_;
        going.resize(io.count(going.size(), 14));
        for (Going& o : going) io.io(o.who), io.io(o.channel), io.io(o.sound), io.io(o.positioned), io.io(o.db);
        std::vector<std::pair<std::string, Speaker>> speakers;
        for (const auto& s : begins_ ? speakersThen_ : speakers_) speakers.push_back(s);
        speakers.resize(io.count(speakers.size(), 13));
        for (auto& [name, s] : speakers) io.io(name), io.enumeration(s.set, Set::Off), io.io(s.sound), io.io(s.db);
        if (io.failed()) return;
        const auto sane = [](float& db) { db = std::isfinite(db) ? std::clamp(db, -100.0f, 20.0f) : 0; };
        if (going.size() > kMostGoing) going.resize(kMostGoing);
        for (Going& o : going) sane(o.db);
        goingThen_ = std::move(going);
        speakersThen_.clear();
        for (auto& [name, s] : speakers)
            if (sane(s.db); speakersThen_.size() < kMostSpeakers) speakersThen_.emplace(std::move(name), std::move(s));
    }

private:
    enum class Set : uint8_t { AsMade, On, Off };
    struct Going {
        std::string who, channel, sound;
        bool positioned = true;
        float db = 0;  // what a script has added
    };
    struct Speaker {
        Set set = Set::AsMade;
        std::string sound;  // instead of its own
        float db = 0;
    };

    template <class F>
    void drop(F&& gone) {
        going_.erase(std::remove_if(going_.begin(), going_.end(), gone), going_.end());
    }
    Speaker* speaker(const std::string& name) {
        if (name.empty()) return nullptr;
        if (const auto it = speakers_.find(name); it != speakers_.end()) return &it->second;
        return speakers_.size() < kMostSpeakers ? &speakers_[name] : nullptr;
    }
    static void fade(Game& g, const Entity& who, const std::string& channel, const std::string& speaker, float db) {
        SoundCue c;
        c.kind = SoundCue::Kind::Fade, c.owner = uint64_t(who.id), c.channel = channel, c.sound = speaker, c.volumeDb = db, c.seconds = 0.02f;
        g.sound(c);
    }

    std::vector<Going> going_, goingThen_;  // now; and when the game was saved, until the first step
    std::map<std::string, Speaker> speakers_, speakersThen_;
    bool begins_ = true;
};

}  // namespace

std::unique_ptr<GamePart> makeLastingPart() { return std::make_unique<LastingPart>(); }

}  // namespace rage::game
