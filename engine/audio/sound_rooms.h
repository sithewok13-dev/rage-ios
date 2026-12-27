// Which room the listener is in, and how that echoes: the "idSoundEnvironment" entities of a level.
//
// What the data says. Each of them is a point with "parms" and no box, model or name of an area:
//   RoomGain, RoomHFGain, ReflectionsGain, ReverbGain   decibels
//   ReflectionsDelay, ReverbDelay                       milliseconds
//   DecayTime, DecayHFTime                              hundredths of a second
//   Diffusion, Density                                  0..1
//   HFReference                                         hertz, 5000 where it is not given
// The units are sure: most of the named ones ("cave", "hangar", "sewerpipe") carry the well-known values of the I3DL2
// rooms of that name. From these also follows that DecayHFTime is not the time of the treble: the ratio between the two
// that I3DL2 has was divided by instead of multiplied with, so the treble takes DecayTime * DecayTime / DecayHFTime.
// `volume` is what the level compiler left there, often negative or without any sense, and DryGain is always 0; neither
// is used.
//
// What is a guess:
// - What the values are when none is given, as for half of them. The two of those that give a RoomGain and little else
//   only make sense if that is what is low otherwise; so such a room is one without an echo, and the rest is as in the
//   "generic" one. They stand in the open, and next to rooms with an echo to mark where it ends.
// - How far each reaches. The original's compiler filled the space around the point up to brushes that are not in the data
//   any more (of the tree of areas only cells for drawing are left, hundreds in each level, without portals). Here it is
//   the nearest one in sight, and the last one for as long as none is: whoever walks round a corner is still in the same
//   room. One under the open sky and one under a roof are hardly ever the same room.
#pragma once
#include <functional>
#include <vector>

#include "engine/audio/echo.h"
#include "engine/core/math.h"

namespace rage {

// From the "parms" block: `value` gives a number of it, or the second argument if it is not there.
EchoParams roomEcho(const std::function<double(const char* name, double otherwise)>& value);

class SoundRooms {
public:
    static constexpr int kTracesPerProbe = 5;
    static constexpr float kProbeSeconds = 0.25f;

    // `id` is for the caller.
    void add(int id, Vec3 position, const EchoParams& echo);
    void clear() { *this = {}; }
    size_t size() const { return rooms_.size(); }

    // Whether one can see from a to b. Asked at most kTracesPerProbe times every kProbeSeconds.
    using Sight = std::function<bool(Vec3 a, Vec3 b)>;
    using Present = std::function<bool(int id)>;  // rooms come and go with layers
    // True when another room begins, or the first one.
    bool update(float seconds, Vec3 ear, const Sight& sees, const Present& present = {});
    const EchoParams& echo() const { return now_ < 0 ? none_ : rooms_[size_t(now_)].echo; }
    int id() const { return now_ < 0 ? -1 : rooms_[size_t(now_)].id; }  // -1: none

private:
    enum class Sky : uint8_t { Unknown, Open, Covered };
    struct Room {
        int id;
        Vec3 at;
        EchoParams echo;
        Sky sky = Sky::Unknown;
    };
    int look(Vec3 ear, const Sight& sees, const Present& present);

    std::vector<Room> rooms_;
    EchoParams none_;
    float wait_ = 0;
    bool begun_ = false;
    int now_ = -1, next_ = -1;  // next_: seen once; it has to be seen again
};

}  // namespace rage
