// The mission log: the state of each job, the notes shown to the player, and the layers that jobs switch
// on and off. It outlives a level. What a job does when its state changes comes from its decl.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

enum class JobState : uint8_t { None, Accepted, ReadyToTurnIn, Completed, Failed };
const char* jobStateName(JobState s);

// Something a job hands out, for the inventory or whoever else owns it.
struct JobReward {
    std::string kind;  // "JOBREWARD_ITEM", "JOBREWARD_FACTION"...
    std::string decl;  // the item, faction or game state it names
    int count = 1;
};

// Whether a job that writes "maps/game/town.map" means the level "game/town".
bool sameMap(std::string_view file, std::string_view map);

// The outcome of one change.
struct JobChange {
    std::string job;
    JobState state = JobState::None;
    std::vector<std::string> notesAdded, notesRemoved;
    std::vector<std::string> layersOn, layersOff;
    std::vector<JobReward> rewards;  // without the ones that accept or complete another job; the log does those
};

// Answers about the player for whoever decides on jobs and conditions. Decl names in lower case.
struct PlayerQuery {
    std::function<int(const std::string& item)> items;
    std::function<int(const std::string& name)> gameState;
    int itemCount(std::string_view item) const { return items ? items(lowerName(item)) : 0; }
    int gameStateInt(std::string_view name) const { return gameState ? gameState(lowerName(name)) : 0; }
};

class JobLog {
public:
    explicit JobLog(DeclLibrary& decls) : decls_(decls) {}

    JobState state(std::string_view job) const;

    // Moves a job on. Returns the changes, this job first and then any jobs its rewards changed; empty
    // when nothing changed. Layers are to be switched from the last change to the first. States only go forward: a completed job stays so, and one that is ready
    // cannot become accepted. A failed job can be accepted again. A job that skips states goes through
    // them in passing, with all they do. `map` is the current map, such as "game/wasteland1/wellspring";
    // a job accepted there swaps in the notes for it.
    std::vector<JobChange> setState(std::string_view job, JobState state, std::string_view map);

    // Whether the job can be given to the player: not taken yet, or failed, and all its preconditions hold.
    // With `again` one that is completed will do, too.
    bool available(std::string_view job, const PlayerQuery& player, bool again = false);
    // The next time that this job is accepted it may be a completed one.
    void takeAgain(std::string_view job) { again_ = lowerName(job); }

    // Jobs that nobody gives, by their names in lower case: those that this version of the game cannot bring to an end.
    // Whoever has taken one keeps it.
    void close(std::set<std::string> jobs) { closed_ = std::move(jobs); }

    // Adds a note and removes the one it follows. False if it was there already or its job is over.
    // `replaced` gets the removed note, or becomes empty.
    bool giveNote(std::string_view note, std::string* replaced = nullptr);
    // Whether that one would come in place of one that is there.
    bool isNext(std::string_view note);
    bool removeNote(const std::string& note);  // in lower case; false if it was not there
    // Active notes, oldest first.
    const std::vector<std::string>& notes() const { return notes_; }

    // For a note: the string table key ("#str_...") of the text for the HUD.
    std::string noteText(std::string_view note);
    // For a job: the string table keys of its name and summary.
    std::string jobName(std::string_view job);
    std::string jobSummary(std::string_view job);

    // Call when a map is entered: gives the accepted jobs' notes that belong to it, but none that others have taken the
    // place of since. `anew`: what was done there is undone, so it is those others that go.
    void enterMap(std::string_view map, bool anew = false);
    // For a save made in that map: takes back what came to it again on an arrival although something had taken its place.
    void mendNotes(std::string_view map);

    // For saving and restoring.
    const std::map<std::string, JobState>& states() const { return states_; }
    void restore(std::map<std::string, JobState> states, std::vector<std::string> notes);

private:
    void change(const std::string& job, JobState state, std::string_view map, std::vector<JobChange>& out, int depth);
    // Whether it has been completed before, by another job that was only to be had after that.
    bool wasDone(const std::string& job) const;
    bool addNote(const std::string& note);
    bool follows(const std::string& note, const std::string& first);  // whether it came in place of that one, or of one that did
    void step(const Field& edit, const std::string& job, JobState state, std::string_view map, JobChange& c,
              std::vector<std::pair<std::string, JobState>>& others);
    // What a job under way says of that map; null if it is about others.
    const Field* aboutMap(const std::string& job, JobState state, std::string_view map);
    void dropPast(const Field& edit, bool anew);
    void mapNotes(const Field& edit, std::string_view map, JobChange& change);

    DeclLibrary& decls_;
    std::map<std::string, JobState> states_;  // by lower case name
    std::vector<std::string> notes_;
    std::set<std::string> closed_;
    std::string again_;
};

}  // namespace rage::game
