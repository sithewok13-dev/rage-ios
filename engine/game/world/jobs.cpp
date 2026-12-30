#include "engine/game/world/jobs.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr int kMaxChain = 16;  // jobs changing other jobs
constexpr int kMostNotes = 32;  // one in place of another

// Can be taken again and again.
bool repeats(const Field* edit) { return edit && edit->text("jobType") == "JOBTYPE_REPEATING"; }
// Left over from tests and demos. Somebody in a town still has one to offer, without a name and never paid.
bool leftOver(const Field* edit) { return edit && edit->boolean("testOrDemoJob"); }

}  // namespace

bool sameMap(std::string_view file, std::string_view map) {
    if (file.size() > 5 && sameName(file.substr(0, 5), "maps/")) file.remove_prefix(5);
    if (file.size() > 4 && sameName(file.substr(file.size() - 4), ".map")) file.remove_suffix(4);
    return sameName(file, map);
}

const char* jobStateName(JobState s) {
    switch (s) {
        case JobState::None: return "NONE";
        case JobState::Accepted: return "ACCEPTED";
        case JobState::ReadyToTurnIn: return "READYTOTURNIN";
        case JobState::Completed: return "COMPLETED";
        case JobState::Failed: return "FAILED";
    }
    return "?";
}

JobState JobLog::state(std::string_view job) const {
    const auto it = states_.find(lowerName(job));
    return it == states_.end() ? JobState::None : it->second;
}

bool JobLog::addNote(const std::string& note) {
    if (std::find(notes_.begin(), notes_.end(), note) != notes_.end()) return false;
    notes_.push_back(note);
    return true;
}

bool JobLog::removeNote(const std::string& note) {
    const auto it = std::find(notes_.begin(), notes_.end(), note);
    if (it == notes_.end()) return false;
    notes_.erase(it);
    return true;
}

void JobLog::mapNotes(const Field& edit, std::string_view map, JobChange& change) {
    const auto maps = edit.names("relevantMaps");
    if (std::none_of(maps.begin(), maps.end(), [&](const std::string& m) { return sameMap(m, map); })) return;
    for (const std::string& n : edit.names("jobNoteInfo.relevantMapNotesRemove"))
        if (removeNote(lowerName(n))) {
            // May take back a note that the same change just gave.
            const auto given = std::find(change.notesAdded.begin(), change.notesAdded.end(), lowerName(n));
            if (given != change.notesAdded.end())
                change.notesAdded.erase(given);
            else
                change.notesRemoved.push_back(lowerName(n));
        }
    for (const std::string& n : edit.names("jobNoteInfo.relevantMapNotes"))
        if (addNote(lowerName(n))) change.notesAdded.push_back(lowerName(n));
}

std::vector<JobChange> JobLog::setState(std::string_view job, JobState state, std::string_view map) {
    std::vector<JobChange> out;
    change(lowerName(job), state, map, out, 0);
    return out;
}

