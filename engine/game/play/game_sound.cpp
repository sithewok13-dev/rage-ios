#include "engine/game/play/game_sound.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr uint64_t kVehicleOwner = 1ull << 42, kHumOwner = 1ull << 43, kSteered = 1ull << 49;
constexpr size_t kOthers = 3;
constexpr uint64_t kOtherCars = 1ull << 48;  // owners of their sounds; not all of them are entities of the level

// For levels without data to take sounds from.
class NoSounds : public SoundSource {
    bool readDecl(std::string_view, std::string_view, std::string&) const override { return false; }
    bool hasSample(std::string_view) const override { return false; }
    bool readSample(std::string_view, AudioClip&, std::string&) const override { return false; }
};

}  // namespace

GameSound::GameSound(const GameAssets& assets, uint32_t sampleRate) : assets_(assets), mixer_(sampleRate) {
    library_ = std::make_unique<SoundLibrary>(assets.game ? makeGameSoundSource(*assets.game) : std::make_unique<NoSounds>());
    system_ = std::make_unique<SoundSystem>(*library_, mixer_);
    emitters_ = std::make_unique<SoundEmitters>(*system_);
}

GameSound::~GameSound() {
    car_.reset(), others_.clear(), steered_.reset(), steeredIs_ = nullptr;
    emitters_.reset();
}

void GameSound::begin(Game& game) {
    car_.reset(), others_.clear(), steered_.reset(), steeredIs_ = nullptr;
    driving_ = false;
    system_->stopAll();
    voices_.clear(), hums_.clear(), riding_.clear();
    emitters_->clear();
    std::string error;
    if (entities_.root().children.empty()) {
        Decl all;
        all.parse(assets_.entities, error), entities_.parse(textOfEmitters(all), error);
    }
    emitters_->load(entities_);
    World& world = game.world();
    emitters_->setActiveLayers([&world](std::string_view layer) { return world.layerOn(layer); });
    system_->setOcclusionTest([&game](Vec3 from, Vec3 to) { return game.solids().sees(from, to) ? 0.0f : 0.7f; });
    rooms_.clear();
    for (const Entity& e : world.entities())
        if (e.className == "idSoundEnvironment")
            rooms_.add(e.id, e.origin, roomEcho([&e](const char* name, double otherwise) { return e.fields.number(std::string("parms.") + name, otherwise); }));
    mixer_.setEcho(rooms_.echo());
    for (const char* name : {"weapon/pistol/normal/shot_01", "weapon/pistol/ai/set1_shot", "pistol_reload", "projectile/impacts/bullet/stone_01",
                             "projectile/impacts/bullet/flesh_01"})
        system_->preload(name);
}

void GameSound::play(const SoundCue& c, Game& game) {
    PlayOptions o;
    o.position = c.position, o.positioned = c.positioned;
    o.owner = c.owner, o.channel = c.channel, o.volumeDb = c.volumeDb, o.loudspeaker = c.loudspeaker, o.task = c.task;
    const auto takeAlong = [&](SoundHandle sound) {
        if (!sound || c.follows == kNoEntity || !c.positioned) return;
        riding_.erase(std::remove_if(riding_.begin(), riding_.end(), [&](const Riding& r) { return !system_->playing(r.sound); }), riding_.end());
        if (riding_.size() >= 64) riding_.erase(riding_.begin());
        const Entity* const e = game.world().get(c.follows);
        riding_.push_back({sound, c.follows, e ? c.position - e->origin : Vec3{}});
    };
    switch (c.kind) {
    case SoundCue::Kind::Play: {
        // What goes on and on and is nobody's could never be stopped: once through is enough.
        SoundParms once;
        if (const auto decl = c.owner ? nullptr : library_->find(c.sound); decl && decl->parms.has(SoundParms::Looping))
            once = decl->parms, once.flags &= ~uint32_t(SoundParms::Looping), o.parms = &once;
        takeAlong(system_->play(c.sound, o));
        break;
    }
    case SoundCue::Kind::Stop: system_->stopOwner(c.owner, c.channel, 0.4f); break;
    case SoundCue::Kind::StopLoops: system_->stopLoops(c.owner, 0.3f); break;
    case SoundCue::Kind::Voice: {
        const auto [it, fresh] = lines_.try_emplace(c.sound);
        if (fresh) it->second = library_->voiceOverSamples(c.sound);
        if (it->second.empty()) {
            system_->nothingFor(c.sound, c.owner, "no recordings");
            break;
        }
        SoundHandle& speaking = voices_[c.owner];
        system_->stop(speaking, 0.05f, "next line");
        // Not the same line twice in a row.
        speaking = system_->play(it->second[(turn_ += 1 + uint32_t(c.owner) % 3) % it->second.size()], o);
        break;
    }
    case SoundCue::Kind::Speech: {
        SoundHandle& speaking = voices_[c.owner];
        system_->stop(speaking, 0.05f, c.sound.empty() ? "silenced" : "next line");
        speaking = 0;
        if (c.sound.empty()) break;
        // A loudspeaker has a reach of its own; many are heard everywhere.
        if (c.loudspeaker && emitters_->speak(c.channel, c.sound, speaking)) break;
        o.channel = {};
        takeAlong(speaking = system_->play(c.sound, o));
        break;
    }
    case SoundCue::Kind::Announce: {
        const std::vector<std::string> recordings = library_->find(c.sound) ? std::vector<std::string>{c.sound} : library_->voiceOverSamples(c.sound);
        if (!recordings.empty()) emitters_->say(c.channel, recordings[++turn_ % recordings.size()]);
        else system_->nothingFor(c.sound, c.owner, "no recordings");
        break;
    }
    case SoundCue::Kind::EmitterStart: emitters_->trigger(c.sound); break;
    case SoundCue::Kind::EmitterStop: emitters_->stop(c.sound, 0.5f); break;
    case SoundCue::Kind::Speaker:
        // It is where it is now, and as loud and as far to be heard as the level says.
        if (emitters_->setPosition(c.channel, c.position)) return emitters_->on(c.channel, c.sound);
        o.channel = "speaker";
        system_->play(c.sound, o);
        break;
    case SoundCue::Kind::Fade:
        system_->fadeOwner(c.owner, c.channel, c.volumeDb, c.seconds);
        emitters_->fade(c.sound, c.volumeDb, c.seconds);
        break;
    case SoundCue::Kind::Move:
        system_->moveOwner(c.owner, c.position);
        emitters_->setPosition(c.sound, c.position);
        break;
    }
}

