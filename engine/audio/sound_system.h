// Plays named sounds in the world. Lives on the game thread and drives a Mixer.
//
//   SoundLibrary library(makeGameSoundSource(game));
//   Mixer mixer(48000);                 // given to the audio output, which calls render()
//   SoundSystem sounds(library, mixer);
//   sounds.play("weapon/pistol/normal/shot_01", at(muzzle));
//   each frame: sounds.setListener(eye, yaw, pitch); sounds.update(dt);
//
// Any number of sounds may be active. The loudest ones get one of the mixer's voices; the others keep
// their place in time silently, and loops out of range do not even stay loaded.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/audio/mixer.h"
#include "engine/audio/sound_library.h"
#include "engine/core/math.h"

namespace rage {

struct SoundListener {
    Vec3 position;
    Vec3 forward{1, 0, 0}, right{0, -1, 0};
};

// Where a sound of unit volume ends up. Distance attenuation is not included.
struct Spatial {
    float gain[2][2];  // as in VoiceParams
    float behind;      // 0 in front to 1 straight behind
};
Spatial spatialize(const SoundListener& listener, Vec3 position, uint32_t channels, float minDistance);

using SoundHandle = uint64_t;  // 0 is no sound; numbers are never reused

struct PlayOptions {
    Vec3 position;
    bool positioned = false;         // false: heard as if it was at the listener
    uint64_t owner = 0;              // entity; needed for channels
    std::string_view channel;        // overrides the declaration's
    const SoundParms* parms = nullptr;  // overrides all of the declaration's parms
    float volumeDb = 0;
    float speed = 1;
    float fadeIn = 0;
    bool loudspeaker = false;        // of the level, not somebody's mouth: walls take less of its words
    bool task = false;               // speech that says what is to be done: all else gives way further
};
inline PlayOptions at(Vec3 position) {
    PlayOptions o;
    o.position = position;
    o.positioned = true;
    return o;
}

class SoundSystem {
public:
    struct Limits {
        int voices = 32;      // at most this many are mixed
        int sameSound = 6;    // copies of one non-looping sound
        int active = 1024;    // including silent ones
    };

    SoundSystem(SoundLibrary& library, Mixer& mixer, Limits limits);
    SoundSystem(SoundLibrary& library, Mixer& mixer) : SoundSystem(library, mixer, Limits()) {}
    ~SoundSystem();
    SoundSystem(const SoundSystem&) = delete;
    SoundSystem& operator=(const SoundSystem&) = delete;

    // 0 if the sound does not exist, or if it does not loop and cannot be heard from here.
    SoundHandle play(std::string_view name, const PlayOptions& options = {});
    // Loads all recordings of a sound ahead of time.
    void preload(std::string_view name);

    void stop(SoundHandle sound, float fade = 0.05f, const char* why = "stopped");  // why: for Life
    void stopOwner(uint64_t owner, std::string_view channel = {}, float fade = 0.05f);  // no channel: all
    // Of all it plays. `db` is added to the volume that each has by itself.
    void fadeOwner(uint64_t owner, std::string_view channel, float db, float seconds);
    void moveOwner(uint64_t owner, Vec3 position);
    void stopLoops(uint64_t owner, float fade = 0.05f);
    void stopAll(float fade = 0.05f);
    bool playing(SoundHandle sound) const { return byHandle_.count(sound) != 0; }
    void setPosition(SoundHandle sound, Vec3 position);
    void setSpeed(SoundHandle sound, float speed);
    // Moves the volume to db over some seconds, for scripts that fade sounds.
    void fade(SoundHandle sound, float db, float seconds);

    void setGroupVolume(SoundGroup group, float gain);  // 0..1, the settings menu
    // Of everything but the interface, music and what is marked SSF_NO_EFFECTS, in decibels: the player is dazed.
    void setWorldVolume(float db) { worldDb_ = db; }
    void setMasterVolume(float gain) { mixer_.setMasterGain(gain); }
    // It is heard from the loudspeaker of a phone, not with headphones: words are a little louder than all else.
    void setSmallSpeaker(bool small) { smallSpeaker_ = small; }
    // How much rooms echo, 0..1; 0 is off and costs nothing.
    void setEcho(float level) { mixer_.setEchoLevel(level); }
    // Pauses everything but interface sounds and music.
    void setPaused(bool paused);
    // While the audio output is stopped, sounds that do not loop are refused instead of piling up.
    void setSuspended(bool suspended) { suspended_ = suspended; }

    void setListener(const SoundListener& listener) { listener_ = listener; }
    void setListener(Vec3 eye, float yaw, float pitch) {
        listener_ = {eye, forwardFromAngles(yaw, pitch), rightFromYaw(yaw)};
    }
    const SoundListener& listener() const { return listener_; }
    // How much of a sound is blocked between two points, 0 to 1. Called for a few sounds per update.
    void setOcclusionTest(std::function<float(Vec3 from, Vec3 to)> test) { occlusionTest_ = std::move(test); }

    void update(float seconds);

    // For the tools: what became of every sound that was asked for, by its name.
    struct Fate {
        SoundGroup group = SoundGroup::Effects;
        int asked = 0;
        int unknown = 0, broken = 0;  // there is no such sound; its recording is missing or cannot be read
        int far = 0;                  // out of range, and therefore not begun
        int refused = 0;              // too many others were there already
        double seconds = 0;           // it was heard
        double crowded = 0;           // seconds without a voice, because louder ones had them all
        float loudest = -100;         // dB: of the recording at the ear, where 0 is a square wave as loud as can be
        float nearest = 1000;         // how near the ear came to it, where 1 is as far as it reaches
    };
    void setReport(std::map<std::string, Fate>* report) { report_ = report; }