// What a job does on reaching one state.
void JobLog::step(const Field& edit, const std::string& job, JobState state, std::string_view map, JobChange& c,
                  std::vector<std::pair<std::string, JobState>>& others) {
    const std::string prefix = state == JobState::Accepted ? "accept" : state == JobState::ReadyToTurnIn ? "ready"
                               : state == JobState::Completed ? "complete" : "fail";
    // The change as a whole says what is different in the end, so a later step can undo an earlier one.
    auto move = [](std::vector<std::string>& to, std::vector<std::string>& from, const std::string& s) {
        const auto same = [&](const std::string& o) { return sameName(o, s); };
        from.erase(std::remove_if(from.begin(), from.end(), same), from.end());
        if (std::none_of(to.begin(), to.end(), same)) to.push_back(s);
    };
    auto dropNote = [&](const std::string& n) {
        if (!removeNote(n)) return;
        const auto given = std::find(c.notesAdded.begin(), c.notesAdded.end(), n);
        if (given != c.notesAdded.end())
            c.notesAdded.erase(given);
        else
            c.notesRemoved.push_back(n);
    };
    for (const std::string& n : edit.names("jobNoteInfo." + prefix + "JobNotesRemove")) dropNote(lowerName(n));
    // Those of other jobs under way first: the newest note is what the player is told to do, and that is this job now.
    std::vector<std::string> notes;
    for (const std::string& n : edit.names("jobNoteInfo." + prefix + "JobNotes")) notes.push_back(lowerName(n));
    if (notes.size() > 1) std::stable_partition(notes.begin(), notes.end(), [&](const std::string& n) {
        const Field* note = decls_.find("jobnotes", n);
        const std::string of = note ? lowerName(note->text("edit.jobDeclReference")) : job;
        return of != job && (this->state(of) == JobState::Accepted || this->state(of) == JobState::ReadyToTurnIn);
    });
    for (const std::string& n : notes)
        if (addNote(n)) c.notesAdded.push_back(n);
    if (state == JobState::Accepted) mapNotes(edit, map, c);
    if (state == JobState::Failed)  // decls list no notes for this case
        for (const std::string& n : std::vector<std::string>(notes_)) {
            const Field* note = decls_.find("jobnotes", n);
            if (note && sameName(note->text("edit.jobDeclReference"), job)) dropNote(n);
        }
    for (const std::string& l : edit.names("jobLayerInfo." + prefix + "Layers")) move(c.layersOn, c.layersOff, l);
    for (const std::string& l : edit.names("jobLayerInfo." + prefix + "LayersRemove")) move(c.layersOff, c.layersOn, l);

    const char* rewards = state == JobState::Accepted ? "acceptRewards" : state == JobState::ReadyToTurnIn ? "readyRewards"
                          : state == JobState::Completed ? "rewards" : "";
    if (!*rewards) return;
    for (const Field* r : edit.list(rewards)) {
        JobReward reward;
        reward.kind = r->text("reward");
        reward.count = int(clampf(float(r->number("count", 1)), 0, 1e6f));
        const std::string other = lowerName(r->text("jobDecl"));
        if (reward.kind == "JOBREWARD_JOBCOMPLETION") {
            others.emplace_back(other, JobState::Completed);
        } else if (reward.kind == "JOBREWARD_JOBACCEPT") {
            others.emplace_back(other, JobState::Accepted);
        } else if (reward.kind == "JOBREWARD_ACTIVATE_JOB") {
            // The job to go on with. The newest note is what the player is told to do, so those of this job become that.
            const std::string next = r->text("jobDecl");
            // Unless that one is done already, and this one says how to get back from here.
            const std::vector<std::string> told = edit.names("jobNoteInfo.readyJobNotes");
            if (state == JobState::ReadyToTurnIn && this->state(next) == JobState::ReadyToTurnIn && std::any_of(told.begin(), told.end(), [&](const std::string& n) {
                    const Field* note = decls_.find("jobnotes", n);
                    return note && !note->text("edit.waypointEntOverride").empty();
                }))
                continue;
            std::stable_partition(notes_.begin(), notes_.end(), [&](const std::string& n) {
                const Field* note = decls_.find("jobnotes", n);
                return !note || !sameName(note->text("edit.jobDeclReference"), next);
            });
        } else if (reward.kind == "JOBREWARD_JOBREMOVE" || reward.kind == "JOBREWARD_JOBREMOVE_INPROGRESS") {
            const JobState now = this->state(other);
            if (reward.kind == "JOBREWARD_JOBREMOVE" || now == JobState::Accepted || now == JobState::ReadyToTurnIn)
                others.emplace_back(other, JobState::None);
        } else {
            for (const Field& f : r->children)
                if (f.key.size() > 4 && f.key.compare(f.key.size() - 4, 4, "Decl") == 0) reward.decl = r->text(f.key);
            c.rewards.push_back(std::move(reward));
        }
    }
}

