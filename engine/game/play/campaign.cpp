#include "engine/game/play/campaign.h"

#include <algorithm>
#include <ctime>
#include <filesystem>

#include "engine/formats/rage_level.h"
#include "engine/formats/installation.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/story/save_history.h"
#include "engine/game/story/story_steps.h"
#include "engine/game/world/legend.h"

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
    tried_.clear();
    newGame();
}

std::shared_ptr<Campaign> Campaign::trying(const std::string& name, uint32_t seed) const {
    const TryOut* const what = findTryOut(name);
    if (!what) return nullptr;
    auto c = std::make_shared<Campaign>();
    c->gameDir_ = gameDir_, c->game_ = game_, c->decls_ = decls_, c->tried_ = name;
    // The legends have all that is theirs, and their own of what they share with the story, in the other half of the game.
    if (isLegendMap(what->map) && !gameDir_.empty()) {
        auto game = std::make_shared<GameData>();
        std::string none;
        if (!game->open(gameDir_, GameData::Mode::Multiplayer, none)) return nullptr;
        if (game_) game->preferLanguage(game_->language());
        c->decls_ = std::make_shared<DeclLibrary>(DeclLibrary::fromGame(*game)), c->game_ = std::move(game);
    }
    c->newGame();
    return startTryOut(*what, *c->story_, *c->decls_, seed) ? c : nullptr;
}

std::string Campaign::levelOf(const std::string& map) { return (isLegendMap(map) ? "mp:" : "sp:") + map; }

void Campaign::setLanguage(const std::string& language) {
    if (!game_) return;
    const std::string before = game_->language();
    game_->preferLanguage(language);
    if (game_->language() != before) strings_ = {}, stringsRead_ = false;
}

std::string Campaign::language() const { return game_ ? game_->language() : "english"; }

bool Campaign::fits(const GameAssets& loaded) const {
    return loaded.map == map() && loaded.wishes == carWishes() && loaded.opening == opening() && loaded.tripLayers == tripLayers() && (!loaded.game || !game_ || loaded.game->language() == game_->language());
}

std::string Campaign::text(const std::string& key) {
    if (!stringsRead_ && game_) {
        game_->readStrings([&](std::string_view text) { strings_.load(text); });
        stringsRead_ = true;
    }
    return key.empty() ? key : strings_.get(key);
}

bool Campaign::saved(SaveInfo& info, std::string& error, const std::string& from) const {
    error.clear();
    std::error_code ec;
    const std::string& file = from.empty() ? saveFile_ : from;
    if (file.empty() || !std::filesystem::exists(file, ec)) return false;
    std::vector<uint8_t> bytes;
    return readSaveFile(file, bytes, error) && Story::readInfo(bytes, info, error);
}

void Campaign::newGame(Beginning from) {
    story_ = makeStory();
    if (from == Beginning::Ark) story_->newGameInArk();
    else story_->newGame();
    entered({});
    pack();
}

std::set<std::string> Campaign::tripLayers() const { return story_->trip() ? story_->trip()->layers : std::set<std::string>{}; }
bool Campaign::opening() const { return openingUnderWay(story_->jobs(), story_->map()); }

bool Campaign::startAt(const std::string& step) {
    newGame(step == "ark" ? Beginning::Ark : Beginning::Hagar);
    if (step == "ark") return true;
    story_->forgetEntrances();
    const bool ok = startAtStep(*story_, *decls_, step);
    if (ok) pack();
    return ok;
}

bool Campaign::resume(std::string& error, const std::string& from) {
    std::vector<uint8_t> bytes;
    if (!readSaveFile(from.empty() ? saveFile_ : from, bytes, error)) return false;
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
    entered({});
    return true;
}

bool Campaign::save(Game& game, std::string& error) {
    return !keeps() || saveFile_.empty() || write(pack(game), error);
}

std::vector<uint8_t> Campaign::pack(Game& game) {
    game.store();
    World& world = game.world();
    const std::optional<Vec3> stood = game.stoodLast();
    if (!stood) return story_->save(world, int64_t(std::time(nullptr)));
    const Vec3 at = world.get(world.player())->origin;
    const Axis axis = world.get(world.player())->axis;
    world.setTransform(world.player(), *stood, axis);
    std::vector<uint8_t> packed = story_->save(world, int64_t(std::time(nullptr)));
    world.setTransform(world.player(), at, axis);
    return packed;
}