    // For the tools: one sound from when it was asked for to its end.
    struct Life {
        SoundHandle handle = 0;  // 0: it never was
        std::string name, sample, channel;
        SoundGroup group = SoundGroup::Effects;
        uint64_t owner = 0;
        bool looping = false, positioned = false, shout = false, task = false, loudspeaker = false;
        Vec3 at;                 // where it was in the end
        double asked = 0, began = -1, ended = 0;  // on the clock of all that update() was given; began: with a voice
        double length = 0;       // of its recording, as fast as it is played; of a loop once round
        double done = 0;         // how much of that was over in the end, heard or not
        double lost = 0;         // of what is said: seconds with a voice in them after that
        double heard = 0, crowded = 0, away = 0;  // seconds with a voice; without, for others are louder; too far or turned down
        float level = -100;      // the most, as Fate::loudest
        float away1 = 0;         // how far from the ear when it was asked for, as Fate::nearest
        // Of what is said, from what the mixer measured, above 400 Hz. Seconds in which there are words; in which they are not
        // below all else; and in which somebody else speaks nearly as loud.
        double words = 0, clear = 0, beside = 0;
        double power = 0;        // at the ears, over `words`
        std::map<std::string, double> under;  // what was the loudest of all else when they were not clear, seconds
        std::map<std::string, double> with;   // who else spoke
        std::string end;         // "over"; why it ended before that; or why it never began
    };
    void setWitness(std::function<void(const Life&)> witness) { witness_ = std::move(witness); }
    // After each render(): what it measured, for the lives of what is said.
    void measured(const Mixer::Meter& meter, double seconds);
    double clock() const { return clock_; }
    // Something was to be heard that is no sound at all.
    void nothingFor(std::string_view name, uint64_t owner, const char* why);

    // What goes on and on now and belongs to somebody, for finding what nobody ends.
    struct Loop {
        SoundHandle handle = 0;
        std::string name;
        uint64_t owner = 0;
    };
    std::vector<Loop> owned() const;

    struct Stats {
        int active = 0, audible = 0, mixed = 0;
    };
    Stats stats() const { return stats_; }
    std::vector<std::pair<std::string, Vec3>> loops(bool everywhere = false) const;  // that are at some place, heard or not
    SoundRandom& random() { return random_; }
    SoundLibrary& library() { return library_; }

private:
    struct Instance {
        SoundHandle handle = 0;
        std::shared_ptr<const SoundDecl> decl;
        SoundParms parms;
        std::string channel;
        uint64_t owner = 0;
        std::shared_ptr<SoundSample> sample;
        Vec3 position;
        bool positioned = false, looping = false, global = false;
        bool loudspeaker = false, task = false;
        bool shout = false;      // the voice of an enemy: no words that one has to hear
        bool fresh = true;       // asked for since the last update
        bool started = false;    // time runs
        bool stopping = false, ended = false, paused = false;
        float volumeDb = 0, speed = 1, userSpeed = 1;
        float fadeDb = 0, fadeTarget = 0, fadeRate = 0;
        float fadeIn = 0, stopTime = 0;
        float occlusion = 0, occlusionTarget = 0;
        bool occlusionKnown = false;
        float level = 0;         // before spatialisation, from the last update
        double frame = 0;        // place in the clip while there is no voice
        int voice = -1;
        SoundHandle waitFor = 0;
        std::string after;
        std::unique_ptr<Life> life;
        float loudestWord = 0;
    };

    Instance* get(SoundHandle sound);
    float distanceGain(const Instance& s, float distance) const;
    float levelOf(const Instance& s) const;
    float nearness(const SoundParms& parms, bool positioned, Vec3 at) const;  // see Fate
    float sendOf(const Instance& s) const;
    VoiceParams voiceParams(const Instance& s) const;
    void dropVoice(Instance& s, float fade);
    void advance(Instance& s, float seconds);
    void updateOcclusion(float seconds);
    bool chooseSample(Instance& s);
    void makeWayForSpeech(size_t mixed, float seconds);

    SoundLibrary& library_;
    Mixer& mixer_;
    Limits limits_;
    SoundRandom random_;
    SoundListener listener_;
    std::function<float(Vec3, Vec3)> occlusionTest_;
    std::vector<std::unique_ptr<Instance>> sounds_;
    std::unordered_map<SoundHandle, Instance*> byHandle_;
    std::unordered_map<const SoundDecl*, SoundPicker> pickers_;
    std::vector<Instance*> order_;
    size_t occlusionNext_ = 0;
    float groupGain_[size_t(SoundGroup::Count)];
    float worldDb_ = 0;
    float yieldDb_ = 0;  // how much all else is turned down while somebody speaks
    float shoutsDb_ = 0; // and what enemies shout
    SoundHandle lastHandle_ = 0;
    bool paused_ = false, suspended_ = false;
    bool smallSpeaker_ = false;
    Stats stats_;
    std::map<std::string, Fate>* report_ = nullptr;
    std::function<void(const Life&)> witness_;
    double clock_ = 0;
    void endLife(Instance& s);
    std::unordered_map<const AudioClip*, float> power_;  // of recordings, for it: the mean, dB
    float powerOf(const AudioClip& clip);
};

}  // namespace rage
