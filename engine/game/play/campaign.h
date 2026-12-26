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

#include "engine/game/play/game.h"
#include "engine/game/story/save_file.h"

namespace rage::game {

class Campaign {
public:
    bool open(const std::string& gameDir, const std::string& saveFile, std::string& error);
    // The same without the game's files, for tests.
    void open(std::shared_ptr<DeclLibrary> decls, const std::string& saveFile);

    // What the save file holds. False without a file, or with one that is no good; `error` is empty when there
    // simply is none.
    bool saved(SaveInfo& info, std::string& error) const;

    void newGame();
    bool startAt(const std::string& step);  // see story_steps.h; for tools
    // Goes on from the save file. False with a reason, and nothing changes, if that is not possible.
    bool resume(std::string& error);

    Story& story() { return *story_; }
    const std::string& map() const { return story_->map(); }  // of the level to load
    std::string level() const { return "sp:" + map(); }        // as LevelInfo::id

    // Call between steps; best when Game::takeSaveWish says so.
    bool save(Game& game, std::string& error);
    // The same in two halves: the second takes a while on some devices, and may run on another thread.
    std::vector<uint8_t> pack(Game& game);
    // A file that is there but cannot be read, because it is from another version perhaps, is not lost: it is kept
    // under another name, "... (old).dat".
    bool write(const std::vector<uint8_t>& packed, std::string& error) const;
    // The player goes on to the next level: map() is that one afterwards.
    void leave(Game& game);
    // After leave(), before the next level is there: a save that goes on where that one is entered. Loading takes the
    // most memory, so it may be the last thing the program does.
    std::vector<uint8_t> pack();

    // The file without which there is nothing to see of a level, as "virtualtextures/wasteland1.pages", or empty.
    std::string missingFor(const std::string& map) const;
    std::function<std::string(const std::string& map)> wayCheck() const;
    // For people.
    // The file with a level's picture, from the game's folder and without its ending.
    static std::string pagesOf(const std::string& map);
    static std::string missingText(const std::string& file);

private:
    std::string gameDir_, saveFile_;
    std::shared_ptr<GameData> game_;  // its own, so that a level can load meanwhile
    std::shared_ptr<DeclLibrary> decls_;
    std::unique_ptr<Story> story_;
};

}  // namespace rage::game
