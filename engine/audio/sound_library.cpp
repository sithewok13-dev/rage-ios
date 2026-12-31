#include "engine/audio/sound_library.h"

#include <algorithm>
#include <utility>

#include "engine/core/memory.h"
#include "engine/formats/resources.h"

namespace rage {
namespace {

std::string lowered(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c == '\\') c = '/';
    }
    return out;
}

class GameSoundSource : public SoundSource {
public:
    GameSoundSource(const GameData& game, std::string language) : game_(game), language_(std::move(language)) {}

    bool readDecl(std::string_view type, std::string_view name, std::string& text) const override {
        const GameData::Hit hit = game_.find(type, name);
        std::vector<uint8_t> bytes;
        std::string error;
        if (!hit || hit.entry->file.empty() || !game_.read(hit, bytes, error)) return false;
        text.assign(bytes.begin(), bytes.end());
        return true;
    }

    bool hasSample(std::string_view name) const override {
        const GameData::Hit hit = game_.find("sample", name);
        return hit && !hit.entry->file.empty();
    }

    std::string sampleOfTrack(std::string_view track) const override {
        std::string sample = sampleOfVoiceTrack(track), name = lowered(track), error;
        std::vector<uint8_t> bytes;
        std::string text;
        if (sample.empty() || hasSample(sample) || readDecl("sound", sample.substr(6, sample.size() - 10), text)) return sample;
        const GameData::Hit hit = game_.find("voicetrack", name);
        if (!hit || !game_.read(hit, bytes, error)) return sample;
        std::string said = sampleInVoiceTrack(bytes, language_);
        if (said.empty()) said = sampleInVoiceTrack(bytes, "english");
        return said.empty() ? sample : said;
    }

    double seconds(std::string_view name) const override {
        const GameData::Hit hit = game_.find("sample", name);
        std::vector<uint8_t> bytes;
        std::string error;
        AudioClip clip;
        uint32_t size = 0;
        return hit && !hit.entry->file.empty() && game_.read(hit, bytes, error) && parseIdmsa(bytes.data(), bytes.size(), language_, clip, size, error) ? clip.seconds() : 0;
    }

    bool readSample(std::string_view name, AudioClip& clip, std::string& error) const override {
        const GameData::Hit hit = game_.find("sample", name);
        std::vector<uint8_t> bytes;
        if (!hit || hit.entry->file.empty()) {
            error = "no such recording";
            return false;
        }
        if (!game_.read(hit, bytes, error)) return false;
        uint32_t size = 0;
        return parseIdmsa(bytes.data(), bytes.size(), language_, clip, size, error) &&
               game_.readStream(*hit.entry, language_, bytes, error) &&
               attachAudioData(clip, size, std::move(bytes), error);
    }

private:
    const GameData& game_;
    std::string language_;
};

}  // namespace

std::unique_ptr<SoundSource> makeGameSoundSource(const GameData& game) {
    return std::make_unique<GameSoundSource>(game, game.language());
}

SoundLibrary::SoundLibrary(std::unique_ptr<SoundSource> source, Options options)
    : source_(std::move(source)), options_(options) {
    if (options_.background) thread_ = std::thread([this] { run(); });
}

SoundLibrary::~SoundLibrary() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

std::shared_ptr<const SoundFalloff> SoundLibrary::falloff(const std::string& name) {
    if (name.empty()) return nullptr;
    const auto it = falloffs_.find(name);
    if (it != falloffs_.end()) return it->second;
    std::shared_ptr<SoundFalloff> curve;
    std::string text, error;
    Decl decl;
    if (source_->readDecl("table", name, text) && decl.parse(std::move(text), error)) {
        curve = std::make_shared<SoundFalloff>();
        if (!curve->parse(decl.body())) curve = nullptr;
    }
    return falloffs_[name] = curve;
}

void SoundLibrary::resolve(SoundParms& parms) {
    if (!parms.falloff) parms.falloff = falloff(parms.falloffName);
}