bool Campaign::write(const std::vector<uint8_t>& packed, std::string& error, const std::string& to) const {
    if (!keeps() || saveFile_.empty()) return true;
    const std::string& target = to.empty() ? saveFile_ : to;
    SaveInfo info;
    std::string why;
    const bool good = saved(info, why, target);
    if (!good && !why.empty()) {
        namespace fs = std::filesystem;
        const fs::path file(target);
        std::error_code ec;
        for (int i = 1; i < 100; ++i) {
            const fs::path old = file.parent_path() / (file.stem().string() + (i == 1 ? " (old)" : " (old " + std::to_string(i) + ")") + file.extension().string());
            if (fs::exists(old, ec)) continue;
            fs::rename(file, old, ec);
            break;
        }
        if (ec) return error = "the saved game that is there cannot be read or put aside: " + ec.message(), false;
    }
    if (SaveInfo is, kept; good && Story::readInfo(packed, is, why)) {
        bool any = false;
        for (const std::string& f : earlierSaves(target))
            if ((any = saved(kept, why, f))) break;
        if (worthKeeping(info, is, any ? &kept : nullptr)) keepEarlier(target);
    }
    if (!writeSaveFile(target, packed, error)) return false;
    deleteSudden(target);  // of whatever game was there
    // Only for a save of the same game. Where it cannot be kept, the next save tries again.
    if (const auto start = waiting()) {
        const std::vector<Entrance> all = Story::readEntrances(packed);
        if (all.empty() || !(all[0] == start->is) || keepEntrance(target, start->packed, all, start->packed == packed)) forgetEntered(start);
    }
    return true;
}

bool Campaign::writeSudden(const std::vector<uint8_t>& packed, std::string& error) const {
    return !keeps() || saveFile_.empty() || writeSaveFile(suddenSave(saveFile_), packed, error);
}

bool Campaign::goBack(const std::string& from, std::string& error) {
    if (!keeps() || saveFile_.empty() || from == saveFile_) return resume(error, from);
    // Read before anything gets another name.
    std::vector<uint8_t> bytes;
    SaveInfo info;
    std::string why;
    if (!readSaveFile(from, bytes, error) || !Story::readInfo(bytes, info, error)) return false;
    if (!resume(error, from)) return false;
    if (SaveInfo last, kept; saved(last, why)) {
        // Unless it is there already.
        const std::string first = earlierSave(saveFile_, 1);
        std::string none;
        if (!saved(kept, none, first) || kept.map != last.map || kept.playSeconds != last.playSeconds || kept.savedAt != last.savedAt) keepEarlier(saveFile_);
    }
    else if (!why.empty()) return true;  // write() puts it aside with the next save
    // Should that fail, the game goes on all the same, and the next save makes up for it.
    // Until then what is gone on from may be nowhere else.
    if (writeSaveFile(saveFile_, bytes, why)) deleteSudden(saveFile_);
    return true;
}

void Campaign::entered(const std::vector<uint8_t>& packed) {
    std::shared_ptr<Entered> e;
    SaveInfo info;
    std::string why;
    if (keeps() && !packed.empty() && Story::readInfo(packed, info, why)) e = std::make_shared<Entered>(Entered{packed, {info.map, info.playSeconds, info.savedAt}});
    const std::lock_guard<std::mutex> lock(enteredMutex_);
    entered_ = std::move(e);
}

std::shared_ptr<const Campaign::Entered> Campaign::waiting() const {
    const std::lock_guard<std::mutex> lock(enteredMutex_);
    return entered_;
}

void Campaign::forgetEntered(const std::shared_ptr<const Entered>& which) const {
    const std::lock_guard<std::mutex> lock(enteredMutex_);
    if (entered_ == which) entered_.reset();
}

std::vector<std::string> Campaign::entranceFiles() const { return keeps() && !saveFile_.empty() ? entranceSaves(saveFile_, story_->entrances()) : std::vector<std::string>(); }

void Campaign::leave(Game& game) {
    story_->settle(game.world());
    game.store();
    story_->leave(game.world());
}

std::vector<uint8_t> Campaign::pack() {
    bool fresh = false;
    std::vector<uint8_t> packed = story_->enter(int64_t(std::time(nullptr)), &fresh);
    if (fresh) entered(packed);
    return packed;
}

