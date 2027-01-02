// The game from its beginning, across levels, with a save file. It holds what lasts longer than a level;
// whoever owns it loads the levels:
//
//   Campaign campaign;
//   campaign.open(gameDir, saveFile, error);
//   campaign.newGame() or campaign.resume(error);
//   for (;;) {
//       missing = campaign.missingFor(campaign.map());   // say so and stop if it is not empty
//       load the level sp:<campaign.map()> with loadGameAssets
//       options.story = &campaign.story(), options.noWayTo = campaign.wayCheck(); game.start(options, error);
//       each frame: game.update(...); if (game.takeSaveWish()) campaign.save(game, error);
//       when game.leaving(): campaign.leave(game), and around again
//   }
//
// Everything is for one thread, except that levels may load on another in the meantime.
#pragma once
#include <memory>
#include <mutex>

#include "engine/game/play/game.h"
#include "engine/game/play/tryout.h"
#include "engine/game/story/save_file.h"

namespace rage::game {

class Campaign {
public:
    bool open(const std::string& gameDir, const std::string& saveFile, std::string& error);
    // The same without the game's files, for tests.
    void open(std::shared_ptr<DeclLibrary> decls, const std::string& saveFile);

    // From now on another file; what is under way stays as it is. Not while a write() runs.
    void setSaveFile(const std::string& file) { if (keeps()) saveFile_ = file; }
    const std::string& saveFile() const { return saveFile_; }
    // Another campaign with the same files, at the start of something to try. It has no save file and never gets one: save()
    // and write() do nothing, whoever calls them, so that no saved game can be harmed by it. Null if the game has no such thing.
    std::shared_ptr<Campaign> trying(const std::string& name, uint32_t seed) const;
    bool keeps() const { return tried_.empty(); }
    const std::string& tried() const { return tried_; }  // the name of it

    // What the player would like to hear, if the copy has it; for text(), and what loadGameAssets is to be given.
    void setLanguage(const std::string& language);
    std::string language() const;

    // The game's word for a key, "#str_...", in that language; empty if there is none.
    std::string text(const std::string& key);

    // What the save file holds. False without a file, or with one that is no good; `error` is empty when there
    // simply is none. `from` is another file, one of earlierSaves().
    bool saved(SaveInfo& info, std::string& error, const std::string& from = {}) const;

    enum class Beginning { Hagar, Ark };  // at the first talk, or with the drive that leads there
    void newGame(Beginning from = Beginning::Hagar);
    // Whether the level to load is still in that opening: loadGameAssets has to know.
    bool opening() const;
    std::set<std::string> tripLayers() const;  // of the job that the player is there for, see story/job_trip.h; the level has to be loaded with them
    bool startAt(const std::string& step);  // see story_steps.h; for tools
    // Goes on from the save file. False with a reason, and nothing changes, if that is not possible.
    bool resume(std::string& error, const std::string& from = {});

    Story& story() { return *story_; }
    const std::string& map() const { return story_->map(); }  // of the level to load
    std::string level() const { return levelOf(map()); }      // as LevelInfo::id
    static std::string levelOf(const std::string& map);

    // Call between steps; best when Game::takeSaveWish says so.
    bool save(Game& game, std::string& error);
    // The same in two halves: the second takes a while on some devices, and may run on another thread.
    std::vector<uint8_t> pack(Game& game);
    // A file that is there but cannot be read, because it is from another version perhaps, is not lost: it is kept
    // under another name, "... (old).dat". `to`: into that file instead of saveFile().
    bool write(const std::vector<uint8_t>& packed, std::string& error, const std::string& to = {}) const;
    // What pack() gave when Game::takeSpareWish said so, for an end without warning: beside the save, which stays as it is.
    // Only once something else is safely in the save file, by write() or goBack(), is it deleted.
    bool writeSudden(const std::vector<uint8_t>& packed, std::string& error) const;
    // The player goes on to the next level: map() is that one afterwards.
    void leave(Game& game);
    // After leave(), before the next level is there: a save that goes on where that one is entered. Loading takes the
    // most memory, so it may be the last thing the program does.
    // Beside the save it is kept by the next write() as the start of that level, for whoever gets stuck there: see
    // story/save_history.h. newGame() does the same for the first level.
    std::vector<uint8_t> pack();
    // Goes on with that earlier save or entrance, and makes it the last save: whoever dies next, or closes the app, must not
    // end up again where they wanted to get away from. What was the last save is kept as the newest of the earlier ones.
    bool goBack(const std::string& from, std::string& error);
    // The files of the start of this level and of the one before it; empty where there is none.
    std::vector<std::string> entranceFiles() const;

    // For loadGameAssets: what map() has to be loaded with besides its own things.
    CarWishes carWishes() const { return game::carWishes(*decls_, *story_); }
    // Whether what is loaded will do for map(), so that a saved game needs no loading.
    bool fits(const GameAssets& loaded) const;
    // The file without which there is nothing to see of a level, as "virtualtextures/wasteland1.pages", or empty. One that is
    // only partly there counts as missing: it was not copied to its end.
    std::string missingFor(const std::string& map) const;
    // Levels that can be played from one end to the other. The way into any other is closed in the campaign; looking at
    // it from the list of levels is still possible, and a game that was saved there goes on.
    static const std::vector<std::string>& openMaps();
    static bool finished(const std::string& map);  // one of them
    std::function<std::string(const std::string& map)> wayCheck() const;
    std::function<std::string(const std::string& map)> fileCheck() const;  // only for what can be helped: a file that is missing, of a place that is finished
    // What is copied to begin with, see readFirstPart: the first part of the world, and the tracks.
    static bool inFirstPart(const std::string& map);
    // The file with a level's picture, from the game's folder and without its ending.
    static std::string pagesOf(const std::string& map);
    static std::string groundOf(const std::string& map);  // the one with its ground, where that is another; or empty
    // For people: which place that is, what to do, and on a line of its own the name of its file.
    static std::string missingText(const std::string& map, const std::string& file);

private:
    // Not on the disk yet. Written by the thread that plays, read by the one that saves.
    struct Entered {
        std::vector<uint8_t> packed;
        Entrance is;
    };
    void entered(const std::vector<uint8_t>& packed);
    std::shared_ptr<const Entered> waiting() const;
    void forgetEntered(const std::shared_ptr<const Entered>& which) const;
    mutable std::mutex enteredMutex_;
    mutable std::shared_ptr<const Entered> entered_;

    std::string gameDir_, saveFile_, tried_;
    std::shared_ptr<GameData> game_;  // its own, so that a level can load meanwhile
    std::shared_ptr<DeclLibrary> decls_;
    std::unique_ptr<Story> makeStory() const;  // without the jobs that lead nowhere yet

    std::unique_ptr<Story> story_;
    StringTable strings_;  // read when first asked for
    bool stringsRead_ = false;
};

}  // namespace rage::game
