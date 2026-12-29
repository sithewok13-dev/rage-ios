#import "PlaySession.h"
#import "AppSettings.h"
#import <UIKit/UIKit.h>

#include "engine/scene/level_provider.h"

using namespace rage;

bool PlaySession::load(const std::string& gameFolder, const std::string& levelId, const game::CarWishes& wishes, bool opening, const std::set<std::string>& tripLayers, const std::string& language, std::string& error) {
    opening_ = opening, tripLayers_ = tripLayers;
    return game::loadGameAssets(gameFolder, game::mapOfLevel(levelId), assets_, error, wishes, opening, tripLayers, language);
}

bool PlaySession::bind(Scene& scene, std::string& error) {
    assets_.bind(scene);
    finalize(scene);
    return validate(scene, &error);
}

PlaySession::~PlaySession() {
    saveAppDeeds();
    // The output reads from the mixer until it has stopped.
    output_.onChange = nil, output_.onLost = nil;
    [output_ stop];
    output_ = nil;
}

bool PlaySession::start(std::string& error, game::Campaign* campaign) {
    // A new one each time, also in the same level: what the last one had in mind is of no use to it, and it would not forget all.
    game_.reset();
    game_ = std::make_unique<game::Game>(assets_);
    game::GameOptions options;
    options.seed = arc4random();
    options.damageToPlayer = settings_.damageToPlayer(), options.skill = settings_.difficulty;
    options.aimAssist = settings_.assistAngle();
    options.help = settings_.help;
    if (!campaign || campaign->keeps()) options.deeds = &appDeeds();  // what is only tried does not count
    if (campaign) options.story = &campaign->story(), options.noWayTo = campaign->wayCheck(), options.notHere = campaign->fileCheck();
    if (!game_->start(options, error)) return false;
    game_->senses().setAmount(settings_.senses), game_->senses().setShaking(settings_.shakes(UIAccessibilityIsReduceMotionEnabled())), game_->setCalm(settings_.isCalm(systemWantsCalm())), game_->setTears(settings_.gore), game_->setPlaces(settings_.places);
    if (!sound_) {
        sound_ = std::make_unique<game::GameSound>(assets_);
        output_ = [[AudioOutput alloc] initWithMixer:&sound_->mixer()];
        output_.ignoresSilentSwitch = YES;
        output_.onChange = ^{ this->applyVolume(); };
        output_.onLost = ^(BOOL unplugged) { if (this->soundLost_) this->soundLost_(unplugged); };
    }
    sound_->begin(*game_);
    applyVolume();
    frame_.clear();
    game_->draw(frame_);
    return true;
}

void PlaySession::applyVolume() {
    sound_->system().setSuspended(paused_ || !output_.running);
    SoundSystem& s = sound_->system();
    s.setGroupVolume(SoundGroup::Music, output_.otherAudioPlaying ? 0 : settings_.music);
    for (const SoundGroup g : {SoundGroup::Effects, SoundGroup::Ambient, SoundGroup::Interface}) s.setGroupVolume(g, settings_.effects);
    s.setGroupVolume(SoundGroup::Voice, settings_.voices);
    s.setEcho(settings_.echo);
}

void PlaySession::apply(const app::Settings& settings) {
    settings_ = settings;
    if (game_) game_->senses().setAmount(settings_.senses), game_->senses().setShaking(settings_.shakes(UIAccessibilityIsReduceMotionEnabled())), game_->setCalm(settings_.isCalm(systemWantsCalm())), game_->setTears(settings_.gore), game_->setPlaces(settings_.places), game_->tune(settings_.damageToPlayer(), settings_.assistAngle(), settings_.difficulty, settings_.help);
    if (sound_) applyVolume();
}

void PlaySession::setPaused(bool paused) {
    if (paused) saveAppDeeds();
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
        [output_ look];
        if ((sinceDeeds_ += dt) > 3) sinceDeeds_ = 0, saveAppDeeds();
    }
    game_->draw(frame_);
}