void GameSound::update(float dt, Game& game) {
    const GameView v = game.view();
    system_->setListener(v.eye, v.yaw, v.pitch);
    system_->setWorldVolume(game.senses().worldDb());
    if (rooms_.update(dt, v.eye, [&](Vec3 a, Vec3 b) { return game.solids().sees(a, b); }, [&](int id) { const Entity* e = game.world().get(id); return e && e->active; }))
        mixer_.setEcho(rooms_.echo());
    for (const SoundCue& c : game.takeSounds()) play(c, game);
    // People take their voices along.
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        const auto it = voices_.find(uint64_t(b->entity()));
        if (it != voices_.end()) system_->setPosition(it->second, b->eye());
    }
    for (auto& [key, h] : hums_) h.wanted = false;
    for (const Game::Hum& want : game.hums()) {
        Hum& h = hums_[want.key];
        h.wanted = true;
        const float volume = clampf(want.volume, -60, 6);
        if (h.sound != *want.sound || (h.handle && !system_->playing(h.handle))) {  // one that does not exist is not asked for again
            system_->stop(h.handle, 0.2f);
            PlayOptions o = rage::at(want.at);
            o.owner = kHumOwner + want.key;
            o.fadeIn = 0.3f;
            h.sound = *want.sound, h.volume = 0;
            h.handle = system_->play(h.sound, o);
        }
        system_->setPosition(h.handle, want.at);
        system_->setSpeed(h.handle, semitonesToRatio(clampf(want.pitch, -36, 36)));
        if (std::fabs(volume - h.volume) > 0.2f) system_->fade(h.handle, volume, 0.1f), h.volume = volume;
    }
    for (auto it = hums_.begin(); it != hums_.end();) {
        if (!it->second.wanted) system_->stop(it->second.handle, 0.4f);
        it = it->second.wanted ? std::next(it) : hums_.erase(it);
    }
    if (Game::Car* car = game.car()) {
        if (carKind_ != car->kind) car_.reset(), driving_ = false;  // the player got another one
        carKind_ = car->kind;
        if (!car_) car_ = std::make_unique<VehicleSound>(*system_, car->vehicle.spec(), kVehicleOwner);
        if (car->driven != driving_) (driving_ = car->driven) ? car_->enter(car->vehicle) : car_->leave(car->vehicle);
        car_->update(car->vehicle, car->events, dt);
        car->events.clear();
    }
    // The nearest few of the others.
    std::vector<Game::Car*> cars = game.otherCars();
    for (const Riding& r : riding_) {
        const auto car = std::find_if(cars.begin(), cars.end(), [&](const Game::Car* c) { return c->entity == r.on; });
        if (car != cars.end()) system_->setPosition(r.sound, (*car)->vehicle.middle());
        else if (const Entity* e = game.world().get(r.on); e && e->present()) system_->setPosition(r.sound, e->origin + r.beside);
    }
    const auto far = [&](const Game::Car* c) { return lengthSq(c->vehicle.position() - v.eye); };
    cars.erase(std::remove_if(cars.begin(), cars.end(), [&](const Game::Car* c) { return !c->driven || far(c) > 5000.0f * 5000; }), cars.end());
    std::sort(cars.begin(), cars.end(), [&](const Game::Car* a, const Game::Car* b) { return far(a) < far(b); });
    if (cars.size() > kOthers) cars.resize(kOthers);
    others_.erase(std::remove_if(others_.begin(), others_.end(), [&](const auto& o) { return std::find(cars.begin(), cars.end(), o.first) == cars.end(); }), others_.end());
    for (Game::Car* c : cars) {
        auto it = std::find_if(others_.begin(), others_.end(), [&](const auto& o) { return o.first == c; });
        if (it == others_.end()) {
            it = others_.emplace(others_.end(), c, std::make_unique<VehicleSound>(*system_, c->vehicle.spec(), kOtherCars + ++carsHeard_));
            it->second->enter(c->vehicle);
        }
        it->second->update(c->vehicle, c->events, dt);
        c->events.clear();
    }
    std::vector<VehicleEvent> happened;
    const Vehicle* steered = game.steered(happened);
    if (steered != steeredIs_) {
        steered_.reset(), steeredIs_ = steered;
        if (steered) steered_ = std::make_unique<VehicleSound>(*system_, steered->spec(), kSteered), steered_->enter(*steered);
    }
    if (steered) steered_->update(*steered, happened, dt);
    emitters_->update(dt);
    system_->update(dt);
}

}  // namespace rage::game