std::shared_ptr<const SoundDecl> SoundLibrary::find(std::string_view name) {
    std::string key = lowered(name);
    const auto it = decls_.find(key);
    if (it != decls_.end()) return it->second;

    auto sound = std::make_shared<SoundDecl>();
    std::string text, error;
    Decl decl;
    if (key.empty())
        sound = nullptr;
    else if (source_->readDecl("sound", key, text)) {
        if (!decl.parse(std::move(text), error) || !sound->parse(decl.body())) sound = nullptr;
    } else {
        // A recording of speech has a declaration of its own, which says how far a voice carries.
        constexpr std::string_view kSpeech = "sound/vo/", kEnd = ".wav";
        if (key.size() > kSpeech.size() + kEnd.size() && key.compare(0, kSpeech.size(), kSpeech) == 0 && key.compare(key.size() - kEnd.size(), kEnd.size(), kEnd) == 0)
            if (const auto speech = find(key.substr(6, key.size() - 6 - kEnd.size()))) return decls_[std::move(key)] = speech;
        sound->samples.push_back(key);
    }
    if (sound) {
        sound->name = key;
        auto& s = sound->samples;
        s.erase(std::remove_if(s.begin(), s.end(), [&](const std::string& f) { return !source_->hasSample(f); }),
                s.end());
        if (s.empty())
            sound = nullptr;
        else
            resolve(sound->parms);
    }
    return decls_[std::move(key)] = sound;
}

std::vector<std::string> SoundLibrary::voiceOverSamples(std::string_view name) {
    std::vector<std::string> out;
    std::string text, error;
    Decl decl;
    if (!source_->readDecl("voiceover", lowered(name), text) || !decl.parse(std::move(text), error)) return out;
    if (const DeclNode* tracks = decl.body().find("edit.tracks"))
        for (const DeclNode& n : tracks->children) {
            std::string sample = source_->sampleOfTrack(n.value());
            if (!sample.empty() && find(sample)) out.push_back(std::move(sample));
        }
    return out;
}

double SoundLibrary::seconds(std::string_view name, bool voiceOver) {
    const auto [it, fresh] = seconds_[voiceOver].try_emplace(lowered(name), 0.0);
    if (!fresh) return it->second;
    if (voiceOver)
        for (const std::string& s : voiceOverSamples(name)) it->second = std::max(it->second, seconds(s, false));
    else if (const auto sound = find(name))
        for (const std::string& s : sound->samples) it->second = std::max(it->second, source_->seconds(lowered(s)));
    return it->second;
}

std::shared_ptr<SoundSample> SoundLibrary::request(std::string_view name) {
    std::string key = lowered(name);
    std::shared_ptr<SoundSample> sample;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::shared_ptr<SoundSample>& slot = samples_[key];
        const bool known = slot != nullptr;
        if (!known) {
            slot = std::make_shared<SoundSample>();
            slot->name_ = std::move(key);
        }
        slot->lastUse_ = ++useCounter_;
        sample = slot;
        if (known) return sample;
        if (options_.background) queue_.push_back(sample);
    }
    if (!options_.background)
        load(*sample);
    else if (thread_.joinable())
        wake_.notify_one();
    else
        thread_ = std::thread([this] { run(); });
    return sample;
}

