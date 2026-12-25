#import "PlaySession.h"

#include "engine/scene/level_provider.h"

using namespace rage;

bool PlaySession::load(const std::string& gameFolder, const std::string& levelId, std::string& error) {
    return game::loadGameAssets(gameFolder, game::mapOfLevel(levelId), assets_, error);
}

bool PlaySession::bind(Scene& scene, std::string& error) {
    assets_.bind(scene);
    finalize(scene);
    return validate(scene, &error);
}

PlaySession::~PlaySession() {
    // The output reads from the mixer until it has stopped.
    output_.onChange = nil;
    [output_ stop];
    output_ = nil;
}

bool PlaySession::start(std::string& error, game::Campaign* campaign) {
    if (!game_) game_ = std::make_unique<game::Game>(assets_);
    game::GameOptions options;
    options.seed = arc4random();
    options.damageToPlayer = 0.6f;  // aiming with a thumb is harder than with a mouse
    options.aimAssist = radians(2.5f);
    if (campaign) options.story = &campaign->story(), options.noWayTo = campaign->wayCheck();
    if (!game_->start(options, error)) return false;
    if (!sound_) {
        sound_ = std::make_unique<game::GameSound>(assets_);
        output_ = [[AudioOutput alloc] initWithMixer:&sound_->mixer()];
        output_.ignoresSilentSwitch = YES;
        output_.onChange = ^{ this->applyVolume(); };
    }
    sound_->begin(*game_);
    applyVolume();
    frame_.clear();
    game_->draw(frame_);
    return true;
}

void PlaySession::applyVolume() {
    sound_->system().setSuspended(paused_ || !output_.running);
    sound_->system().setGroupVolume(SoundGroup::Music, output_.otherAudioPlaying ? 0 : 1);
}

void PlaySession::setPaused(bool paused) {
    if (paused == paused_ || !sound_) return;
    paused_ = paused;
    if (paused) [output_ stop];
    else [output_ start];
    applyVolume();
}

void PlaySession::update(float dt, const game::GameInput& input) {
    if (!paused_) {
        game_->update(dt, input);
        sound_->update(dt, *game_);
    }
    game_->draw(frame_);
}