void JobLog::change(const std::string& job, JobState state, std::string_view map, std::vector<JobChange>& out, int depth) {
    if (job.empty() || depth > kMaxChain) return;
    const JobState before = this->state(job);
    JobChange c;
    c.job = job;
    c.state = state;
    const Field* decl = decls_.find("job", job);
    const Field* edit = decl ? decl->child("edit") : nullptr;
    std::vector<std::pair<std::string, JobState>> others;
    if (state == JobState::None) {  // as if it had never been taken
        if (before == JobState::None) return;
        states_.erase(job);
        for (const std::string& n : std::vector<std::string>(notes_)) {
            const Field* note = decls_.find("jobnotes", n);
            if (note && sameName(note->text("edit.jobDeclReference"), job) && removeNote(n)) c.notesRemoved.push_back(n);
        }
        out.push_back(std::move(c));
        return;
    }
    const bool retry = state == JobState::Accepted && (before == JobState::Failed || (before == JobState::Completed && (repeats(edit) || job == again_)));
    if (job == again_) again_.clear();
    if (!retry && (before >= state || before == JobState::Completed)) return;
    states_[job] = state;
    if (edit) {
        if (state == JobState::Failed)
            step(*edit, job, state, map, c, others);
        else
            for (int s = retry ? 1 : int(before) + 1; s <= int(state); ++s) step(*edit, job, JobState(s), map, c, others);
    }
    // What was won once stays won, however another try at it ends.
    if (state == JobState::Failed && wasDone(job)) states_[job] = JobState::Completed;
    out.push_back(std::move(c));
    for (const auto& [other, next] : others) change(other, next, map, out, depth + 1);
}

bool JobLog::wasDone(const std::string& job) const {
    for (const auto& [other, state] : states_) {
        const Field* const d = state == JobState::None || other == job ? nullptr : decls_.find("job", other);
        const Field* const edit = d ? d->child("edit") : nullptr;
        if (!edit) continue;
        for (const Field* p : edit->list("preconditions"))
            if (p->text("precondition") == "JOBPRECONDITION_JOB" && p->text("jobStatus").empty() && sameName(p->text("jobDecl"), job)) return true;
    }
    return false;
}

bool JobLog::available(std::string_view job, const PlayerQuery& player, bool again) {
    if (closed_.count(lowerName(job))) return false;
    const Field* decl = decls_.find("job", job);
    const Field* edit = decl ? decl->child("edit") : nullptr;
    if (!edit || leftOver(edit)) return false;
    if (const JobState s = state(job); s != JobState::None && s != JobState::Failed && !(s == JobState::Completed && (again || repeats(edit)))) return false;
    for (const Field* p : edit->list("preconditions")) {
        const std::string kind = p->text("precondition");
        if (kind == "JOBPRECONDITION_JOB") {
            const std::string want = p->text("jobStatus");  // left out for completed ones
            const JobState need = want == "JOBPRECONDITIONSTATUS_ACCEPTED"        ? JobState::Accepted
                                  : want == "JOBPRECONDITIONSTATUS_READYTOTURNIN" ? JobState::ReadyToTurnIn
                                                                                  : JobState::Completed;
            const JobState have = state(p->text("jobDecl"));
            if (have == JobState::Failed || have < need) return false;
        } else if (kind == "JOBPRECONDITION_ITEM") {
            if (player.itemCount(p->text("inventoryDecl")) < std::max(1, int(clampf(float(p->number("count", 1)), 0, 1e6f)))) return false;
        } else if (kind == "JOBPRECONDITION_GAMESTATEINT") {
            if (player.gameStateInt(p->text("gameStateIntDecl")) == 0) return false;  // guess: any value but 0
        }
    }
    return true;
}

