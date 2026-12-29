// The sounds placed in a level: "idSound" entities (looping ambience, sounds that repeat every now and
// then, and sounds that wait for a trigger).
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/audio/sound_system.h"
#include "engine/formats/decl.h"

namespace rage {

struct SoundEmitterDef {
    std::string entity;               // name of the entity
    std::vector<std::string> layers;  // none: always there
    std::string sound;                // name of a sound
    std::string voiceOver;            // or of a "voiceover" declaration
    Vec3 position;
    float wait = 0, random = 0;  // above 0: plays again every wait +- random seconds
    bool waitForTrigger = false;
    // The entity's own "parms". They replace single values of the sound's.
    std::vector<DeclNode> overrides;  // points into the Decl it was read from
};

// Reads one "entity { layers { } entityDef name { } }" block. False if it is not an idSound that plays
// anything or, as a loudspeaker, waits for others to do so.
bool readSoundEmitter(const DeclNode& entity, SoundEmitterDef& out);
// The text of only those entities of a level that are emitters: the others take 30 MB in the wasteland.
std::string textOfEmitters(const Decl& entities);

class SoundEmitters {
public:
    explicit SoundEmitters(SoundSystem& sounds) : sounds_(sounds) {}
    ~SoundEmitters() { clear(); }
    SoundEmitters(const SoundEmitters&) = delete;
    SoundEmitters& operator=(const SoundEmitters&) = delete;

    // Reads all idSound entities of a parsed .entities file. Returns how many of them can play or be spoken through.
    int load(const Decl& entities);
    void clear();

    // Decides which emitters exist; call again when layers change. Null: all of them.
    void setActiveLayers(const std::function<bool(std::string_view)>& isActive);

    // By entity name, for triggers and scripts. False if there is no such emitter.
    bool trigger(std::string_view entity);
    // Another sound or recording out of the same place, with the emitter's own reach and volume. Also for those that have
    // nothing to play by themselves. 0 if there is no such emitter now, or if it cannot be heard from here.
    SoundHandle say(std::string_view entity, const std::string& sound);
    // Words out of it, a recording of the voiceovers: whatever the emitter says about reach and volume counts, the rest is
    // as for the recording, and it stays speech for which others make way. False if there is no such emitter now, or if it
    // says nothing about that: play the recording by itself then.
    bool speak(std::string_view entity, const std::string& recording, SoundHandle& sound);
    // As a script switches it on, with what it plays now; over and over if that is how it is.
    void on(std::string_view entity, const std::string& sound);
    bool stop(std::string_view entity, float fade = 0.05f);
    // `db` is added to its own volume, until it is switched on again.
    void fade(std::string_view entity, float db, float seconds);
    bool setPosition(std::string_view entity, Vec3 position);  // for emitters bound to something that moves
    SoundHandle handle(std::string_view entity) const;

    void update(float seconds);  // before SoundSystem::update

    size_t size() const { return emitters_.size(); }

private:
    struct Emitter {
        std::string entity, sound;
        std::vector<std::string> layers;
        std::vector<std::string> recordings;  // of a voiceover
        SoundPicker picker;
        SoundParms parms, words;
        bool ownWords = false;  // there are such
        Vec3 position;
        float wait = 0, random = 0, countdown = 0;
        float faded = 0;  // decibels
        bool waitForTrigger = false;
        bool active = true, running = false;
        SoundHandle handle = 0;
    };

    void start(Emitter& e);
    void play(Emitter& e);
    Emitter* find(std::string_view entity);

    SoundSystem& sounds_;
    std::vector<Emitter> emitters_;
    std::unordered_map<std::string, size_t> byName_;
};

}  // namespace rage
