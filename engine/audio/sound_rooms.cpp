#include "engine/audio/sound_rooms.h"

#include <algorithm>
#include <cmath>

namespace rage {
namespace {

// Guesses, in world units.
constexpr float kReach = 3200, kLost = 4200;  // farther away than this no new one counts, and the last one ends
constexpr float kSkyHeight = 3000;    // more than the highest hall
constexpr float kUpAndDown = 2;     // another floor is another room sooner than the far end of this one
constexpr float kOtherSky = 2.5f;   // as if it was that many times as far away
constexpr float kNearer = 0.8f;     // the new one must be clearly nearer when the old one is in sight as well

}  // namespace

EchoParams roomEcho(const std::function<double(const char*, double)>& value) {
    EchoParams p;
    p.roomDb = float(value("RoomGain", double(p.roomDb)));
    p.roomHighDb = float(value("RoomHFGain", double(p.roomHighDb)));
    const double decay = value("DecayTime", 149), high = value("DecayHFTime", 179);
    p.decay = float(decay / 100);
    p.highRatio = decay > 0 && high > 0 ? float(std::min(decay / high, 1.0)) : 1;  // no air lets the treble ring longer
    p.reflectionsDb = float(value("ReflectionsGain", double(p.reflectionsDb)));
    p.reflectionsDelay = float(value("ReflectionsDelay", 7) / 1000);
    p.reverbDb = float(value("ReverbGain", double(p.reverbDb)));
    p.reverbDelay = float(value("ReverbDelay", 11) / 1000);
    p.diffusion = float(value("Diffusion", 1));
    p.density = float(value("Density", 1));
    p.highHz = float(value("HFReference", 5000));
    return p;
}

void SoundRooms::add(int id, Vec3 position, const EchoParams& echo) {
    if (isFinite(position)) rooms_.push_back({id, position, echo});
}

int SoundRooms::look(Vec3 ear, const Sight& sees, const Present& present) {
    int traces = 0;
    const auto sky = [&](Vec3 at) { return ++traces, sees(at, at + Vec3{0, 0, kSkyHeight}) ? Sky::Open : Sky::Covered; };
    const auto there = [&](int i) { return i >= 0 && (!present || present(rooms_[size_t(i)].id)); };
    const Sky here = sky(ear);
    const auto far = [&](int i) {
        const Room& r = rooms_[size_t(i)];
        Vec3 d = r.at - ear;
        d.z *= kUpAndDown;
        return length(d) * (r.sky != Sky::Unknown && r.sky != here ? kOtherSky : 1);
    };
    if (!there(now_)) now_ = -1;

    int first[kTracesPerProbe];
    int count = 0;
    for (int i = 0; i < int(rooms_.size()); ++i) {
        const float d = far(i);
        if (d > kReach || !there(i)) continue;
        int k = std::min(count, kTracesPerProbe - 1);
        if (count == kTracesPerProbe && far(first[k]) <= d) continue;
        for (; k > 0 && far(first[k - 1]) > d; --k) first[k] = first[k - 1];
        first[k] = i;
        count = std::min(count + 1, kTracesPerProbe);
    }
    // What is over the nearest ones is found out one at a time, and counts from the next look on.
    for (int k = 0; k < count && traces < 2; ++k)
        if (Room& r = rooms_[size_t(first[k])]; r.sky == Sky::Unknown) r.sky = sky(r.at);

    for (int k = 0; k < count && traces + 1 < kTracesPerProbe; ++k) {
        if (!(++traces, sees(ear, rooms_[size_t(first[k])].at))) continue;
        const int seen = first[k];
        if (now_ < 0 || seen == now_ || far(seen) < far(now_) * kNearer) return seen;
        return sees(ear, rooms_[size_t(now_)].at) ? now_ : seen;
    }
    if (now_ < 0) return count > 0 && !begun_ ? first[0] : -1;
    // Out of a room that nobody marked the end of.
    const Room& last = rooms_[size_t(now_)];
    if (length(last.at - ear) > kLost || (last.sky == Sky::Covered && here == Sky::Open)) return -1;
    return now_;
}

bool SoundRooms::update(float seconds, Vec3 ear, const Sight& sees, const Present& present) {
    if (rooms_.empty() || !sees || !isFinite(ear)) return false;
    if ((wait_ -= seconds) > 0) return false;
    wait_ = kProbeSeconds;
    const int before = now_, found = look(ear, sees, present);
    // A look through a door in passing is not enough.
    if (begun_ && found != now_ && found != next_) return next_ = found, now_ != before;
    const bool fresh = !begun_ || found != before;
    begun_ = true, now_ = next_ = found;
    return fresh;
}

}  // namespace rage
