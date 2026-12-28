// One playthrough of a level with a mission: the game, its sound and what it draws. Objective-C++ (ARC).
#pragma once
#import "AudioOutput.h"

#include <memory>
#include <set>
#include <string>

#include "engine/game/app/settings.h"
#include "engine/game/play/campaign.h"
#include "engine/game/play/game_sound.h"

class PlaySession {
public:
    // First three on a background thread, in this order, around loading the level.
    bool load(const std::string& gameFolder, const std::string& levelId, const rage::game::CarWishes& wishes, bool opening, const std::set<std::string>& tripLayers, const std::string& language, std::string& error);  // opening: see Campaign::opening()
    void addTo(rage::LoadOptions& options) { assets_.addTo(options); }
    bool bind(rage::Scene& scene, std::string& error);
    const std::string& loadTimes() const { return assets_.loadTimes; }  // after bind()

    // The rest on the main thread.
    ~PlaySession();
    // Or start over. With a campaign the level is a part of it; without one it is played by itself.
    bool start(std::string& error, rage::game::Campaign* campaign = nullptr);
    // Before the campaign goes back to its save file. start() is next.
    void stop() { game_.reset(); }
    // Volumes, difficulty and help with aiming; at any time.
    void apply(const rage::app::Settings& settings);
    void onSoundLost(void (^then)(BOOL unplugged)) { soundLost_ = then; }  // see AudioOutput.onLost
    bool sounding() const { return output_.running; }
    void pretend(NSString* what) { [output_ pretend:what]; }  // see AudioOutput
    void setPaused(bool paused);  // paused at first; sound comes with the first frame that plays
    void update(float dt, const rage::game::GameInput& input);

    rage::game::Game& game() { return *game_; }
    const std::string& map() const { return assets_.map; }
    const std::set<std::string>& tripLayers() const { return tripLayers_; }  // see Campaign::tripLayers()
    bool opening() const { return opening_; }  // whether it has what only the start of the game needs
    const rage::game::GameAssets& assets() const { return assets_; }
    const rage::DynamicFrame& frame() const { return frame_; }

private:
    void applyVolume();

    rage::game::GameAssets assets_;
    std::unique_ptr<rage::game::Game> game_;
    std::unique_ptr<rage::game::GameSound> sound_;
    AudioOutput* output_ = nil;
    void (^soundLost_)(BOOL unplugged) = nil;
    rage::DynamicFrame frame_;
    rage::app::Settings settings_;
    bool paused_ = true, opening_ = false;
    float sinceDeeds_ = 0;  // since they were written; see AppSettings.h
    std::set<std::string> tripLayers_;
};
