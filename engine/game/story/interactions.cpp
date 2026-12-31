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
        i.gameState = lowerName(f->text("interactionGameStateIntDecl"));
        i.noShop = f->boolean("forceNoMerchant");
        i.finishes = f->boolean("forceDoNotStopOnPlayerDepature");  // spelled like that
        for (const Field* o : f->list("oneOffClothesInteraction.clothingData"))
            if (const std::string item = lowerName(o->text("clothing")); !item.empty()) i.outfits.push_back({item, o->text("responseVO")});
        for (const std::string& c : f->names("raceCircuits")) i.circuits.push_back(lowerName(c));
        for (const std::string& j : f->names("stanleyExpressJobs")) i.errands.push_back(lowerName(j));
        for (const std::string& j : f->names("bashTVJobs")) i.again.push_back(lowerName(j));
        if (!i.errands.empty() && i.byeVo.empty()) i.byeVo = f->text("finishedVO");
        i.outfitJob = lowerName(f->text("oneOffClothesInteraction.jobToSetReady"));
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

void markElsewhere(Interactions& all, DeclLibrary& decls, const std::string& npcName) {
    for (Interaction& i : all.list) {
        const Field* const own = i.job.empty() ? nullptr : decls.find("job", i.job);
        i.late = own && own->text("edit.jobType") == "JOBTYPE_OPTIONAL";
        const Field* job = i.job.empty() || !i.completeVo.empty() ? nullptr : decls.find("job", i.job);
        const std::string who = job ? job->text("edit.completeNPCName") : "";
        i.elsewhere = !who.empty() && who != npcName;
    }
}

bool isOpen(const Interaction& i, JobLog& jobs, const PlayerQuery& player) {
    const auto holds = [&](const Interaction::Condition& c) { return c.holds(jobs, player); };
    if (!std::all_of(i.available.begin(), i.available.end(), holds)) return false;
    return i.expired.empty() || !(i.expiredOnAny ? std::any_of(i.expired.begin(), i.expired.end(), holds) : std::all_of(i.expired.begin(), i.expired.end(), holds));
}

TalkChoice chooseTalk(const Interactions& all, JobLog& jobs, const PlayerQuery& player, const std::set<std::string>& heard) {
    using What = TalkChoice::What;
    // What was done for him in time is paid whenever he is met.
    for (const Interaction& i : all.list)
        if (i.late && !i.elsewhere && !i.expired.empty() && jobs.state(i.job) == JobState::ReadyToTurnIn && !isOpen(i, jobs, player)) return {What::Complete, &i};
    for (const Interaction& i : all.list) {
        if (!isOpen(i, jobs, player)) continue;
        if (!i.outfits.empty() && jobs.state(i.outfitJob) == JobState::Accepted) return {What::Outfits, &i};
        if (!i.job.empty()) {
            const JobState s = jobs.state(i.job);
            if (s == JobState::Accepted || (s == JobState::ReadyToTurnIn && i.elsewhere)) {
                if (!i.progressVo.empty()) return {What::Progress, &i};
            } else if (s == JobState::ReadyToTurnIn) {
                return {What::Complete, &i};
            } else if (jobs.available(i.job, player)) {
                return {What::Offer, &i};
            }
        }
        if ((!i.messageVo.empty() || !i.trigger.empty()) && !(i.messageOnce && heard.count(i.name))) return {What::Message, &i};
    }
    return {};
}

}  // namespace rage::game
