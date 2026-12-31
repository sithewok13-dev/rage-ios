#include "engine/audio/sound_system.h"

#include <algorithm>
#include <cmath>

namespace rage {
namespace {

constexpr float kInaudible = 0.0006f;       // -64 dB
constexpr float kNear = 64;                 // closer than this, direction fades out
constexpr float kOccludedDb = -9, kOccludedHz = 900;
// How speech is kept understandable. Guesses by measurement: what is louder than the words, over stretches of the story.
constexpr float kSpeechFrom = -9;    // dB; quieter speech is far away, and nothing gives way to it
constexpr float kSpeechOver = 3;     // dB that it is to be over the rest
constexpr float kMostYield = 9;      // dB
constexpr float kTaskFrom = -20, kMostForTask = 15;  // the same for words that say what is to be done
constexpr float kBesideShouts = 3;   // dB less of all while enemies shout and nobody speaks, or the limiter presses everything down
constexpr float kSpeakerWall = 0.35f; // how much of a wall there is for a loudspeaker of the level (a hall has more than one) and for an order
constexpr float kShoutsYield = 0.5f; // the share of that by which enemies' voices are turned down; all of it beside words that say what is to be done
// Heard from a phone. A guess by measurement over two whole games: of the words near by 11 in 100 are under the rest above
// 400 Hz, which is about all that it gives; 3 dB more leave half of them. Bass is no matter: the limiter works for the shots.
constexpr float kSmallSpeakerDb = 3;
constexpr float kOpenHz = 20000;
constexpr float kOnePlace = 48;
constexpr int kOcclusionTestsPerUpdate = 4;

float mixHz(float from, float to, float t) { return from * std::pow(to / from, clampf(t, 0, 1)); }

// Some kinds of sound must not lose their voice to a noisy scene.
float importance(SoundGroup g) {
    switch (g) {
        case SoundGroup::Voice: return 6;
        case SoundGroup::Music:
        case SoundGroup::Interface: return 20;
        case SoundGroup::Ambient: return 0.6f;
        default: return 1;
    }
}

}  // namespace

Spatial spatialize(const SoundListener& l, Vec3 position, uint32_t channels, float minDistance) {
    const Vec3 to = position - l.position;
    const float distance = length(to);
    float side = 0, front = 1;
    if (distance > 1e-3f) {
        const float nearness = std::min(distance / kNear, 1.0f);
        side = clampf(dot(to, l.right) / distance, -1, 1) * nearness;
        front = clampf(dot(to, l.forward) / distance, -1, 1) * nearness;
    }
    Spatial out{};
    out.behind = std::max(0.0f, -front);
    // Equal power, but never completely in one ear, which is tiring on headphones.
    const auto pan = [](float x, float* gain, float scale) {
        const float angle = (clampf(x, -1, 1) * 0.88f + 1) * (kPi / 4);
        gain[0] = std::cos(angle) * scale;
        gain[1] = std::sin(angle) * scale;
    };
    const float level = 1 - 0.12f * out.behind;
    if (channels < 2) {
        pan(side, out.gain[0], level);
    } else {
        // A stereo recording is wide when close and narrows to a point with distance.
        // Both channels then reach the same ear, so they are turned down by up to 3 dB.
        const float narrow = clampf(distance / std::max(minDistance, 1.0f), 0, 1), width = 1 - 0.8f * narrow;
        const float each = level * (1 - 0.29f * narrow);
        pan(side - width, out.gain[0], each);
        pan(side + width, out.gain[1], each);
    }
    return out;
}

SoundSystem::SoundSystem(SoundLibrary& library, Mixer& mixer, Limits limits)
    : library_(library), mixer_(mixer), limits_(limits), random_(0x2545f491) {
    // Some voices are left over for sounds that are fading out.
    limits_.voices = std::clamp(limits_.voices, 1, Mixer::kVoices - 16);
    std::fill(std::begin(groupGain_), std::end(groupGain_), 1.0f);
}

SoundSystem::~SoundSystem() {
    for (auto& s : sounds_) {
        if (s->life && s->life->end.empty()) s->life->end = "all stopped";
        if (s->life) endLife(*s);
        if (s->voice >= 0) mixer_.discard(s->voice);
    }
}

void SoundSystem::nothingFor(std::string_view name, uint64_t owner, const char* why) {
    if (!witness_) return;
    Life l;
    l.name = name, l.owner = owner, l.asked = l.ended = clock_, l.end = why;
    witness_(l);
}

void SoundSystem::endLife(Instance& s) {
    Life& l = *s.life;
    l.ended = clock_, l.at = s.position;
    if (s.voice >= 0) s.frame = mixer_.playFrame(s.voice);
    if (l.end.empty()) l.end = "over";
    if (l.end == "over") l.done = l.length;
    else if (s.sample && s.sample->state() == SoundSample::State::Ready) l.done = std::min(l.length, s.frame / s.sample->clip()->sampleRate / std::max(0.01, double(s.speed * s.userSpeed)));
    // A breath and the room after the last word are no loss.
    if (l.group == SoundGroup::Voice && l.end != "over" && l.done + 0.1 < l.length && s.sample && s.sample->state() == SoundSample::State::Ready) {
        const AudioClip& clip = *s.sample->clip();
        std::vector<double> power;
        int16_t block[AudioClip::kFramesPerBlock * 2];
        for (uint32_t b = 0; b < clip.blockCount(); ++b) {
            clip.decodeBlock(b, block);
            double sum = 0;
            for (uint32_t i = 0; i < AudioClip::kFramesPerBlock * clip.channels; ++i) sum += double(block[i]) * block[i];
            power.push_back(sum);
        }
        const double most = power.empty() ? 0 : *std::max_element(power.begin(), power.end()), each = l.length / double(std::max<size_t>(1, power.size()));
        for (size_t b = size_t(l.done / std::max(each, 1e-6)); b < power.size(); ++b) l.lost += power[b] > 0.003 * most ? each : 0;
    }
    if (witness_) witness_(l);
}

void SoundSystem::measured(const Mixer::Meter& m, double seconds) {
    if (!witness_ || !m.chunks) return;
    double all = 0;
    const auto high = [&](const Instance& s) { return s.voice >= 0 && !s.ended ? double(m.high[s.voice]) / m.chunks : 0; };
    for (const auto& s : sounds_) all += high(*s);
    const auto same = [](const Instance& a, const Instance& b) { return a.decl == b.decl && std::fabs(a.life->asked - b.life->asked) < 0.05; };  // out of several loudspeakers
    for (const auto& s : sounds_) {
        if (!s->life || s->parms.group != SoundGroup::Voice) continue;
        const double own = high(*s);
        double rest = all - own;
        for (const auto& o : sounds_)
            if (o != s && o->life && same(*s, *o)) rest -= high(*o);
        s->loudestWord = std::max(s->loudestWord, float(own));
        // Between the words there is nothing to be understood.
        if (!(own > double(s->loudestWord) * 0.01) || !(own > 1e-10)) continue;
        Life& l = *s->life;
        l.words += seconds, l.power += own * seconds;
        const Instance* most = nullptr;
        for (const auto& o : sounds_) {
            if (o == s || !(high(*o) > 0) || (o->life && same(*s, *o))) continue;
            if (!most || high(*o) > high(*most)) most = o.get();
            if (o->parms.group == SoundGroup::Voice && !o->shout && high(*o) > own * 0.1) l.with[o->decl->name] += seconds;
        }
        double loudest = 0;
        for (const auto& [name, t] : l.with) loudest = std::max(loudest, t);
        l.beside = loudest;
        if (own >= rest) l.clear += seconds;
        else if (most) l.under[most->decl->name] += seconds;
    }
}

SoundSystem::Instance* SoundSystem::get(SoundHandle sound) {
    const auto it = byHandle_.find(sound);
    return it == byHandle_.end() ? nullptr : it->second;
}

float SoundSystem::distanceGain(const Instance& s, float distance) const {
    const SoundParms& p = s.parms;
    if (distance <= p.minDistance) return 1;
    if (distance >= p.maxDistance) return 0;
    const float x = (distance - p.minDistance) / (p.maxDistance - p.minDistance);
    return p.falloff ? p.falloff->at(x) : (1 - x) * (1 - x);
}

float SoundSystem::levelOf(const Instance& s) const {
    const float distance = s.global ? 0.0f : length(s.position - listener_.position);
    const float byDistance = s.global ? 1.0f : distanceGain(s, distance);
    if (!(byDistance > 0)) return 0;
    const bool world = !s.parms.has(SoundParms::NoEffects) && s.parms.group != SoundGroup::Interface && s.parms.group != SoundGroup::Music;
    return byDistance * decibelsToGain(s.volumeDb + s.fadeDb + s.occlusion * kOccludedDb + (world ? worldDb_ : 0)) *
           groupGain_[size_t(s.parms.group)];
}

// How much of it the room gives back. A guess: with distance that gets less only half as fast as the sound itself, since
// the echo comes from the walls around the listener; only at the far end both go to nothing together. What is behind
// something still sounds through the room.
float SoundSystem::sendOf(const Instance& s) const {
    const SoundGroup g = s.parms.group;
    if (s.parms.has(SoundParms::NoEffects) || g == SoundGroup::Interface || g == SoundGroup::Music) return 0;
    // Wind that is everywhere and voices on the radio are not in the room.
    if (s.global && (g == SoundGroup::Ambient || g == SoundGroup::Voice)) return 0;
    const float byDistance = s.global ? 1.0f : distanceGain(s, length(s.position - listener_.position));
    if (!(byDistance > 0)) return 0;
    return std::min(std::sqrt(byDistance), 4 * byDistance) * decibelsToGain(s.volumeDb + s.fadeDb + s.occlusion * kOccludedDb * 0.5f + worldDb_) * groupGain_[size_t(g)];
}

VoiceParams SoundSystem::voiceParams(const Instance& s) const {
    VoiceParams p;
    p.speed = s.speed * s.userSpeed;
    const uint32_t channels = s.sample->clip()->channels;
    float hz = kOpenHz;
    Spatial spatial{};
    if (s.global || s.parms.has(SoundParms::Omnidirectional)) {
        if (channels == 1)
            spatial.gain[0][0] = spatial.gain[0][1] = std::sqrt(0.5f);
        else
            spatial.gain[0][0] = spatial.gain[1][1] = 1;
    } else {
        spatial = spatialize(listener_, s.position, channels, s.parms.minDistance);
        hz = mixHz(hz, 7000, spatial.behind);
    }
    if (!s.global && s.parms.has(SoundParms::DistanceLowPass)) {
        const float from = s.parms.lowPassMinDistance > 0 ? s.parms.lowPassMinDistance : s.parms.minDistance;
        const float span = std::max(s.parms.maxDistance - from, 1.0f);
        const float x = clampf((length(s.position - listener_.position) - from) / span, 0, 1);
        hz = std::min(hz, mixHz(kOpenHz, 500, x * s.parms.lowPassStrength));
    }
    if (s.occlusion > 0) hz = std::min(hz, mixHz(kOpenHz, kOccludedHz, s.occlusion));
    p.lowPassHz = hz < kOpenHz * 0.99f ? hz : 0;
    p.send = sendOf(s);
    const bool yields = s.parms.group != SoundGroup::Voice && s.parms.group != SoundGroup::Interface;
    const float yield = yields || s.shout ? decibelsToGain(yields ? yieldDb_ : shoutsDb_) : 1, level = s.level * yield;
    p.send *= yield;
    // Not where it is decided what gives way, which would then give way less.
    const float words = smallSpeaker_ && s.parms.group == SoundGroup::Voice && !s.shout ? decibelsToGain(kSmallSpeakerDb) : 1;
    for (int c = 0; c < 2; ++c)
        for (int e = 0; e < 2; ++e) p.gain[c][e] = spatial.gain[c][e] * level * words;
    return p;
}

bool SoundSystem::chooseSample(Instance& s) {
    const auto& names = s.decl->samples;
    const size_t n = pickers_[s.decl.get()].pick(names.size(), s.parms.has(SoundParms::Sequential), random_);
    s.sample = library_.request(names[n]);
    s.started = false;
    s.frame = 0;
    return s.sample != nullptr;
}

std::vector<std::pair<std::string, Vec3>> SoundSystem::loops(bool everywhere) const {
    std::vector<std::pair<std::string, Vec3>> all;
    for (const auto& s : sounds_)
        if (s->looping && (everywhere || !s->global) && !s->ended && !s->stopping) all.push_back({s->decl->name, s->position});
    return all;
}

float SoundSystem::nearness(const SoundParms& p, bool positioned, Vec3 at) const {
    return !positioned || p.has(SoundParms::Global) ? 0 : length(at - listener_.position) / std::max(p.maxDistance, 1.0f);
}

SoundHandle SoundSystem::play(std::string_view name, const PlayOptions& o) {
    std::shared_ptr<const SoundDecl> decl = library_.find(name);
    Fate* const fate = report_ ? &(*report_)[decl ? decl->name : std::string(name)] : nullptr;
    if (fate) ++fate->asked, fate->unknown += !decl;
    if (!decl) return nothingFor(name, o.owner, "no such sound"), 0;
    if (int(sounds_.size()) >= limits_.active) {
        if (fate) ++fate->refused;
        nothingFor(decl->name, o.owner, "too many sounds");
        return 0;
    }
    if (fate) {
        const SoundParms& p = o.parms ? *o.parms : decl->parms;
        fate->group = p.group, fate->nearest = std::min(fate->nearest, nearness(p, o.positioned, o.position));
    }

    auto s = std::make_unique<Instance>();
    s->decl = decl;
    s->parms = o.parms ? *o.parms : decl->parms;
    library_.resolve(s->parms);
    s->looping = s->parms.has(SoundParms::Looping);
    s->global = !o.positioned || s->parms.has(SoundParms::Global);
    s->position = o.position;
    s->positioned = o.positioned;
    if (o.positioned && !isFinite(o.position)) return 0;
    s->owner = o.owner;
    s->channel = o.channel.empty() ? s->parms.channel : std::string(o.channel);
    s->volumeDb = s->parms.volume.pick(random_) + o.volumeDb;
    s->speed = semitonesToRatio(s->parms.pitch.pick(random_));
    s->userSpeed = o.speed;
    s->fadeIn = o.fadeIn;
    s->loudspeaker = o.loudspeaker && s->parms.group == SoundGroup::Voice;
    s->task = o.task && s->parms.group == SoundGroup::Voice;
    s->shout = s->parms.group == SoundGroup::Voice && decl->name.find("/ai/") != std::string::npos;

    if (witness_) {
        s->life = std::make_unique<Life>();
        Life& l = *s->life;
        l.name = decl->name, l.channel = s->channel, l.group = s->parms.group, l.owner = s->owner, l.looping = s->looping, l.positioned = !s->global, l.at = s->position;
        l.shout = s->shout, l.task = s->task, l.loudspeaker = s->loudspeaker, l.asked = clock_, l.away1 = nearness(s->parms, o.positioned, o.position);
    }

    if (!s->looping) {
        if (suspended_ || (!s->global && length(s->position - listener_.position) >= s->parms.maxDistance)) {
            if (fate) ++fate->far;
            if (s->life) s->life->end = "too far", s->life->ended = clock_, witness_(*s->life);
            return 0;
        }
        // Of too many the one that is heard least makes room; of equals the oldest.
        Instance* least = nullptr;
        int copies = 0;
        for (auto& other : sounds_) {
            if (other->decl != decl || other->looping || other->stopping) continue;
            // Twice in one moment at one place is only louder.
            if (other->fresh && other->owner == o.owner && (!o.owner || s->channel.empty()) && other->channel == s->channel && other->positioned == o.positioned &&
                (!o.positioned || lengthSq(other->position - o.position) < kOnePlace * kOnePlace))
                return other->handle;
            if (++copies == 1 || levelOf(*other) < 0.7f * levelOf(*least)) least = other.get();
        }
        if (copies >= limits_.sameSound) stop(least->handle, 0.03f, "copies");
    }
    if (s->owner && !s->channel.empty())
        for (size_t i = 0; i < sounds_.size(); ++i)
            if (sounds_[i]->owner == s->owner && sounds_[i]->channel == s->channel) stop(sounds_[i]->handle, 0.03f, "channel");
    // Animations can ask twice for the same loop.
    if (s->owner && s->looping)
        for (size_t i = 0; i < sounds_.size(); ++i)
            if (sounds_[i]->owner == s->owner && sounds_[i]->looping && sounds_[i]->decl == decl) stop(sounds_[i]->handle, 0.03f, "again");

    s->handle = ++lastHandle_;
    if (s->life) s->life->handle = s->handle;
    if (!decl->before.empty() && decl->before != decl->name) {
        PlayOptions b = o;
        b.parms = nullptr;
        b.channel = {};
        b.owner = 0;
        const auto click = library_.find(decl->before);
        // Only simple sounds: one that itself waits for another could go round in circles.
        if (click && click->before.empty() && click->after.empty()) s->waitFor = play(decl->before, b);
    }
    s->after = decl->after;
    // Silent loops load their recording when they come into range.
    if (!s->looping || s->global || levelOf(*s) > kInaudible) chooseSample(*s);
    const SoundHandle handle = s->handle;
    byHandle_[handle] = s.get();
    sounds_.push_back(std::move(s));
    return handle;
}

void SoundSystem::preload(std::string_view name) {
    if (const auto decl = library_.find(name))
        for (const std::string& s : decl->samples) library_.request(s);
}

void SoundSystem::dropVoice(Instance& s, float fade) {
    if (s.voice < 0) return;
    s.frame = mixer_.playFrame(s.voice);
    mixer_.discard(s.voice, fade);
    s.voice = -1;
}

void SoundSystem::stop(SoundHandle sound, float fade, const char* why) {
    Instance* s = get(sound);
    if (!s || s->stopping) return;
    dropVoice(*s, s->paused ? 0.0f : std::max(fade, 0.005f));
    s->stopping = s->ended = true;
    s->after.clear();
    if (s->life && s->life->end.empty()) s->life->end = why;
    if (s->waitFor) stop(s->waitFor, fade, why);
}

void SoundSystem::stopOwner(uint64_t owner, std::string_view channel, float fade) {
    for (size_t i = 0; i < sounds_.size(); ++i)
        if (sounds_[i]->owner == owner && (channel.empty() || sounds_[i]->channel == channel))
            stop(sounds_[i]->handle, fade);
}

void SoundSystem::fadeOwner(uint64_t owner, std::string_view channel, float db, float seconds) {
    for (const auto& s : sounds_)
        if (s->owner == owner && !s->stopping && (channel.empty() || s->channel == channel)) fade(s->handle, db, seconds);
}

void SoundSystem::moveOwner(uint64_t owner, Vec3 position) {
    for (const auto& s : sounds_)
        if (s->owner == owner && s->positioned) setPosition(s->handle, position);
}

void SoundSystem::stopLoops(uint64_t owner, float fade) {
    for (size_t i = 0; i < sounds_.size(); ++i)
        if (sounds_[i]->owner == owner && sounds_[i]->looping) stop(sounds_[i]->handle, fade);
}

std::vector<SoundSystem::Loop> SoundSystem::owned() const {
    std::vector<Loop> out;
    for (const auto& s : sounds_)
        if (s->looping && s->owner && !s->stopping) out.push_back({s->handle, s->decl->name, s->owner});
    return out;
}

void SoundSystem::stopAll(float fade) {
    for (size_t i = 0; i < sounds_.size(); ++i) stop(sounds_[i]->handle, fade, "all stopped");
}

void SoundSystem::setPosition(SoundHandle sound, Vec3 position) {
    if (Instance* s = get(sound); s && isFinite(position)) s->position = position;
}

void SoundSystem::setSpeed(SoundHandle sound, float speed) {
    if (Instance* s = get(sound)) s->userSpeed = speed;
}

void SoundSystem::fade(SoundHandle sound, float db, float seconds) {
    Instance* s = get(sound);
    if (!s) return;
    s->fadeTarget = clampf(db, kSilenceDb, std::max(24.0f, 6 - s->volumeDb));  // some are silent by themselves, and are only heard with that
    if (seconds > 0)
        s->fadeRate = std::fabs(s->fadeTarget - s->fadeDb) / seconds;
    else
        s->fadeDb = s->fadeTarget;
}

void SoundSystem::setGroupVolume(SoundGroup group, float gain) {
    if (group < SoundGroup::Count) groupGain_[size_t(group)] = clampf(gain, 0, 4);
}

void SoundSystem::setPaused(bool paused) { paused_ = paused; }

// Moves time on for a sound without a voice.
void SoundSystem::advance(Instance& s, float seconds) {
    const AudioClip& clip = *s.sample->clip();
    s.frame += double(seconds) * clip.sampleRate * double(s.speed * s.userSpeed);
    if (!s.looping || s.parms.has(SoundParms::Sequential)) {
        if (s.frame < clip.frames) return;
        if (s.looping)
            chooseSample(s);
        else
            s.ended = true;
    } else if (s.frame >= clip.loopEnd) {
        s.frame = clip.loopStart + std::fmod(s.frame - clip.loopStart, double(clip.loopEnd - clip.loopStart));
    }
}

void SoundSystem::updateOcclusion(float seconds) {
    const size_t n = order_.size();
    int tests = 0;
    for (size_t i = 0; i < n; ++i) {
        Instance& s = *order_[(occlusionNext_ + i) % n];
        if (!occlusionTest_ || s.global || s.parms.has(SoundParms::NoOcclusion)) {
            s.occlusionTarget = 0;
            continue;
        }
        if (tests < kOcclusionTestsPerUpdate || !s.occlusionKnown) {
            // A new sound must not begin at the wrong level, so it is always tested.
            s.occlusionTarget = clampf(occlusionTest_(s.position, listener_.position), 0, 1);
            if (s.loudspeaker || s.task) s.occlusionTarget *= kSpeakerWall;
            if (!s.occlusionKnown) s.occlusion = s.occlusionTarget;
            s.occlusionKnown = true;
            if (++tests == kOcclusionTestsPerUpdate) occlusionNext_ = (occlusionNext_ + i + 1) % n;
        }
    }
    for (Instance* s : order_)
        s->occlusion += (s->occlusionTarget - s->occlusion) * (1 - std::exp(-seconds / 0.12f));
    // Only now is the occlusion of new sounds known.
    for (Instance* s : order_)
        if (s->occlusion > 0) s->level = levelOf(*s);
}

float SoundSystem::powerOf(const AudioClip& clip) {
    const auto [it, fresh] = power_.try_emplace(&clip, -100.0f);
    if (!fresh) return it->second;
    double sum = 0;
    size_t n = 0;
    int16_t block[AudioClip::kFramesPerBlock * 2];
    for (uint32_t b = 0; b < clip.blockCount(); ++b) {
        clip.decodeBlock(b, block);
        for (uint32_t i = 0; i < AudioClip::kFramesPerBlock * clip.channels; ++i, ++n) sum += double(block[i]) * block[i];
    }
    return it->second = n ? float(10 * std::log10(std::max(sum / double(n) / (32768.0 * 32768.0), 1e-10))) : -100;
}

// Whoever speaks close by, or to everybody, has to be understood: where all else together is louder, it gives way, by
// kMostYield at most, and further for what the player has to do. Ours; the game's data has something like it only for announcements among many players.
void SoundSystem::makeWayForSpeech(size_t mixed, float seconds) {
    constexpr float kIn = 40, kOut = 9;  // dB per second
    static const float near = decibelsToGain(kSpeechFrom), nearForTask = decibelsToGain(kTaskFrom);
    float said = 0, rest = 0;
    bool shouts = false, task = false;
    for (size_t i = 0; i < mixed; ++i) {
        const Instance& s = *order_[i];
        if (s.paused || s.parms.group == SoundGroup::Interface) continue;
        const float power = s.level * s.level * std::pow(10.0f, s.sample->clip()->loudness / 10);
        if (s.parms.group != SoundGroup::Voice || s.shout) rest += power;
        else if (s.level >= (s.task ? nearForTask : near)) said += power, task |= s.task;
        shouts |= s.shout && s.level >= near;
    }
    const float wanted = said > 0 ? -clampf(10 * std::log10(std::max(rest / said, 1e-6f)) + kSpeechOver, 0, task ? kMostForTask : kMostYield) : shouts ? -kBesideShouts : 0;
    yieldDb_ += clampf(wanted - yieldDb_, -kIn * seconds, kOut * seconds);
    // An order is not to be shouted down either.
    shoutsDb_ += clampf(wanted * (task ? 1 : kShoutsYield) - shoutsDb_, -kIn * seconds, kOut * seconds);
}

void SoundSystem::update(float seconds) {
    seconds = clampf(seconds, 0, 1);
    clock_ += double(seconds);
    mixer_.collect();

    order_.clear();
    const size_t count = sounds_.size();  // sounds added below wait for the next update
    for (size_t i = 0; i < count; ++i) {
        Instance& s = *sounds_[i];
        s.fresh = false;
        if (s.ended) continue;
        s.paused = paused_ && s.parms.group != SoundGroup::Interface && s.parms.group != SoundGroup::Music;
        const float frameSeconds = s.paused || suspended_ ? 0 : seconds;
        if (s.fadeDb != s.fadeTarget) {
            const float step = s.fadeRate * frameSeconds;
            s.fadeDb += clampf(s.fadeTarget - s.fadeDb, -step, step);
        }
        if (s.voice >= 0 && mixer_.finished(s.voice)) {
            mixer_.release(s.voice);
            s.voice = -1;
            // A looping playlist goes on with the next recording.
            if (s.looping)
                chooseSample(s);
            else
                s.ended = true;
        }
        if (s.ended) continue;
        s.level = levelOf(s);
        if (report_) {
            float& nearest = (*report_)[s.decl->name].nearest;
            nearest = std::min(nearest, nearness(s.parms, s.positioned, s.position));
        }
        if (!s.sample) {
            if (s.level <= kInaudible) continue;
            chooseSample(s);
        }
        const SoundSample::State state = s.sample->state();
        if (state == SoundSample::State::Failed) {
            s.ended = true;
            if (report_) ++(*report_)[s.decl->name].broken;
            if (s.life) s.life->end = "cannot be read";
        }
        if (state != SoundSample::State::Ready) continue;
        if (s.waitFor && playing(s.waitFor)) continue;
        s.waitFor = 0;
        if (!s.started) {
            s.started = true;
            const AudioClip& clip = *s.sample->clip();
            if (s.life) s.life->sample = s.sample->name(), s.life->length = double(clip.frames) / clip.sampleRate / std::max(0.01, double(s.speed * s.userSpeed));
            // Equal loops next to each other would otherwise sound like one.
            if (s.looping && !clip.hasIntro() && !s.parms.has(SoundParms::NoRandomOffset) &&
                !s.parms.has(SoundParms::Sequential))
                s.frame = double(random_.below(clip.frames));
        } else if (s.voice < 0) {
            advance(s, frameSeconds);
        }
        if (s.ended || !s.started) continue;
        if (s.level > kInaudible) {
            order_.push_back(&s);
        } else {
            if (s.life) s.life->away += double(frameSeconds);
            dropVoice(s, 0.05f);
            if (s.looping && !s.global && length(s.position - listener_.position) > s.parms.maxDistance * 1.2f) {
                s.sample = nullptr;  // far away: the library may drop the recording
                s.started = false;
            }
        }
    }
    updateOcclusion(seconds);

    // The best get voices. One that already plays is preferred a little, so that two sounds of the same
    // level do not keep replacing each other.
    const auto score = [](const Instance* s) {
        return s->level * importance(s->parms.group) * (s->voice >= 0 ? 1.4f : 1.0f);
    };
    std::sort(order_.begin(), order_.end(), [&](const Instance* a, const Instance* b) {
        // What is said is never left out for noise.
        if ((a->parms.group == SoundGroup::Voice) != (b->parms.group == SoundGroup::Voice)) return a->parms.group == SoundGroup::Voice;
        const float x = score(a), y = score(b);
        return x != y ? x > y : a->handle < b->handle;
    });
    const size_t mixed = std::min(order_.size(), size_t(limits_.voices));
    for (size_t i = mixed; i < order_.size(); ++i) dropVoice(*order_[i], 0.05f);
    makeWayForSpeech(mixed, seconds);
    for (size_t i = 0; report_ && i < order_.size(); ++i) {
        Fate& fate = (*report_)[order_[i]->decl->name];
        (i < mixed ? fate.seconds : fate.crowded) += double(seconds);
        if (i < mixed) fate.loudest = std::max(fate.loudest, 20 * std::log10(std::max(order_[i]->level, 1e-5f)) + powerOf(*order_[i]->sample->clip()));
    }
    for (size_t i = 0; witness_ && i < order_.size(); ++i) {
        Instance& s = *order_[i];
        if (!s.life || s.paused) continue;
        (i < mixed ? s.life->heard : s.life->crowded) += double(seconds);
        if (i < mixed && s.life->began < 0) s.life->began = clock_;
        if (i < mixed) s.life->level = std::max(s.life->level, 20 * std::log10(std::max(s.level, 1e-5f)) + powerOf(*s.sample->clip()));
    }
    stats_ = {int(count), int(order_.size()), 0};
    for (size_t i = 0; i < mixed; ++i) {
        Instance& s = *order_[i];
        const VoiceParams params = voiceParams(s);
        if (s.voice < 0 && !s.paused && !suspended_) {
            const bool loop = s.looping && !s.parms.has(SoundParms::Sequential);
            // Sounds that come in halfway fade in; those that begin keep their attack.
            const float fade = s.fadeIn > 0 ? s.fadeIn : (s.frame > 0 ? 0.05f : 0.0f);
            s.voice = mixer_.start(s.sample->clip(), params, loop, uint32_t(s.frame), fade);
            s.fadeIn = 0;
        } else if (s.voice >= 0) {
            mixer_.setParams(s.voice, params);
        }
        if (s.voice >= 0) {
            mixer_.setPaused(s.voice, s.paused);
            ++stats_.mixed;
        }
    }

    for (size_t i = 0; i < count; ++i) {
        Instance& s = *sounds_[i];
        if (!s.ended || s.after.empty()) continue;
        PlayOptions o;
        o.position = s.position;
        o.positioned = s.positioned;
        const std::string after = std::move(s.after);
        s.after.clear();
        const auto click = library_.find(after);
        if (click && click->before.empty() && click->after.empty()) play(after, o);
    }
    sounds_.erase(std::remove_if(sounds_.begin(), sounds_.end(),
                                 [&](const std::unique_ptr<Instance>& s) {
                                     if (!s->ended) return false;
                                     dropVoice(*s, 0.05f);
                                     if (s->life) endLife(*s);
                                     byHandle_.erase(s->handle);
                                     return true;
                                 }),
                  sounds_.end());
}

}  // namespace rage