void SoundLibrary::load(SoundSample& sample) {
    auto clip = std::make_shared<AudioClip>();
    std::string error;
    bool ok = false;
    try {
        ok = source_->readSample(sample.name_, *clip, error);
        if (ok) clip->loudness = meanLoudness(*clip);
    } catch (const std::bad_alloc&) {  // one sound less, and not the end of the game
        ok = false, error = kNoMemory;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (ok) {
        bytes_ += clip->data.size();
        sample.clip_ = std::move(clip);
    } else {
        error_ = sample.name_ + ": " + error;
    }
    sample.state_.store(ok ? SoundSample::State::Ready : SoundSample::State::Failed, std::memory_order_release);
    trim();
}

// Drops the recordings that have not been asked for in the longest time and that nobody holds.
void SoundLibrary::trim() {
    while (bytes_ > options_.cacheBytes) {
        auto oldest = samples_.end();
        for (auto it = samples_.begin(); it != samples_.end(); ++it) {
            const SoundSample& s = *it->second;
            if (it->second.use_count() > 1 || s.state() != SoundSample::State::Ready || s.clip_.use_count() > 1)
                continue;
            if (oldest == samples_.end() || s.lastUse_ < oldest->second->lastUse_) oldest = it;
        }
        if (oldest == samples_.end()) return;
        bytes_ -= oldest->second->clip_->data.size();
        samples_.erase(oldest);
    }
}

void SoundLibrary::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return quit_ || !queue_.empty(); });
        if (quit_) return;
        std::shared_ptr<SoundSample> sample = std::move(queue_.front());
        queue_.pop_front();
        busy_ = true;
        lock.unlock();
        load(*sample);
        sample.reset();
        lock.lock();
        busy_ = false;
        if (queue_.empty()) idle_.notify_all();
    }
}

void SoundLibrary::waitForLoads() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_.wait(lock, [this] { return queue_.empty() && !busy_; });
}

void SoundLibrary::rest() {
    if (!thread_.joinable()) return;
    waitForLoads();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    wake_.notify_all();
    thread_.join();
    quit_ = false;
}

size_t SoundLibrary::bytesLoaded() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return bytes_;
}

std::string SoundLibrary::lastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

std::string SoundSource::sampleOfTrack(std::string_view track) const { return sampleOfVoiceTrack(track); }

// Only as far as the name of the recording; all of it is read by game/story/voice_line.cpp.
std::string sampleInVoiceTrack(const std::vector<uint8_t>& file, std::string_view language) {
    const auto big = [&](size_t at) { return size_t(file[at]) << 24 | size_t(file[at + 1]) << 16 | size_t(file[at + 2]) << 8 | file[at + 3]; };
    const auto is = [&](size_t at, const char* tag) { return file.size() >= 4 && at <= file.size() - 4 && file[at] == 0x1f && std::equal(tag, tag + 3, file.begin() + std::ptrdiff_t(at) + 1); };
    if (!is(0, "VTR") || file.size() < 8) return {};
    const size_t count = big(4);
    size_t at = 0, end = 0;
    for (size_t i = 0; i < count && end == 0; ++i) {
        const size_t entry = 8 + 24 * i;
        if (file.size() < entry + 24) return {};
        const std::string_view name(reinterpret_cast<const char*>(file.data() + entry), 16);
        if (name.substr(0, name.find('\0')) != language) continue;
        const size_t size = big(entry + 16);
        at = big(entry + 20);
        if (at > file.size() || size > file.size() - at) return {};
        end = at + size;
    }
    if (end == 0 || !is(at, "RTV")) return {};
    at += 8;
    // Three texts, the last of them that name; eight bytes of something else before it.
    std::string text;
    for (int i = 0; i < 3; ++i) {
        if (i == 2) at += 8;
        if (at > end || end - at < 4) return {};
        const size_t n = file[at] | size_t(file[at + 1]) << 8 | size_t(file[at + 2]) << 16 | size_t(file[at + 3]) << 24;
        at += 4;
        if (n > end - at) return {};
        text.assign(reinterpret_cast<const char*>(file.data() + at), n), at += n;
    }
    return text.empty() ? text : "sound/" + text + ".wav";
}

std::string sampleOfVoiceTrack(std::string_view track) {
    constexpr std::string_view kPrefix = "voicetrack/", kSuffix = ".vtr";
    if (track.size() <= kPrefix.size() + kSuffix.size() || track.substr(0, kPrefix.size()) != kPrefix ||
        track.substr(track.size() - kSuffix.size()) != kSuffix)
        return {};
    track.remove_prefix(kPrefix.size());
    track.remove_suffix(kSuffix.size());
    return "sound/vo/" + std::string(track) + ".wav";
}

}  // namespace rage
