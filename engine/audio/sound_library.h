// Finds sounds by name and loads their recordings, on a thread of its own or directly.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "engine/audio/audio_clip.h"
#include "engine/audio/sound_decl.h"

namespace rage {

class GameData;

// Where names lead to. The game's archives are one source; tests make up their own.
class SoundSource {
public:
    virtual ~SoundSource() = default;
    // Text of a declaration of this type ("sound", "table", "voiceover"). False if there is none.
    virtual bool readDecl(std::string_view type, std::string_view name, std::string& text) const = 0;
    virtual bool hasSample(std::string_view name) const = 0;
    // The recording of a "voicetrack". Nearly always it has the track's name.
    virtual std::string sampleOfTrack(std::string_view track) const;
    // How long it is, without reading all of it; 0 if that is not known.
    virtual double seconds(std::string_view) const { return 0; }
    // Called from the loader thread.
    virtual bool readSample(std::string_view name, AudioClip& clip, std::string& error) const = 0;
};

// The game must stay open for as long as the source exists.
std::unique_ptr<SoundSource> makeGameSoundSource(const GameData& game);  // in its language

// One recording, perhaps still being loaded.
class SoundSample {
public:
    enum class State : uint32_t { Loading, Ready, Failed };

    const std::string& name() const { return name_; }
    State state() const { return state_.load(std::memory_order_acquire); }
    // Only when Ready.
    const std::shared_ptr<const AudioClip>& clip() const { return clip_; }

private:
    friend class SoundLibrary;
    std::string name_;
    std::atomic<State> state_{State::Loading};
    std::shared_ptr<const AudioClip> clip_;
    uint64_t lastUse_ = 0;
};

class SoundLibrary {
public:
    struct Options {
        bool background = true;             // false: request() loads before it returns
        size_t cacheBytes = 48u << 20;      // recordings not in use are dropped above this
    };

    SoundLibrary(std::unique_ptr<SoundSource> source, Options options);
    explicit SoundLibrary(std::unique_ptr<SoundSource> source) : SoundLibrary(std::move(source), Options()) {}
    ~SoundLibrary();
    SoundLibrary(const SoundLibrary&) = delete;
    SoundLibrary& operator=(const SoundLibrary&) = delete;

    // All of these are for one thread, the game's.

    // Null when there is no such sound or none of its recordings exist. The name of a recording also
    // works. Recordings that are missing from the data (there are many) are left out.
    std::shared_ptr<const SoundDecl> find(std::string_view name);
    std::shared_ptr<SoundSample> request(std::string_view sample);
    // Recordings of a "voiceover" declaration, in order; empty when there is none.
    std::vector<std::string> voiceOverSamples(std::string_view name);
    // The longest of the recordings of a sound, or of a "voiceover"; 0 if that is not known.
    double seconds(std::string_view name, bool voiceOver);
    // A curve such as "sound/falloffs/slow". Null for an unknown name.
    std::shared_ptr<const SoundFalloff> falloff(const std::string& name);
    // Completes the parts of parms that refer to other declarations.
    void resolve(SoundParms& parms);

    void waitForLoads();
    void rest();  // the same, and then there is no thread until something is asked for again: before a copy of this process
    size_t bytesLoaded() const;
    // Why the last recording that failed did so, for example a missing stream file. Empty if none has.
    std::string lastError() const;

private:
    void load(SoundSample& sample);
    void trim();
    void run();

    std::unique_ptr<SoundSource> source_;
    Options options_;
    std::unordered_map<std::string, std::shared_ptr<const SoundDecl>> decls_;
    std::unordered_map<std::string, std::shared_ptr<const SoundFalloff>> falloffs_;
    std::unordered_map<std::string, double> seconds_[2];

    mutable std::mutex mutex_;  // guards what follows
    std::condition_variable wake_, idle_;
    std::unordered_map<std::string, std::shared_ptr<SoundSample>> samples_;
    std::deque<std::shared_ptr<SoundSample>> queue_;
    size_t bytes_ = 0;
    std::string error_;
    uint64_t useCounter_ = 0;
    bool busy_ = false, quit_ = false;
    std::thread thread_;
};

// "voicetrack/english/ai/x.vtr" is recorded in "sound/vo/english/ai/x.wav". Empty if it is not a track.
std::string sampleOfVoiceTrack(std::string_view track);
// The one that the track itself names; empty if that cannot be read.
std::string sampleInVoiceTrack(const std::vector<uint8_t>& file, std::string_view language);

}  // namespace rage
