// What the scripts of the levels want to be heard; see world/script_machine.h for what they say. Lights, colours and
// effects that they ask for are not shown yet.
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kSilent = -40;  // decibels; whoever fades to less than this is stopped

// The rest of the text after `begin`, if it begins like that.
bool after(const std::string& text, const char* begin, std::string& rest) {
    const size_t n = std::char_traits<char>::length(begin);
    if (text.compare(0, n, begin) != 0) return false;
    rest = text.substr(n);
    return true;
}

class ScriptPart : public GamePart {
    const char* name() const override { return "script"; }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        const Entity* self = game.world().get(e.entity);
        if (!self) return;
        SoundCue c;
        c.position = self->id == game.world().player() ? game.playerEye() : self->origin;
        c.positioned = self->id != game.world().player();
        c.owner = uint64_t(self->id), c.sound = e.text2;
        std::string channel;
        if (e.text == "speaker on" || e.text == "speaker off") {
            const std::string flags = self->fields.text("parms.soundShaderFlags");
            if (flags.find("SSF_GLOBAL") != std::string::npos) c.positioned = false;
            c.channel = "speaker", c.loop = e.value > 0;
            e.text == "speaker on" ? start(game, c) : stop(game, c);
        } else if (after(e.text, "script sound ", channel)) {
            // What was on that channel makes way by itself.
            c.channel = channel == "SND_CHANNEL_ANY" ? "" : channel;
            c.sound.empty() ? stop(game, c) : start(game, c);
        } else if (after(e.text, "script fade ", channel)) {
            c.channel = channel == "SND_CHANNEL_ANY" ? "" : channel;
            if (e.value <= kSilent) stop(game, c);
        } else if (after(e.text, "script say", channel)) {
            if (!e.text2.empty()) game.voice(e.text2, c.position, c.owner);
        }
    }
    static void start(Game& game, const SoundCue& c) {
        if (!c.sound.empty()) game.sound(c);
    }
    static void stop(Game& game, SoundCue c) {
        c.kind = SoundCue::Kind::Stop, c.sound.clear();
        game.sound(std::move(c));
    }
};

}  // namespace

std::unique_ptr<GamePart> makeScriptPart() { return std::make_unique<ScriptPart>(); }

}  // namespace rage::game
