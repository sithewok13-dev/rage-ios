// Turns the cues of a Game into sounds and plays the ambience placed in its level. Everything runs on the game
// thread; the audio output only takes samples from the mixer.
#pragma once
#include <memory>

#include "engine/audio/sound_emitters.h"
#include "engine/audio/sound_rooms.h"
#include "engine/game/play/game.h"
#include "engine/game/vehicle/vehicle_sound.h"

namespace rage::game {

class GameSound {
public:
    explicit GameSound(const GameAssets& assets, uint32_t sampleRate = 48000);
    ~GameSound();
    // Call when the mission starts (again): stops everything and brings the level's ambience in.
    void begin(Game& game);
    void update(float dt, Game& game);  // plays what the game asked for since the last call

    Mixer& mixer() { return mixer_; }
    SoundSystem& system() { return *system_; }
    EntityId room() const { return rooms_.id(); }  // the one whose echo is heard; kNoEntity: none

private:
    void play(const SoundCue& cue, Game& game);
    const GameAssets& assets_;
    Mixer mixer_;
    std::unique_ptr<SoundLibrary> library_;
    std::unique_ptr<SoundSystem> system_;
    std::unique_ptr<SoundEmitters> emitters_;
    SoundRooms rooms_;
    std::unique_ptr<VehicleSound> car_;
    const void* carKind_ = nullptr;
    std::vector<std::pair<const void*, std::unique_ptr<VehicleSound>>> others_;  // of the nearest other vehicles
    uint64_t carsHeard_ = 0;
    std::unique_ptr<VehicleSound> steered_;  // of what the player steers from afar
    const void* steeredIs_ = nullptr;
    bool driving_ = false;
    Decl entities_;
    std::unordered_map<uint64_t, SoundHandle> voices_;  // people say one thing at a time
    std::unordered_map<std::string, std::vector<std::string>> lines_;
    struct Hum {
        SoundHandle handle = 0;
        std::string sound;
        float volume = 0;
        bool wanted = false;
    };
    std::unordered_map<uint64_t, Hum> hums_;  // see Game::hum
    uint32_t turn_ = 0;
    struct Riding {
        SoundHandle sound;
        EntityId on;
        Vec3 beside;  // from where it is
    };
    std::vector<Riding> riding_;  // sounds that go along with a vehicle or an entity
};

}  // namespace rage::game
