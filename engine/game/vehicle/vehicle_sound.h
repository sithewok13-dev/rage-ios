// The sounds of one vehicle: engine, rolling, skidding, wind, boost, landings.
#pragma once
#include "engine/audio/sound_system.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

class VehicleSound {
public:
    // `owner` tells its sounds from those of other things; any number nobody else uses.
    VehicleSound(SoundSystem& sounds, const VehicleSpec& spec, uint64_t owner);
    ~VehicleSound() { silence(); }
    VehicleSound(const VehicleSound&) = delete;
    VehicleSound& operator=(const VehicleSound&) = delete;

    void enter(const Vehicle& v);  // someone starts the engine
    void leave(const Vehicle& v);
    // Once per frame. `events` are those the vehicle reported since the last call.
    void update(const Vehicle& v, const std::vector<VehicleEvent>& events, float seconds);
    void silence();

private:
    struct Loop {
        SoundHandle handle = 0;
        std::string sound;
        float volume = 0;
        float silent = 0;  // seconds since it was last to be heard
    };
    // Keeps a loop going at this volume and pitch; starts and stops it as needed. One that is wanted again at once goes on
    // instead of beginning anew: wheels leave the ground and slip in fits and starts.
    void keep(Loop& loop, const std::string& sound, float decibels, float semitones, Vec3 at);
    void once(const std::string& sound, Vec3 at, float decibels = 0);

    SoundSystem& sounds_;
    const VehicleSpec& spec_;
    uint64_t owner_;
    bool running_ = false;
    float dt_ = 0, started_ = 0, load_ = 0, boosting_ = 0;
    float scraping_ = 0;  // dies away, or each bump along a wall would begin it anew
    Loop idle_, loaded_, unloaded_, roll_, skid_, wind_, scrape_;
    SoundHandle boost_ = 0, overlay_ = 0;
};

}  // namespace rage::game
