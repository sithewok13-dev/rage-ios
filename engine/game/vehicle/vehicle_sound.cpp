#include "engine/game/vehicle/vehicle_sound.h"

namespace rage::game {
namespace {
constexpr float kSilent = -45;  // quieter than this a loop is not worth playing
constexpr float kGone = -60;
constexpr float kWaits = 0.35f; // seconds that it is kept
float decibels(float share) { return share > 0.004f ? 20 * std::log10(share) : -60; }
}  // namespace

VehicleSound::VehicleSound(SoundSystem& sounds, const VehicleSpec& spec, uint64_t owner) : sounds_(sounds), spec_(spec), owner_(owner) {
    const VehicleSpec::Sounds& s = spec.sounds;
    for (const std::string* name : {&s.idle, &s.start, &s.boost, &s.boostOverlay, &s.landing[0], &s.landing[1], &s.landing[2]}) sounds_.preload(*name);
    for (const VehicleSpec::Gear& g : s.gears) sounds_.preload(g.loaded), sounds_.preload(g.unloaded);
    sounds_.preload(s.surfaces[10].roll);
}

void VehicleSound::silence() {
    for (Loop* l : {&idle_, &loaded_, &unloaded_, &roll_, &skid_, &wind_, &scrape_}) sounds_.stop(l->handle, 0.3f), *l = Loop();
    sounds_.stop(boost_, 0.2f), sounds_.stop(overlay_, 0.2f);
    boost_ = overlay_ = 0, scraping_ = 0;
    running_ = false;
}

void VehicleSound::keep(Loop& l, const std::string& sound, float db, float semitones, Vec3 at) {
    const bool wanted = !sound.empty() && db >= kSilent;
    if (l.handle && !wanted && l.volume > kGone) sounds_.fade(l.handle, kGone, 0.12f), l.volume = kGone;
    l.silent = wanted ? 0 : l.silent + dt_;
    if ((wanted && sound != l.sound) || l.silent > kWaits) {
        sounds_.stop(l.handle, 0.12f);
        l = Loop();
    }
    if (!wanted) return;
    if (!l.handle || !sounds_.playing(l.handle)) {
        PlayOptions o = rage::at(at);
        o.owner = owner_;
        o.channel = "";
        o.fadeIn = 0.08f;
        l.sound = sound;
        l.handle = sounds_.play(sound, o);
        l.volume = 0;
    }
    sounds_.setPosition(l.handle, at);
    sounds_.setSpeed(l.handle, semitonesToRatio(semitones));
    if (std::fabs(db - l.volume) > 0.2f) sounds_.fade(l.handle, db, 0.05f), l.volume = db;
}

void VehicleSound::once(const std::string& sound, Vec3 at, float db) {
    if (sound.empty()) return;
    PlayOptions o = rage::at(at);
    o.owner = owner_;
    o.volumeDb = db;
    sounds_.play(sound, o);
}

void VehicleSound::enter(const Vehicle& v) {
    running_ = true, started_ = 0;
    once(spec_.sounds.start, v.middle());
}

void VehicleSound::leave(const Vehicle& v) {
    silence();
    once(spec_.sounds.stop, v.middle());
}

void VehicleSound::update(const Vehicle& v, const std::vector<VehicleEvent>& events, float dt) {
    const VehicleSpec::Sounds& s = spec_.sounds;
    dt_ = dt;
    const Vec3 at = v.middle();
    const float fast = std::fabs(v.speed()), share = clampf(fast / spec_.maxSpeed, 0, 1.3f);
    for (const VehicleEvent& e : events) {
        switch (e.type) {
        case VehicleEvent::Type::Landed: once(s.landing[e.strength < 350 ? 0 : e.strength < 800 ? 1 : 2], e.at, clampf(decibels(e.strength / 700), -14, 0)); break;
        case VehicleEvent::Type::Crashed: once(s.crash, e.at, clampf(decibels(e.strength / 600), -16, 0)); break;
        case VehicleEvent::Type::BoostStarted: {
            PlayOptions o = rage::at(at);
            o.owner = owner_;
            boost_ = sounds_.play(s.boost, o), boosting_ = 0;
            break;
        }
        case VehicleEvent::Type::BoostEnded:
            sounds_.stop(boost_, s.boostFade), sounds_.stop(overlay_, s.boostFade);
            boost_ = overlay_ = 0;
            break;
        case VehicleEvent::Type::BoostEmpty: once(s.boostEmpty, at); break;
        case VehicleEvent::Type::BoostFull:
            if (running_) once(s.boostFull, at);
            break;
        case VehicleEvent::Type::Recovered: break;
        }
    }
    if (v.boosting()) {
        boosting_ += dt;
        if (!overlay_ && boosting_ >= s.boostOverlayDelay && !s.boostOverlay.empty()) {
            PlayOptions o = rage::at(at);
            o.owner = owner_;
            overlay_ = sounds_.play(s.boostOverlay, o);
        }
        sounds_.setPosition(boost_, at), sounds_.setPosition(overlay_, at);
    }

    // The engine: one recording under load and one without, crossfaded by the throttle, both tuned by speed.
    if (running_) {
        started_ += dt;
        load_ += (v.throttle() - load_) * std::min(1.0f, dt * 8);
        const float awake = clampf(started_ / 0.8f, 0, 1);
        const VehicleSpec::Gear* gear = nullptr;
        float from = 0;
        for (const VehicleSpec::Gear& g : s.gears) {
            gear = &g;
            if (fast <= g.maxSpeed) break;
            if (&g != &s.gears.back()) from = g.maxSpeed;
        }
        const float idling = clampf(1 - share * 5, 0, 1) * (1 - 0.7f * load_);
        keep(idle_, s.idle, decibels(idling * awake), share * 6, at);
        if (gear) {
            float turns = clampf((fast - from) / std::max(1.0f, gear->maxSpeed - from), 0, 1.35f);
            // Wheels in the air and a stopped vehicle at full throttle both let the engine race.
            if (v.groundedWheels() == 0) turns = std::max(turns, 0.8f * load_);
            turns = std::max(turns, 0.12f * load_);
            const float pitch = gear->minPitch + (gear->maxPitch - gear->minPitch) * turns + (v.boosting() ? 12 * std::log2(std::max(0.5f, s.boostPitch)) : 0);
            const float volume = gear->minVolume + (gear->maxVolume - gear->minVolume) * std::min(1.0f, std::max(turns, 0.5f * load_)) + decibels(awake * (1 - 0.9f * idling));
            keep(loaded_, gear->loaded, volume + decibels(std::sqrt(load_)), pitch, at);
            keep(unloaded_, gear->unloaded, volume + decibels(std::sqrt(1 - load_)), pitch, at);
        }
    } else {
        for (Loop* l : {&idle_, &loaded_, &unloaded_}) keep(*l, "", -90, 0, at);
    }

    // The ground.
    float slip = 0;
    uint32_t surface = 10;
    int grounded = 0;
    for (const Vehicle::Wheel& w : v.wheels())
        if (w.grounded) slip = std::max(slip, w.slip), surface = w.surfaceType, ++grounded;
    const SurfaceSounds& ground = s.surfaces[surface < kSurfaceTypes ? surface : 10];
    const bool rolling = grounded > 0 && fast > 20;
    keep(roll_, ground.roll, rolling ? s.rollVolume(share) : -90, s.rollPitch(share), at);
    keep(skid_, ground.skid, grounded > 0 && slip > 60 ? s.skidVolume(clampf(slip / 500, 0.1f, 1)) : -90, 0, at);
    keep(wind_, s.wind, running_ && fast > 100 ? s.windVolume(share) : -90, s.windPitch(share), at);
    scraping_ = std::max(v.scraping(), scraping_ * std::exp(-dt / 0.2f));
    keep(scrape_, ground.scrape, scraping_ > 40 ? decibels(clampf(scraping_ / 500, 0, 1)) : -90, 0, at);
}

}  // namespace rage::game