void JobLog::restore(std::map<std::string, JobState> states, std::vector<std::string> notes) {
    // Older versions gave them.
    for (auto it = states.begin(); it != states.end();) {
        const Field* const d = it->second == JobState::Accepted || it->second == JobState::ReadyToTurnIn ? decls_.find("job", it->first) : nullptr;
        it = d && leftOver(d->child("edit")) ? states.erase(it) : std::next(it);
    }
    states_ = std::move(states), notes_ = std::move(notes);
}

bool JobLog::giveNote(std::string_view name, std::string* replaced) {
    if (replaced) replaced->clear();
    const std::string note = lowerName(name);
    if (note.empty()) return false;
    const Field* decl = decls_.find("jobnotes", note);
    if (decl) {
        const JobState s = state(decl->text("edit.jobDeclReference"));
        if (s == JobState::Completed || s == JobState::Failed) return false;
    }
    if (!addNote(note)) return false;
    if (decl)
        if (const std::string old = lowerName(decl->text("edit.removeNote")); !old.empty() && removeNote(old) && replaced)
            *replaced = old;
    return true;
}

bool JobLog::isNext(std::string_view name) {
    const std::string note = lowerName(name);
    const Field* const decl = note.empty() ? nullptr : decls_.find("jobnotes", note);
    if (!decl || state(decl->text("edit.jobDeclReference")) != JobState::Accepted) return false;
    const std::string old = lowerName(decl->text("edit.removeNote"));
    return !old.empty() && std::find(notes_.begin(), notes_.end(), old) != notes_.end() && std::find(notes_.begin(), notes_.end(), note) == notes_.end();
}

std::string JobLog::noteText(std::string_view note) {
    const Field* d = decls_.find("jobnotes", note);
    return d ? d->text("edit.hudInformation") : std::string();
}

std::string JobLog::jobName(std::string_view job) {
    const Field* d = decls_.find("job", job);
    return d ? d->text("edit.jobNameId") : std::string();
}

std::string JobLog::jobSummary(std::string_view job) {
    const Field* d = decls_.find("job", job);
    return d ? d->text("edit.jobSummaryId") : std::string();
}

bool JobLog::follows(const std::string& note, const std::string& first) {
    std::string at = note;
    for (int n = 0; n < kMostNotes; ++n) {  // they may go round in a circle
        const Field* const decl = decls_.find("jobnotes", at);
        at = decl ? lowerName(decl->text("edit.removeNote")) : std::string();
        if (at.empty() || at == note) return false;
        if (at == first) return true;
    }
    return false;
}

const Field* JobLog::aboutMap(const std::string& job, JobState state, std::string_view map) {
    const Field* const decl = state == JobState::Accepted ? decls_.find("job", job) : nullptr;
    const Field* const edit = decl ? decl->child("edit") : nullptr;
    if (!edit) return nullptr;
    const std::vector<std::string> maps = edit->names("relevantMaps");
    return std::any_of(maps.begin(), maps.end(), [&](const std::string& m) { return sameMap(m, map); }) ? edit : nullptr;
}

// Of the first note for a map and those that came in its place only the one or the others hold.
void JobLog::dropPast(const Field& edit, bool anew) {
    const std::vector<std::string> held = notes_;
    for (const std::string& n : edit.names("jobNoteInfo.relevantMapNotes")) {
        const std::string first = lowerName(n);
        if (std::find(held.begin(), held.end(), first) == held.end()) continue;
        for (const std::string& later : held)
            if (follows(later, first)) removeNote(anew ? later : first);
    }
}

void JobLog::enterMap(std::string_view map, bool anew) {
    for (const auto& [job, state] : states_)
        if (const Field* const edit = aboutMap(job, state, map)) {
            JobChange ignored;
            mapNotes(*edit, map, ignored), dropPast(*edit, anew);
        }
}

void JobLog::mendNotes(std::string_view map) {
    for (const auto& [job, state] : states_)
        if (const Field* const edit = aboutMap(job, state, map)) dropPast(*edit, false);
}

}  // namespace rage::game
