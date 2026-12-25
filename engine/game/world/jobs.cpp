#include "engine/game/world/jobs.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr int kMaxChain = 16;  // jobs changing other jobs

// "maps/game/a/b.map" and "game/a/b" name the same map.
bool sameMap(std::string_view file, std::string_view map) {
    if (file.size() > 5 && sameName(file.substr(0, 5), "maps/")) file.remove_prefix(5);
    if (file.size() > 4 && sameName(file.substr(file.size() - 4), ".map")) file.remove_suffix(4);
    return sameName(file, map);
}

}  // namespace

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

void JobLog::change(const std::string& job, JobState state, std::string_view map, std::vector<JobChange>& out, int depth) {
    if (job.empty() || state == JobState::None || depth > kMaxChain) return;
    JobState& now = states_[job];
    const bool retry = now == JobState::Failed && state == JobState::Accepted;
    if (!retry && (now >= state || now == JobState::Completed)) return;
    now = state;

    JobChange c;
    c.job = job;
    c.state = state;
    const Field* decl = decls_.find("job", job);
    const Field* edit = decl ? decl->child("edit") : nullptr;
    if (!edit) {
        out.push_back(std::move(c));
        return;
    }

    const char* step = state == JobState::Accepted ? "accept" : state == JobState::ReadyToTurnIn ? "ready"
                       : state == JobState::Completed ? "complete" : "fail";
    const std::string prefix = step;
    for (const std::string& n : edit->names("jobNoteInfo." + prefix + "JobNotesRemove"))
        if (removeNote(lowerName(n))) c.notesRemoved.push_back(lowerName(n));
    for (const std::string& n : edit->names("jobNoteInfo." + prefix + "JobNotes"))
        if (addNote(lowerName(n))) c.notesAdded.push_back(lowerName(n));
    if (state == JobState::Accepted) mapNotes(*edit, map, c);
    if (state == JobState::Failed)  // decls list no notes for this case
        for (const std::string& n : std::vector<std::string>(notes_)) {
            const Field* note = decls_.find("jobnotes", n);
            if (note && sameName(note->text("edit.jobDeclReference"), job) && removeNote(n)) c.notesRemoved.push_back(n);
        }
    c.layersOn = edit->names("jobLayerInfo." + prefix + "Layers");
    c.layersOff = edit->names("jobLayerInfo." + prefix + "LayersRemove");

    std::vector<std::pair<std::string, JobState>> others;
    const char* rewards = state == JobState::Accepted ? "acceptRewards" : state == JobState::ReadyToTurnIn ? "readyRewards"
                          : state == JobState::Completed ? "rewards" : "";
    if (*rewards)
        for (const Field* r : edit->list(rewards)) {
            JobReward reward;
            reward.kind = r->text("reward");
            reward.count = int(clampf(float(r->number("count", 1)), 0, 1e6f));
            const bool completes = reward.kind == "JOBREWARD_JOBCOMPLETION";
            if (completes || reward.kind == "JOBREWARD_JOBACCEPT") {
                others.emplace_back(lowerName(r->text("jobDecl")), completes ? JobState::Completed : JobState::Accepted);
                continue;
            }
            for (const Field& f : r->children)
                if (f.key.size() > 4 && f.key.compare(f.key.size() - 4, 4, "Decl") == 0) reward.decl = r->text(f.key);
            c.rewards.push_back(std::move(reward));
        }
    out.push_back(std::move(c));
    for (const auto& [other, next] : others) change(other, next, map, out, depth + 1);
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

void JobLog::enterMap(std::string_view map) {
    for (const auto& [job, state] : states_) {
        if (state != JobState::Accepted) continue;
        JobChange ignored;
        const Field* decl = decls_.find("job", job);
        if (const Field* edit = decl ? decl->child("edit") : nullptr) mapNotes(*edit, map, ignored);
    }
}

}  // namespace rage::game