std::string Campaign::missingFor(const std::string& map) const {
    if (!game_ || map.empty()) return {};
    if (isLegendMap(map) && !gameDir_.empty()) {
        // Nothing of the other half is there unless somebody wanted these, so all that they cannot do without is looked for.
        for (const std::string& file : {std::string("base/gameresources.resources"), std::string("base/gameresources_mp_01.patch"), std::string("base/streamed.resources"), std::string("virtualtextures/_vmtr.pages"), pagesOf(map) + ".pages"}) {
            std::error_code ec;
            const std::string path = gameDir_ + "/mp/" + file;
            if (!std::filesystem::is_regular_file(path, ec) || (file.find(".pages") != std::string::npos && !pagesWhole(path))) return "mp/" + file;
        }
        return {};
    }
    for (const std::string& file : {pagesOf(map), groundOf(map)}) {
        if (file.empty()) continue;
        std::error_code ec;
        const std::string path = game_->virtualTexturePath(file.substr(file.rfind('/') + 1), ".pages");
        if (!std::filesystem::is_regular_file(path, ec) || !pagesWhole(path)) return file + ".pages";
    }
    return {};
}

// The open country has many of these, each for a piece of it: without one the rest can still be played.
std::string Campaign::groundOf(const std::string& map) {
    if (map == "game/tracks/dusty8") return "virtualtextures/dirttrack_terrain";
    return map.compare(0, 12, "game/online/") == 0 && !isLegendMap(map) ? "virtualtextures/" + map.substr(12) + "_terrain" : std::string();
}

// The sewers came as an addition and share one file; those with their own names are empty.
std::string Campaign::pagesOf(const std::string& map) {
    const std::string name = map.substr(map.rfind('/') + 1);
    return name.compare(0, 12, "sewer_level_") == 0 ? "dlc/dlc2/virtualtextures/sewer_boneyard_export" : "virtualtextures/" + name;
}

std::string Campaign::missingText(const std::string& map, const std::string& file) {
    // The sewers share one file.
    const std::string place = map.find("/sewer_level_") != std::string::npos ? "The sewers are" : "“" + levelTitle(map) + "” is";
    return place + " not on this device yet. To copy it, choose “Copy more of the game” in the menu.\nMissing: " + file.substr(file.rfind('/') + 1);
}

bool Campaign::inFirstPart(const std::string& map) { return map.find("wasteland1/") != std::string::npos || map.find("tracks/") != std::string::npos; }

std::unique_ptr<Story> Campaign::makeStory() const {
    auto story = std::make_unique<Story>(*decls_);
    return story;
}

const std::vector<std::string>& Campaign::openMaps() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> v{"game/tracks/dusty8", "game/online/online_meteor"};
        for (const char* m : {"wasteland1", "ghost_hideout", "dam_facility", "wellspring", "scientist", "deadcity1", "deadcity2", "bash_tv_entrance", "bash_tv", "well", "rcbombbase", "prison", "sewer_level_01", "sewer_level_02", "sewer_level_03", "sewer_level_04", "sewer_level_05", "sewer_level_06", "sewer_level_07"}) v.push_back(std::string("game/wasteland1/") + m);
        for (const char* m : {"wasteland2", "subway_town", "mutantcave", "plaza", "distillery", "power_surge", "jackalcanyon", "authority_base", "sewer_level_08", "sewer_level_09"}) v.push_back(std::string("game/wasteland2/") + m);
        return v;
    }();
    return all;
}

bool Campaign::finished(const std::string& map) {
    return std::find(openMaps().begin(), openMaps().end(), map) != openMaps().end() ||
           (isLegendMap(map) && std::any_of(tryOuts().begin(), tryOuts().end(), [&](const TryOut& t) { return sameName(t.map, map); }));
}

std::function<std::string(const std::string& map)> Campaign::wayCheck() const {
    return [this](const std::string& map) {
        if (!finished(map)) return std::string("You cannot play this place in this version of the app.");
        return fileCheck()(map);
    };
}

std::function<std::string(const std::string& map)> Campaign::fileCheck() const {
    return [this](const std::string& map) {
        const std::string file = finished(map) ? missingFor(map) : std::string();
        return file.empty() ? std::string() : missingText(map, file);
    };
}

}  // namespace rage::game
