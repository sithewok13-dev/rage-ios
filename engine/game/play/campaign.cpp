#include "engine/game/play/campaign.h"

#include <algorithm>
#include <ctime>
#include <filesystem>

#include "engine/game/opening/opening_classes.h"
#include "engine/game/story/story_steps.h"

namespace rage::game {

bool Campaign::open(const std::string& gameDir, const std::string& saveFile, std::string& error) {
    auto game = std::make_shared<GameData>();
    if (!game->open(gameDir, GameData::Mode::SinglePlayer, error)) return false;
    auto decls = std::make_shared<DeclLibrary>(DeclLibrary::fromGame(*game));
    open(std::move(decls), saveFile);
    game_ = std::move(game);
    gameDir_ = gameDir;
    return true;
}

void Campaign::open(std::shared_ptr<DeclLibrary> decls, const std::string& saveFile) {
    story_.reset();
    game_.reset();
    gameDir_.clear();
    decls_ = std::move(decls);
    saveFile_ = saveFile;
    newGame();
}

std::string Campaign::text(const std::string& key) {
    if (!stringsRead_ && game_) {
        std::vector<uint8_t> bytes;
        std::string ignored;
        if (game_->readFile("strings/english.lang", bytes, ignored)) strings_.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        stringsRead_ = true;
    }
    return key.empty() ? key : strings_.get(key);
}

bool Campaign::saved(SaveInfo& info, std::string& error) const {
    error.clear();
    std::error_code ec;
    if (saveFile_.empty() || !std::filesystem::exists(saveFile_, ec)) return false;
    std::vector<uint8_t> bytes;
    return readSaveFile(saveFile_, bytes, error) && Story::readInfo(bytes, info, error);
}

void Campaign::newGame(Beginning from) {
    story_ = makeStory();
    if (from == Beginning::Ark) story_->newGameInArk();
    else story_->newGame();
}

std::set<std::string> Campaign::tripLayers() const { return story_->trip() ? story_->trip()->layers : std::set<std::string>{}; }
bool Campaign::opening() const { return openingUnderWay(story_->jobs(), story_->map()); }

bool Campaign::startAt(const std::string& step) {
    newGame(step == "ark" ? Beginning::Ark : Beginning::Hagar);
    return step == "ark" || startAtStep(*story_, *decls_, step);
}

bool Campaign::resume(std::string& error) {
    std::vector<uint8_t> bytes;
    if (!readSaveFile(saveFile_, bytes, error)) return false;
    auto story = makeStory();
    if (!story->load(bytes, error)) return false;
    // Until a level has started, which knows better; the garage asks before that.
    if (std::map<std::string, int> had = Game::belongingsIn(*story); !had.empty())
        story->setItemStore({[had = std::move(had)](const std::string& item) {
                                 const auto it = had.find(lowerName(item));
                                 return it == had.end() ? 0 : it->second;
                             },
                             {}});
    story_ = std::move(story);
    return true;
}

bool Campaign::save(Game& game, std::string& error) {
    return saveFile_.empty() || write(pack(game), error);
}

std::vector<uint8_t> Campaign::pack(Game& game) {
    game.store();
    return story_->save(game.world(), int64_t(std::time(nullptr)));
}

bool Campaign::write(const std::vector<uint8_t>& packed, std::string& error) const {
    if (saveFile_.empty()) return true;
    SaveInfo info;
    std::string why;
    if (!saved(info, why) && !why.empty()) {
        namespace fs = std::filesystem;
        const fs::path file(saveFile_);
        std::error_code ec;
        for (int i = 1; i < 100; ++i) {
            const fs::path old = file.parent_path() / (file.stem().string() + (i == 1 ? " (old)" : " (old " + std::to_string(i) + ")") + file.extension().string());
            if (fs::exists(old, ec)) continue;
            fs::rename(file, old, ec);
            break;
        }
        if (ec) return error = "the saved game that is there cannot be read or put aside: " + ec.message(), false;
    }
    return writeSaveFile(saveFile_, packed, error);
}

void Campaign::leave(Game& game) {
    game.store();
    story_->leave(game.world());
}

std::vector<uint8_t> Campaign::pack() { return story_->save(int64_t(std::time(nullptr))); }

std::string Campaign::missingFor(const std::string& map) const {
    if (!game_ || map.empty()) return {};
    const std::string file = pagesOf(map);
    std::error_code ec;
    if (std::filesystem::is_regular_file(game_->virtualTexturePath(file.substr(file.rfind('/') + 1), ".pages"), ec)) return {};
    return file + ".pages";
}

// The sewers came as an addition and share one file; those with their own names are empty.
std::string Campaign::pagesOf(const std::string& map) {
    const std::string name = map.substr(map.rfind('/') + 1);
    return name.compare(0, 12, "sewer_level_") == 0 ? "dlc/dlc2/virtualtextures/sewer_boneyard_export" : "virtualtextures/" + name;
}

std::string Campaign::missingText(const std::string& file) {
    return "The file " + file + " is missing. Copy it from the game's folder to the same place in the Rage folder here.";
}

std::unique_ptr<Story> Campaign::makeStory() const {
    auto story = std::make_unique<Story>(*decls_);
    // They need races with weapons and races against time.
    const std::string town = "jobs/wasteland1/wellspring/";
    std::set<std::string> closed{town + "starkys_challenge", "jobs/wasteland1/hagar/durars_time_trial"};
    story->jobs().close(std::move(closed));
    return story;
}

bool Campaign::finished(const std::string& map) {
    static const char* const first[] = {"wasteland1", "ghost_hideout", "dam_facility", "wellspring", "scientist", "deadcity1", "deadcity2", "bash_tv_entrance", "bash_tv", "well", "rcbombbase", "prison"};
    static const char* const second[] = {"wasteland2", "subway_town", "mutantcave", "plaza", "distillery"};
    const auto in = [&](const char* where, const auto& all) { return std::any_of(std::begin(all), std::end(all), [&](const char* m) { return map == std::string("game/") + where + "/" + m; }); };
    return map == "game/tracks/dusty8" || in("wasteland1", first) || in("wasteland2", second);
}

std::function<std::string(const std::string& map)> Campaign::wayCheck() const {
    return [this](const std::string& map) {
        if (!finished(map)) return std::string("This place is not finished yet. The way there opens in a later version of the app.");
        const std::string file = missingFor(map);
        return file.empty() ? std::string() : missingText(file);
    };
}

}  // namespace rage::game
