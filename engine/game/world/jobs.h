// The mission log: the state of each job, the notes shown to the player, and the layers that jobs switch
// on and off. It outlives a level. What a job does when its state changes comes from its decl.
#pragma once
#include <map>
#include <string>
#include <string_view>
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

// The outcome of one change.
struct JobChange {
    std::string job;
    JobState state = JobState::None;
    std::vector<std::string> notesAdded, notesRemoved;
    std::vector<std::string> layersOn, layersOff;
    std::vector<JobReward> rewards;  // without the ones that accept or complete another job; the log does those
};

class JobLog {
public:
    explicit JobLog(DeclLibrary& decls) : decls_(decls) {}

    JobState state(std::string_view job) const;

    // Moves a job on. Returns the changes, this job first and then any jobs its rewards changed; empty
    // when nothing changed. States only go forward: a completed job stays so, and one that is ready
    // cannot become accepted. A failed job can be accepted again. A job may skip states. `map` is the current map, such as
    // "game/wasteland1/wellspring"; a job accepted there swaps in the notes for it.
    std::vector<JobChange> setState(std::string_view job, JobState state, std::string_view map);

    // Adds a note and removes the one it follows. False if it was there already or its job is over.
    // `replaced` gets the removed note, or becomes empty.
    bool giveNote(std::string_view note, std::string* replaced = nullptr);
    // Active notes, oldest first.
    const std::vector<std::string>& notes() const { return notes_; }

    // For a note: the string table key ("#str_...") of the text for the HUD.
    std::string noteText(std::string_view note);
    // For a job: the string table keys of its name and summary.
    std::string jobName(std::string_view job);
    std::string jobSummary(std::string_view job);

    // Call when a map is entered: gives the accepted jobs' notes that belong to it.
    void enterMap(std::string_view map);

    // For saving and restoring.
    const std::map<std::string, JobState>& states() const { return states_; }
    void restore(std::map<std::string, JobState> states, std::vector<std::string> notes) {
        states_ = std::move(states);
        notes_ = std::move(notes);
    }

private:
    void change(const std::string& job, JobState state, std::string_view map, std::vector<JobChange>& out, int depth);
    bool addNote(const std::string& note);
    bool removeNote(const std::string& note);
    void mapNotes(const Field& edit, std::string_view map, JobChange& change);

    DeclLibrary& decls_;
    std::map<std::string, JobState> states_;  // by lower case name
    std::vector<std::string> notes_;
};

}  // namespace rage::game
