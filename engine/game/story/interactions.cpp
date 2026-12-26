#include "engine/game/story/interactions.h"

#include <algorithm>

namespace rage::game {
namespace {

std::vector<Interaction::Condition> readConditions(const Field& item, std::string_view key) {
    using Kind = Interaction::Condition::Kind;
    std::vector<Interaction::Condition> out;
    for (const Field* f : item.list(key)) {
        Interaction::Condition c;
        const std::string kind = f->text("condition", "INTERACTIONCONDITION_JOB");
        const std::string job = lowerName(f->text("jobDecl"));
        if (kind == "INTERACTIONCONDITION_JOB" && !job.empty()) {
            c.kind = Kind::Job, c.decl = job;
            const std::string status = f->text("jobStatus");  // left out for completed
            if (status == "INTERACTIONTEST_JOBSTATUS_ACCEPTED") c.need = JobState::Accepted;
            if (status == "INTERACTIONTEST_JOBSTATUS_READYTOTURNIN") c.need = JobState::ReadyToTurnIn;
        } else if (kind == "INTERACTIONCONDITION_ITEM") {
            c.kind = Kind::Item, c.decl = lowerName(f->text("inventoryDecl"));
        } else if (kind == "INTERACTIONCONDITION_GAMESTATEINT") {
            c.kind = Kind::GameState, c.decl = lowerName(f->text("gameStateIntDecl"));
        } else if (kind == "INTERACTIONCONDITION_FORCETRUE") {
            c.kind = Kind::Always;
        }
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace

bool Interaction::Condition::holds(const JobLog& jobs, const PlayerQuery& player) const {
    switch (kind) {
        case Kind::Job: {
            const JobState s = jobs.state(decl);
            return s != JobState::Failed && s >= need;
        }
        case Kind::Item: return player.itemCount(decl) > 0;
        case Kind::GameState: return player.gameStateInt(decl) != 0;
        case Kind::Always: return true;
        case Kind::Never: break;
    }
    return false;
}

Interactions readInteractions(const Field& decl) {
    Interactions out;
    const Field* edit = decl.child("edit");
    if (!edit) return out;
    out.approachRadius = clampf(float(edit->number("approachRadius", out.approachRadius)), 0, 4096);
    out.departureRadius = std::max(clampf(float(edit->number("departureRadius", out.departureRadius)), 0, 4096), out.approachRadius);
    for (const Field* f : edit->list("interactList")) {
        Interaction i;
        i.name = lowerName(f->text("interactName"));
        i.approachVo = f->text("approachVO");
        i.messageVo = f->text("messageVO");
        i.messageOnce = f->boolean("messageExpiresInteraction", true);
        i.job = lowerName(f->text("interactionJob"));
        i.offerVo = f->text("interactionJobVO.jobOfferVO");
        i.endVo = f->text("interactionJobVO.jobEndVO");
        i.byeVo = f->text("interactionJobVO.jobByeVO");
        i.progressVo = f->text("interactionJobVO.jobInProgressVO");
        i.completeVo = f->text("interactionJobVO.jobCompleteVO");
        i.trigger = f->text("messageTriggerEnt");
        i.available = readConditions(*f, "isAvailableCondition");
        i.expired = readConditions(*f, "hasExpiredCondition");
        i.expiredOnAny = f->boolean("expiredOnAny");
        out.list.push_back(std::move(i));
    }
    return out;
}

bool byApproach(DeclLibrary& decls, const std::string& job) {
    const Field* d = job.empty() ? nullptr : decls.find("job", job);
    return d && d->boolean("edit.giveAndCompleteOnApproach");
}

TalkChoice chooseTalk(const Interactions& all, JobLog& jobs, const PlayerQuery& player, const std::set<std::string>& heard) {
    using What = TalkChoice::What;
    for (const Interaction& i : all.list) {
        const auto holds = [&](const Interaction::Condition& c) { return c.holds(jobs, player); };
        if (!std::all_of(i.available.begin(), i.available.end(), holds)) continue;
        if (!i.expired.empty() && (i.expiredOnAny ? std::any_of(i.expired.begin(), i.expired.end(), holds)
                                                  : std::all_of(i.expired.begin(), i.expired.end(), holds)))
            continue;
        if (!i.job.empty()) {
            const JobState s = jobs.state(i.job);
            if (s == JobState::Accepted) {
                if (!i.progressVo.empty()) return {What::Progress, &i};
            } else if (s == JobState::ReadyToTurnIn) {
                return {What::Complete, &i};
            } else if (s != JobState::Completed && jobs.available(i.job, player)) {
                return {What::Offer, &i};
            }
        }
        if (!i.messageVo.empty() && !(i.messageOnce && heard.count(i.name))) return {What::Message, &i};
    }
    return {};
}

}  // namespace rage::game
