// The clockwork of cinematics: values that move over time, the order of what happens, and which way the camera looks.
// Everything goes by seconds since the start, so it comes out the same at any frame rate.
#pragma once
#include <string>
#include <vector>

#include "engine/anim/character.h"
#include "engine/game/play/game.h"
#include "engine/game/play/script_flights.h"

namespace rage::game {

// Something that goes evenly from one value to another.
class Ramp {
public:
    explicit Ramp(float value = 0) : from_(value), to_(value) {}
    void set(float value) { from_ = to_ = value, seconds_ = 0; }
    void go(float to, double now, float seconds) { from_ = seconds > 0 ? at(now) : to, to_ = to, start_ = now, seconds_ = seconds; }
    float at(double now) const;
    float goal() const { return to_; }

private:
    float from_, to_, seconds_ = 0;
    double start_ = 0;
};

// What a clip does besides moving, by the time since it began.
struct FilmEvent {
    double at = 0;
    const AnimEvent* event = nullptr;
};
// Those with from <= time < to, by time and then in the order they came in.
std::vector<FilmEvent> between(const std::vector<FilmEvent>& events, double from, double to);
void sortByTime(std::vector<FilmEvent>& events);

// A parameter by its position; empty when there are fewer.
const std::string& parameter(const AnimEvent& e, size_t i);
float numberOf(const AnimEvent& e, size_t i, float fallback);

// The angles of someone who looks along `ahead` and whose head points to `up`.
GameView viewAlong(Vec3 eye, Vec3 ahead, Vec3 up);
// Part of the way from one view to another; fade is that of `b`.
GameView blendViews(const GameView& a, const GameView& b, float t);
// From degrees across a 16:9 picture.
float fovFromDegrees(float across);

// A camera that flies along splines and looks at others: idCinematicCamera.
class CameraFlight {
public:
    // Reads its list of cues. `find` gives any entity by name, null if there is none. False for one that does nothing
    // that could be shown, or goes on for ever, as those behind menus do.
    bool read(const Entity& camera, const std::function<const Entity*(const std::string&)>& find);
    float seconds() const { return seconds_; }
    GameView view(float t, float defaultFov) const;
    // Names of entities to set off with from <= time < to.
    std::vector<std::string> triggers(float from, float to) const;

private:
    struct Cue {
        float at = 0;
        Curve path, focus;
        Flight move;  // only its times
        float focusSeconds = 0, focusBlend = 0;
        bool looksAt = false;
        Vec3 target;
        std::vector<std::string> activate;
    };
    Vec3 look(const Cue& c, float t, Vec3 eye) const;

    std::vector<Cue> cues_;
    Ramp fade_;
    std::vector<std::pair<float, std::pair<float, float>>> fades_, zooms_;  // when, to what, how long
    Vec3 origin_, ahead_{1, 0, 0};
    float seconds_ = 0;
};
// The points of an idSplinePath. Those marked as rational splines are pulled by their points instead of going through.
Curve splineOf(const Entity& path);

}  // namespace rage::game
