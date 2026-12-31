#include "engine/game/story/story_steps.h"

#include <algorithm>
namespace rage::game {

const std::vector<StoryStep>& storySteps() {
    static const std::vector<StoryStep> steps = [] {
        constexpr JobState taken = JobState::Accepted, ready = JobState::ReadyToTurnIn, done = JobState::Completed;
        const std::string out = Story::kFirstMap, hagar = "jobs/wasteland1/hagar/", rigger = "jobs/wasteland1/outrigger/", spring = "jobs/wasteland1/wellspring/",
                          under = "game/wasteland2/subway_town", subway = "jobs/wasteland2/subwaytown/";
        const std::string quell = hagar + "quell_bandit_threat", supplies = hagar + "retrieve_medical_supplies", juno = rigger + "juno_remains", buggy = hagar + "getting_the_buggy_fixed",
                          parts = rigger + "retrieve_the_buggy_parts", radio = hagar + "hidden/pickup_towtruckradio", barricade = hagar + "destroy_the_barricade", message = hagar + "dans_message";
        const std::string town = "game/wasteland1/wellspring", foot = "player_start_from_wasteland_foot";
        const std::string clothes = spring + "getsomeclothes", garage = spring + "rentagarage", mick = spring + "hidden/talktomick", arming = spring + "armingdunebuster", resupply = spring + "resupplyhagar",
                          crossbow = hagar + "pickup_the_crossbow", back = spring + "return_to_wellspring", crater = spring + "feltritecrater", sample = spring + "feltritesample", defib = spring + "upgradedefib", cuprino = spring + "cuprinoneeded", sponsor = spring + "getsponsored", contest = spring + "mutantcontest1", race = spring + "winsponsoredrace",
                          tower = spring + "northernguardtower", caches = spring + "destroyrcbombcaches", well = spring + "hijackedwell";
        const std::string entrance = "game/wasteland1/bash_tv_entrance";
        const std::string rescue = spring + "rescuetheresistanceleader", drive = spring + "recoverlostidentificationdrive", data = spring + "retrieveresearchdata";
        const std::vector<std::pair<std::string, JobState>> before{{hagar + "pickup_the_crossbow", done}, {spring + "resupplyhagar", done}, {spring + "talktomayor_afterresuply", done}, {cuprino, done}};
        std::vector<std::pair<std::string, JobState>> base = before;
        base.insert(base.end(), {{tower, done}, {caches, taken}});
        std::vector<std::pair<std::string, JobState>> worked = before;
        for (const auto& [job, state] : std::vector<std::pair<std::string, JobState>>{{spring + "talktosheriff_afterresupply", done}, {spring + "hidden/delivertoguardtower", done}, {tower, done}, {caches, done}, {sponsor, done}, {race, done}}) {
            worked.erase(std::remove_if(worked.begin(), worked.end(), [name = job](const auto& w) { return w.first == name; }), worked.end());
            worked.emplace_back(job, state);
        }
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
            {"clothes", town, foot, {{clothes, taken}}, {}},
            {"garage", town, foot, {{clothes, done}, {garage, taken}}, {{"playerarmor/wastelander", 1}}},
            {"arming", town, foot, {{mick, done}, {garage, done}, {arming, taken}}, {}},
            {"guns", town, "player_start_track", {}, {{"inventory/currency/race_certificates", 15}, {"inventory/currency/race_certificates_awarded", 15}}},
            {"dan", out, "player_start_wellspring_vehicle", {{arming, done}, {resupply, ready}},
             {{"inventory/vehicleupgrades/class2/dunebuster/weapons_machine_guns", 1}, {"inventory/jobitems/proof_of_armed_buggy", 1}, {"ammo/vehicle/bullet_chaingun", 800}}},
            {"back", town, "player_start_vehicle", {{crossbow, done}, {back, taken}, {resupply, done}}, {{"weapon/crossbow", 1}}},
            {"crater", out, "player_start_wellspring", {{back, done}, {crater, taken}}, {}},
            {"crater_back", town, "player_start_vehicle", {{crater, ready}}, {{"inventory/jobitems/feltritesample", 1}}},
            {"kvasir", out, "player_start_wellspring_vehicle", {{crater, done}, {sample, taken}}, {{"inventory/jobitems/feltritesample", 1}}},
            {"doctor", "game/wasteland1/scientist", "player_start_from_wasteland", {{"jobs/wasteland1/hidden/kvasir_entrance_open", done}}, {{"inventory/jobitems/feltritesample", 1}}},
            {"deadcity", out, "player_start_scientist", {{defib, taken}}, {}},
            {"streets", "game/wasteland1/deadcity1", "player_start_from_delivery", {}, {}},
            {"hospital", "game/wasteland1/deadcity2", "player_start_from_delivery", {}, {}},
            {"way_back", out, "player_start_deadcity", {{defib, ready}}, {{"inventory/jobitems/defib_upgrade", 1}, {"inventory/jobitems/feltritesample", 1}}},
            {"doctor_back", "game/wasteland1/scientist", "player_start_from_wasteland", {}, {{"inventory/jobitems/feltritesample", 1}, {"inventory/jobitems/defib_upgrade", 1}}},
            {"home", out, "player_start_scientist", {{defib, done}, {sample, ready}}, {{"defibupgrade/doublecharge", 1}, {"inventory/jobitems/feltritesample", 1}}},
            {"report", town, foot, {}, {{"inventory/jobitems/feltritesample", 1}}},
            {"last", town, foot, {{sample, done}}, {}},
            // Jobs beside the story, each with what it needs.
            {"guardtower", town, foot, before, {{"inventory/keys/cuprino", 1}}, true},
            {"rcbase", "game/wasteland1/rcbombbase", "game_rcbomb_fromwasteland", base, {{"inventory/keys/cuprino", 1}}, true},
            // The Sheriff's side of the story, up to the race.
            {"sponsor", town, foot, {{cuprino, taken}}, {}},
            {"tv", out, "player_start_wellspring_vehicle", {{sponsor, taken}}, {}},
            {"stiles", entrance, "player_start_fromwasteland", {}, {}},
            {"contest", "game/wasteland1/bash_tv", "player_start_bashtv_ep1", {{contest, taken}}, {{"weapon/settlermachinegun", 1}, {"weapon/regimeshotgun", 1}, {"ammo/pistol/standard", 200}}},
            {"winner", entrance, "player_start_bashtv_complete", {{contest, ready}}, {}},
            {"letter", town, foot, {{contest, done}, {sponsor, ready}}, {{"inventory/jobitems/letters/sponsorship", 1}}},
            {"race", town, foot, {{sponsor, done}, {race, taken}}, {{"inventory/jobitems/letters/sponsorship", 1}}},
            // Both sides meet again at the well: its master asks for help, then the poison goes to the doctor, and his darts to the bar.
            {"well_master", town, foot, worked, {}, true},
            {"well_way", town, foot, {{well, taken}}, {{"ammo/crossbow/electric", 12}}},
            {"hatch", town, foot, {{race, done}, {cuprino, done}, {tower, done}, {caches, done}, {well, taken}},
             {{"inventory/keys/cuprino", 1}, {"ammo/settlermachinegun/standard", 300}, {"ammo/shotgun/buckshot_standard", 40}, {"ammo/crossbow/electric", 12}, {"inventory/health/bandages", 4}},
             false, true},
            {"well", "game/wasteland1/well", "player_start_fromwellspring", {}, {}},
            {"well_back", town, "player_start_well", {{well, ready}}, {{"inventory/jobitems/well_toxin", 1}}},
            {"toxin", out, "player_start_wellspring_vehicle", {{well, done}, {spring + "deadlydelivery", ready}}, {{"inventory/jobitems/well_toxin", 1}}},
            {"doctor_toxin", "game/wasteland1/scientist", "player_start_from_wasteland", {}, {{"inventory/jobitems/well_toxin", 1}}},
            {"darts", town, foot, {{spring + "deadlydelivery", done}, {spring + "secretdelivery", taken}}, {{"inventory/jobitems/mindcontroldarts", 1}, {"ammo/crossbow/controller", 6}}},
            {"rescue", out, "player_start_wellspring_vehicle", {{spring + "secretdelivery", done}, {rescue, taken}}, {{"inventory/jobitems/keys/authority_access_card", 1}}},
            {"prison", "game/wasteland1/prison", "player_start_from_wasteland", {}, {}},
            // The resistance: the captain is free, his drive from the Ark, the data from the Dead City, and away in the airship.
            {"captain", town, foot, {{well, done}, {rescue, ready}}, {}},
            {"drive", out, "player_start_wellspring_vehicle", {{rescue, done}, {drive, taken}}, {}},
            {"drive_back", town, foot, {{drive, ready}}, {{"inventory/jobitems/id_drive", 1}}},
            {"data", out, "player_start_wellspring_vehicle", {{drive, done}, {data, taken}}, {}},
            {"data_back", town, foot, {{data, ready}}, {{"inventory/jobitems/research_data", 1}}},
            {"airship", "game/wasteland2/wasteland2", "qst_player_start_airship", {{data, done}, {spring + "traveltosubwaytown", taken}}, {}},
            // The second wasteland. What was found on the way there is left out.
            {"town", under, "player_start_initial_sequence",
             {}, {}},
            // An errand beside it that wants proof of beaten cars.
            {"roads", "game/wasteland2/wasteland2", "player_start_subwaytown_vehicle", {{spring + "traveltosubwaytown", done}, {subway + "bar", taken}}, {}, true},
            {"redstone", under, "player_start_return", {{spring + "traveltosubwaytown", done}, {subway + "winninginfluencewithredstone", taken}}, {}},
            {"jones", under, "player_start_redstone_debug", {{subway + "findforemanjones", taken}}, {}},
            {"mutants", "game/wasteland2/mutantcave", "player_start_from_wasteland_1", {{subway + "stopthemutantexpansion", taken}}, {}},
            {"still", "game/wasteland2/distillery", "player_start_from_wasteland", {{subway + "stopthemutantexpansion", ready}, {subway + "defend_distillery", taken}},
             {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            {"vault", under, "player_start_return", {{subway + "stopthemutantexpansion", done}, {subway + "findforemanjones", done}}, {}},
            {"plaza", "game/wasteland2/plaza", "player_start_from_subway", {{subway + "raidthegearheadvault", taken}}, {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            {"power", under, "player_start_return_from_vault", {{subway + "raidthegearheadvault", ready}}, {{"inventory/jobitems/plutonium_feltrite", 1}, {"inventory/jobitems/keys/management_office", 1}}},
            // The same places once more, for the jobs on the board.
            {"still_again", "game/wasteland2/distillery", "player_start_from_wasteland", {{subway + "raidthegearheadvault", done}, {subway + "stopthemutantexpansion", done}, {subway + "defend_distillery", done}, {subway + "posted/distillery_1", taken}},
             {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            {"mutants_again", "game/wasteland2/mutantcave", "player_start_from_wasteland_1", {{subway + "raidthegearheadvault", done}, {subway + "stopthemutantexpansion", done}, {subway + "defend_distillery", done}, {subway + "posted/cave_1", taken}},
             {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            {"plaza_again", "game/wasteland2/plaza", "player_start_from_subway", {{subway + "raidthegearheadvault", done}, {subway + "stopthemutantexpansion", done}, {subway + "defend_distillery", done}, {subway + "posted/plaza_1", taken}},
             {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            // With the cards from the first town.
            {"subway", under, "player_start_return_from_vault", {}, {{"inventory/cardsets/basic_cardset", 1}, {"inventory/collectorcard/settler_mayor_clayton", 1}, {"inventory/collectorcard/settler_sheriff_black", 1}}, true},
            {"power_plant", "game/wasteland2/power_surge", "player_start_from_wasteland", {{subway + "raidthegearheadvault", done}, {subway + "infiltratethepowerplant", taken}},
             // Those in there carry rounds for the assault rifle, which the shops of both towns sell.
             {{"weapon/settlermachinegun", 1}, {"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/settlermachinegun/standard", 120}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 200}, {"inventory/health/bandages", 6}}},
            {"power_done", under, "player_start_return", {{subway + "raidthegearheadvault", done}, {subway + "infiltratethepowerplant", ready}}, {}},
            {"canyon", "game/wasteland2/jackalcanyon", "player_start_from_wasteland", {{subway + "infiltratethepowerplant", done}, {subway + "winninginfluencewithredstone", done}, {subway + "retrieve_ark_equipment", taken}}, {}},
            {"war", under, "player_start_return", {{subway + "infiltratethepowerplant", done}, {subway + "winninginfluencewithredstone", done}, {subway + "retrieve_ark_equipment", ready}}, {{"inventory/jobitems/ark_equipment", 1}}},
            {"bridge", "game/wasteland2/wasteland2", "player_start_subwaytown_vehicle", {{subway + "retrieve_ark_equipment", done}, {subway + "hidden/delay_assault_bridge", done}, {subway + "assault_the_bridge", taken}},
             {{"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}, true},
            {"bridge_done", under, "player_start_return", {{subway + "retrieve_ark_equipment", done}, {subway + "hidden/delay_assault_bridge", done}, {subway + "assault_the_bridge", ready}}, {}},
            {"prime", "game/wasteland2/authority_base", "player_start_from_wasteland",
             {{subway + "assault_the_bridge", done}, {subway + "pickup_plasma", done}, {subway + "hidden/waitforplasmapickup", done}, {subway + "hidden/waitforplasmapickup2", done}, {subway + "hidden/pre_assault_capital_prime", done}, {subway + "assault_capital_prime", taken}},
             {{"weapon/plasmarifle", 1}, {"ammo/plasmarifle/standard", 200}, {"weapon/regimeshotgun", 1}, {"weapon/regimemachinegun", 1}, {"ammo/shotgun/buckshot_standard", 50}, {"ammo/regimemachinegun/standard", 300}, {"inventory/health/bandages", 10}}},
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
    for (size_t i = 0; i <= last; ++i)
        if (i == last || !all[i].beside) jobs.insert(jobs.end(), all[i].jobs.begin(), all[i].jobs.end());
    std::set<std::string> layers = jobs.empty() ? std::set<std::string>() : layersAfter(decls, jobs.back().first, jobs.back().second);
    // The lists of the last jobs are those of somebody who has won the best car. Nobody has here, so whoever has it still waits.
    const auto state = [&](const std::string& job) {
        JobState s = JobState::None;
        for (const auto& [name, to] : jobs)
            if (name == "jobs/wasteland2/subwaytown/" + job) s = to;
        return s;
    };
    if (state("infiltratethepowerplant") != JobState::None && state("starkys_challenge2") != JobState::Completed) layers.insert("lay/job/subway/subway_starky");
    // The Sheriff's jobs are as good as before the doctor's: their lists have his bridge still up, and who has been over it finds it down.
    if (std::any_of(jobs.begin(), jobs.end(), [](const auto& j) { return j.first == "jobs/wasteland1/hidden/kvasir_entrance_open" && j.second == JobState::Completed; }) && layers.erase("lay/job/kvasir/closed"))
        layers.insert("lay/job/kvasir/open");
    story.startAt(all[last].map, all[last].spot, jobs, layers);
    for (size_t i = 0; i <= last; ++i)
        for (const auto& [item, n] : all[i].items)
            // What a job asked for is gone again when it is over.
            if (i == last || (!all[i].beside && item.find("/jobitems/") == item.npos)) story.give(item, n);
    return true;
}

}  // namespace rage::game
