#include "engine/game/story/story_steps.h"

namespace rage::game {

const std::vector<StoryStep>& storySteps() {
    static const std::vector<StoryStep> steps = [] {
        constexpr JobState taken = JobState::Accepted, ready = JobState::ReadyToTurnIn, done = JobState::Completed;
        const std::string out = Story::kFirstMap, hagar = "jobs/wasteland1/hagar/", rigger = "jobs/wasteland1/outrigger/", spring = "jobs/wasteland1/wellspring/",
                          town = "game/wasteland2/subway_town", subway = "jobs/wasteland2/subwaytown/";
        const std::string quell = hagar + "quell_bandit_threat", supplies = hagar + "retrieve_medical_supplies", juno = rigger + "juno_remains", buggy = hagar + "getting_the_buggy_fixed",
                          parts = rigger + "retrieve_the_buggy_parts", radio = hagar + "hidden/pickup_towtruckradio", barricade = hagar + "destroy_the_barricade", message = hagar + "dans_message";
        return std::vector<StoryStep>{
            {"start", out, Story::kFirstSpot, {}, {}},
            {"hideout", "game/wasteland1/ghost_hideout", "player_start_from_wasteland", {{quell, taken}},
             {{"weapon/pistol", 1}, {"ammo/pistol/standard", 36}, {"inventory/health/bandages", 2}, {"inventory/keys/jetter", 1}}},
            {"return", out, "player_start_ghost_hideout", {{quell, ready}}, {}},
            {"supplies", out, "player_start_outrigger_dev_1", {{quell, done}, {supplies, taken}}, {}},
            {"juno", out, "player_start_outrigger_dev_1", {{rigger + "hidden/talk_to_rikter", done}, {rigger + "hidden/talk_to_janus", done}, {juno, taken}}, {}},
            {"buggy", out, Story::kFirstSpot, {{juno, done}, {supplies, done}}, {}},
            {"parts", out, "player_start_dam_facility_top", {{buggy, taken}, {parts, taken}}, {}},
            {"dam", "game/wasteland1/dam_facility", "player_start_top", {}, {}},
            {"dam_return", out, "player_start_dam_facility_bottom", {{parts, ready}},
             {{"inventory/jobitems/buggy/alternator", 1}, {"inventory/jobitems/buggy/distributor", 1}, {"inventory/jobitems/buggy/piston", 1}}},
            {"barricade", out, Story::kFirstSpot, {{parts, done}, {radio, done}}, {{"inventory/keys/dunebuster", 1}}},
            {"message", out, Story::kFirstSpot, {{barricade, done}}, {}},
            {"gate", out, "player_start_wellspring", {{message, taken}}, {}},
            {"mayor", "game/wasteland1/wellspring", "player_start_from_wasteland_foot", {{spring + "hidden/entrance_guard", done}, {spring + "hidden/entrance_open", done}, {message, ready}}, {}},
            {"end", "game/wasteland1/wellspring", "player_start_from_wasteland_foot", {{message, done}}, {}},
            {"prison", "game/wasteland1/prison", "player_start_from_wasteland", {{message, done}}, {}},
            // The second wasteland. What was found on the way there is left out.
            {"town", town, "player_start_initial_sequence",
             {{spring + "rescuetheresistanceleader", done}, {spring + "recoverlostidentificationdrive", done}, {spring + "retrieveresearchdata", done}, {spring + "traveltosubwaytown", taken}}, {}},
            {"redstone", town, "player_start_return", {{spring + "traveltosubwaytown", done}, {subway + "winninginfluencewithredstone", taken}}, {}},
            {"jones", town, "player_start_redstone_debug", {{subway + "findforemanjones", taken}}, {}},
            {"mutants", "game/wasteland2/mutantcave", "player_start_from_wasteland_1", {{subway + "stopthemutantexpansion", taken}}, {}},
            {"vault", town, "player_start_return", {{subway + "stopthemutantexpansion", done}, {subway + "findforemanjones", done}}, {}},
            {"power", town, "player_start_return_from_vault", {{subway + "raidthegearheadvault", ready}}, {{"inventory/jobitems/plutonium_feltrite", 1}, {"inventory/jobitems/keys/management_office", 1}}},
            {"power_plant", "game/wasteland2/power_surge", "player_start_from_wasteland", {{subway + "raidthegearheadvault", done}, {subway + "infiltratethepowerplant", taken}}, {}},
            {"power_done", town, "player_start_return", {{subway + "raidthegearheadvault", done}, {subway + "infiltratethepowerplant", ready}}, {}},
            {"war", town, "player_start_return", {{subway + "infiltratethepowerplant", done}, {subway + "winninginfluencewithredstone", done}, {subway + "retrieve_ark_equipment", ready}}, {{"inventory/jobitems/ark_equipment", 1}}},
            {"bridge_done", town, "player_start_return", {{subway + "retrieve_ark_equipment", done}, {subway + "hidden/delay_assault_bridge", done}, {subway + "assault_the_bridge", ready}}, {}},
        };
    }();
    return steps;
}

std::set<std::string> layersAfter(DeclLibrary& decls, const std::string& job, JobState state) {
    std::set<std::string> out;
    const Field* d = decls.find("joblayers", job);
    const std::string list = !d ? "" : d->text(state == JobState::Accepted ? "edit.acceptLayers" : state == JobState::ReadyToTurnIn ? "edit.readyLayers" : state == JobState::Completed ? "edit.completeLayers" : "");
    for (size_t at = 0; at < list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        if (end > at) out.insert(lowerName(list.substr(at, end - at)));
        at = end + 1;
    }
    return out;
}

bool startAtStep(Story& story, DeclLibrary& decls, const std::string& name) {
    const std::vector<StoryStep>& all = storySteps();
    size_t last = 0;
    while (last < all.size() && all[last].name != name) ++last;
    if (last == all.size()) return false;
    std::vector<std::pair<std::string, JobState>> jobs;
    for (size_t i = 0; i <= last; ++i) jobs.insert(jobs.end(), all[i].jobs.begin(), all[i].jobs.end());
    story.startAt(all[last].map, all[last].spot, jobs, jobs.empty() ? std::set<std::string>() : layersAfter(decls, jobs.back().first, jobs.back().second));
    for (size_t i = 0; i <= last; ++i)
        for (const auto& [item, n] : all[i].items)
            // What a job asked for is gone again when it is over.
            if (i == last || item.find("/jobitems/") == item.npos) story.give(item, n);
    return true;
}

}  // namespace rage::game
