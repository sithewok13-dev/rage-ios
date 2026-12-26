// Plays the main story step by step without a screen: talks, takes, touches and travels as a player would, and says which
// jobs do not come as far as they should. What needs fighting or driving is left to rage_play.
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "engine/game/story/cli/session.h"
#include "engine/game/story/story_steps.h"

using namespace rage;
using namespace rage::game;

namespace {

const char* kUsage =
    "usage: rage_steps GAMEDIR [--through] [STEP...]\n"
    "  plays these steps of the story, or all of them, each from its own start\n"
    "  --through  goes on from one to the next instead, from the first one named to the end\n"
    "  --do FILE  does this in the step instead: lines as in the source of this program\n"
    "  --list     lists them\n";

// What to do in a step, one thing in a line:
//   talk DECL       to whoever has this interaction, taking every job he offers, until he has nothing more to say
//   take NAME       an item, once it can be taken
//   stand NAME      in the middle of a volume, or where a thing is
//   touch NAME      in the middle of the first piece of a volume, for those that are walls around a place
//   use NAME        a thing
//   trigger NAME    in place of what is not played here
//   wait SECONDS    or less, if the jobs are done before
//   go NAME         leave by this volume
//   accept JOB      without anybody
//   buy ITEM        from whoever sells it, for the money that he wants
//   look NAME       says where a thing is, which way it points and what it offers
struct Script {
    const char *step, *actions;
};
const Script kScripts[] = {
    {"start", "talk hagar/dan\ntake dan_pistol_1\ntake dan_sixpack_1\ntake dan_sixpack_2\ntake dan_sixpack_3\ntake prop_health_bandages_dan_2\nwait 12\n"
              "go volume_showgui_leveltransition_ghost_hideout"},
    {"hideout", "trigger target_jobs_setstate_1\nwait 1\ngo volume_showgui_leveltransition_1"},
    {"return", "talk hagar/dan"},
    {"supplies", "talk outrigger/rikter\ntalk outrigger/janus\nwait 1\ntalk outrigger/janus"},
    {"juno", "take prop_inventory_jobitems_juno_remains_1\nwait 1\ntalk outrigger/janus\nwait 1\ntalk hagar/dan"},
    {"buggy", "talk hagar/durar\nwait 1\ntalk outrigger/johan"},
    {"parts", "go volume_showgui_leveltransition_dam_facility_top"},
    {"dam", "take prop_pickup_wasted_garage_wg_alternator_1\ntake prop_inventory_jobitems_wg_distributor_1\ntake prop_pickup_wasted_garage_wg_piston_1\nwait 1\ngo volume_showgui_1"},
    {"dam_return", "talk hagar/durar\nwait 1\ntake prop_inventory_jobitems_towtruckradio_1\nwait 3\n"
                   "trigger target_relay_after_firstvehicle_cinematic\nwait 3"},
    {"barricade", "talk hagar/dan\nstand triggers_jobs_testplayer_for_activate_barricade\nwait 1\nstand triggers_trigger_45\nwait 1\n"
                  "stand func_mover_4_c4_use_volume_bb\nuse func_mover_4_c4_use_volume_bb\nstand triggers_trigger_45\nwait 30\ntalk hagar/dan"},
    {"message", "talk hagar/dan"},
    {"gate", "talk wellspring/guard1\nwait 60\ngo volume_showgui_wellspring_foot"},
    {"mayor", "talk wellspring/mayor_clayton_layer1"},
    {"end", "talk wellspring/mayor_clayton_layer1"},
    {"clothes", "stand triggers_jobs_testplayer_getarmor\nwait 1\ntalk wellspring/coffer\ntalk wellspring/mayor_clayton_layer1"},
    {"garage", "stand triggers_jobs_testplayer_rentgarage\nwait 1\ntalk wellspring/mick_layer1\nwait 2\ntalk wellspring/sheriff_black"},
    {"arming", "talk wellspring/rusty\ntalk wellspring/slim"},
    {"guns", "talk wellspring/rusty\nbuy inventory/vehicleupgrades/class2/dunebuster/weapons_machine_guns\nwait 1\ntalk wellspring/sheriff_black\ngo volume_showgui_leveltransition_garage"},
    {"dan", "talk hagar/dan\nwait 6\ntake prop_weapon_crossbow_1\nwait 3\ngo volume_showgui_leveltransition_vehicle_into_wellspring"},
    {"back", "talk wellspring/mayor_clayton_layer2\ngo volume_showgui_leveltransition_1"},
    {"crater", "touch msf_triggers_trigger_1\nwait 1\ntouch msf_triggers_trigger_3\nwait 5\nuse msf_func_mover_panel_1\nwait 30\ntake prop_pickup_jobitems_feltrite_sample_2\nwait 1\ngo volume_showgui_leveltransition_vehicle_into_wellspring"},
    {"crater_back", "talk wellspring/mayor_clayton_layer2\ngo volume_showgui_leveltransition_garage"},
    {"kvasir", "use func_mover_kvasir_intercomm_brush\nwait 40\ngo volume_showgui_leveltransition_scientist"},
    {"doctor", "stand triggers_trigger_approached_kvasir\nwait 30\nuse func_mover_placeforfeltrite\nwait 90\ntalk wasteland1/doctor_kvasir\ngo volume_showgui_leveltransition_fel_accpt"},
    {"deadcity", "go volume_showgui_leveltransition_deadcity_1"},
    {"streets", "go volume_showgui_leveltransition_dc_central"},
    {"hospital", "take prop_inventory_jobitems_defib_upgrade_1\nwait 1\ngo volume_showgui_leveltransition_wl"},
    {"way_back", "go volume_showgui_leveltransition_scientist"},
    {"doctor_back", "stand triggers_trigger_approached_kvasir\nwait 90\ngo volume_showgui_leveltransition_upgrade_rdy"},
    {"home", "go volume_showgui_wellspring_foot"},
    {"report", "talk wellspring/mayor_clayton_layer2"},
    {"last", "talk wellspring/sheriff_black"},
    {"sponsor", "talk wellspring/jackie\ngo volume_showgui_leveltransition_garage"},
    {"tv", "go volume_showgui_leveltransition_bash_tv1"},
    {"stiles", "talk wasteland1/producer"},
    {"contest", "trigger target_relay_setjobs_readytoturnin\nwait 1\ntrigger target_jobs_testplayer_normal\nwait 1"},
    {"winner", "talk wasteland1/producer\nwait 2"},
    {"letter", "talk wellspring/jackie\nwait 1"},
    {"hatch", "go volume_showgui_leveltransition_well"},
    {"well", "wait 1\ntake prop_inventory_jobitems_well_toxin_1\nwait 1\ngo volume_showgui_leveltransition_2"},
    {"well_back", "talk wellspring/carlson\nwait 1"},
};

int failures = 0;
void fail(const std::string& what) {
    std::printf("  FAIL %s\n", what.c_str());
    ++failures;
}

const Entity* talker(Session& s, const std::string& decl) {
    for (const Entity& e : s.world->entities())
        if (e.present() && e.fields.text("aiEditable.interactions.playerInteraction") == "pcinteractions/" + decl) return &e;
    return nullptr;
}

void talk(Session& s, const std::string& decl) {
    const Entity* e = talker(s, decl);
    if (!e) return fail("nobody is there who has " + decl);
    s.face(*e, 90);
    s.wait(1);
    if (s.people->usable() != e->id) return fail(e->name + " has nothing to say");
    // He is done when he stays silent for a while.
    double quiet = 0;
    for (double t = 0; t < 240 && quiet < 1; t += 0.25) {
        if (s.people->offer()) {
            std::printf("  takes the %s %s\n", "job", s.people->offer()->job.c_str());
            s.people->answer(*s.world, true);
        } else if (s.people->usable() == e->id) {
            const size_t before = s.said.size();
            s.people->use(*s.world);
            s.wait(0.25);
            // Reminders of a job that is under way would go on for ever.
            if (s.said.size() > before && std::count(s.said.begin(), s.said.end(), s.said.back()) > 1) break;
        }
        s.wait(0.25);
        const Person* p = s.people->find(e->id);
        quiet = p && (p->talking() || s.people->usable() == e->id || s.people->offer()) ? 0 : quiet + 0.25;
    }
}

bool reached(Session& s, const std::string& job, JobState want) {
    const JobState is = s.story.jobs().state(job);
    return is != JobState::Failed && int(is) >= int(want);
}

// The jobs that the step has to bring to where the next one starts.
std::vector<std::pair<std::string, JobState>> goals(size_t step) {
    const std::vector<StoryStep>& all = storySteps();
    size_t next = step + 1;
    while (next < all.size() && all[next].beside) ++next;
    return next < all.size() && !all[step].beside ? all[next].jobs : std::vector<std::pair<std::string, JobState>>();
}

void leaveBy(Session& s, const std::string& volume) {
    const Entity* v = s.world->find(volume);
    if (!v || !v->present() || !v->clip) return fail(volume + " is not there");
    const Vec3 c = v->clipBounds.center(), at{c.x, c.y, v->clipBounds.min.z};
    const Entity* to = s.world->find(v->fields.text("facingTarget"));
    s.stand(at, to ? std::atan2(to->origin.y - at.y, to->origin.x - at.x) : 0);
    if (transitionAt(*s.world, s.who.feet, s.who.yaw) != v->id) return fail(volume + " does not offer itself");
    s.world->use(v->id, s.world->player());
    s.wait(1);
    if (!s.story.leaving()) return fail(volume + " leads nowhere");
}

void act(Session& s, size_t step, const std::string& verb, const std::string& what) {
    std::printf(" %s %s\n", verb.c_str(), what.c_str());
    if (verb == "talk") return talk(s, what);
    if (verb == "go") return leaveBy(s, what);
    if (verb == "accept") return void(s.world->applyJob(what, JobState::Accepted));
    if (verb == "buy") {
        // Guns for vehicles are paid with what races bring.
        const Field* d = s.decls.find("vehicleupgrade", what);
        const std::string money = "inventory/currency/race_certificates";
        const int price = d ? int(d->number("edit.price")) : -1;
        if (price < 0 || s.story.count(money) < price) return fail("cannot pay for " + what);
        s.story.give(money, -price), s.story.receive(what, 1);
        return s.step();
    }
    if (verb == "wait") {
        const auto want = goals(step);
        const double seconds = std::strtod(what.c_str(), nullptr);
        for (double t = 0; t < seconds; t += 0.5) {
            s.wait(0.5);
            if (t > 1 && !want.empty() && std::all_of(want.begin(), want.end(), [&](const auto& g) { return reached(s, g.first, g.second); })) break;
        }
        return;
    }
    const Entity* e = s.world->find(what);
    if (!e || !e->active) return fail(what + " is not there");
    if (verb == "take") {
        for (int n = 0; n < 180 && !s.story.canTake(*s.world, e->id); ++n) s.wait(0.5);
        if (!s.story.take(*s.world, e->id)) fail(what + " cannot be taken");
    } else if (verb == "stand") {
        const Vec3 c = e->clipBounds.center();
        s.stand(e->clip ? Vec3{c.x, c.y, e->clipBounds.min.z} : e->origin, s.who.yaw);
    } else if (verb == "touch" && e->clip) {
        // Some are walls around a place, with nothing in their middle.
        const Vec3 c = e->clip->pieces.empty() ? Vec3{} : e->clip->pieces[0].bounds.center();
        s.stand(e->origin + e->axis.toWorld(c) - Vec3{0, 0, kEyes / 2}, s.who.yaw);
    } else if (verb == "look") {
        const char* const offer = s.world->promptOf(*e);
        std::printf("  %s, at %.0f %.0f %.0f, ahead %.2f %.2f %.2f%s%s\n", e->present() ? "there" : "not there", double(e->origin.x), double(e->origin.y), double(e->origin.z),
                    double(e->axis.x.x), double(e->axis.x.y), double(e->axis.x.z), offer ? ", " : "", offer ? offer : "");
    } else if (verb == "use") {
        if (!s.world->promptOf(*e)) return fail(what + " does not offer itself");
        s.world->use(e->id, s.world->player());
    } else {
        s.world->activate(e->id, s.world->player());
    }
    s.step();
}

// Puts right what a step failed to do, so that the next one can be tried.
void settle(Session& s, size_t step) {
    for (const auto& [job, state] : goals(step))
        if (!reached(s, job, state)) {
            if (step + 1 < storySteps().size() && storySteps()[step + 1].later) std::printf("  as if done: %s\n", job.c_str());
            else fail(job + " is " + jobStateName(s.story.jobs().state(job)) + ", not " + jobStateName(state));
            s.world->applyJob(job, state);
        }
    s.step();
}

bool enter(Session& s, const StoryStep& step) {
    s.said.clear();
    if (!s.enter()) return fail("cannot enter " + s.story.map()), false;
    s.wait(1);
    std::printf(" in %s at %s\n", s.story.map().c_str(), s.story.spot().c_str());
    // Some transitions name a place without the number at its end.
    const Entity* p = s.world->get(s.world->player());
    if (!p || std::none_of(s.world->entities().begin(), s.world->entities().end(), [&](const Entity& e) {
            return e.className == "idPlayerStart" && e.name.compare(0, step.spot.size(), step.spot) == 0 && length(e.origin - p->origin) < 1;
        }))
        fail("not at " + step.spot);
    return true;
}

// Which layers the jobs have led to, and which the game's table says.
void compareLayers(Session& s, size_t step) {
    const auto& jobs = storySteps()[step].jobs;
    if (jobs.empty()) return;
    const std::set<std::string> want = layersAfter(s.decls, jobs.back().first, jobs.back().second);
    const std::vector<std::string> on = s.story.worldOptions().layers.value_or(std::vector<std::string>());
    const std::set<std::string> is(on.begin(), on.end());
    if (want.empty()) return void(std::printf("  the game has no table of layers for this job\n"));
    for (const std::string& l : want)
        if (!is.count(l)) std::printf("  layer %s is off, but on in the game's table\n", l.c_str());
    for (const std::string& l : is)
        if (!want.count(l)) std::printf("  layer %s is on, but not in the game's table\n", l.c_str());
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::vector<std::string> names;
    bool through = false;
    std::string dir, instead;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--list") {
            for (const StoryStep& s : storySteps()) std::printf("%-11s %s, %s\n", s.name.c_str(), s.map.c_str(), s.spot.c_str());
            return 0;
        }
        if (a == "--through") {
            through = true;
        } else if (a == "--do" && i + 1 < argc) {
            std::ifstream in(argv[++i]);
            std::stringstream text;
            text << in.rdbuf();
            instead = text.str() + "\n";
        } else if (dir.empty()) {
            dir = a;
        } else {
            names.push_back(a);
        }
    }
    if (dir.empty()) return std::fputs(kUsage, stderr), 2;
    const std::vector<StoryStep>& all = storySteps();
    for (const std::string& n : names)
        if (std::none_of(all.begin(), all.end(), [&](const StoryStep& s) { return s.name == n; })) return std::fprintf(stderr, "no such step: %s\n", n.c_str()), 2;
    std::string error;
    Data data;
    if (!data.open(dir, error)) return std::printf("%s\n", error.c_str()), 1;

    std::unique_ptr<Session> s;
    std::string summary;
    for (size_t i = 0; i < all.size(); ++i) {
        const StoryStep& step = all[i];
        const bool named = names.empty() || std::find(names.begin(), names.end(), step.name) != names.end();
        if (!named && !(through && s)) continue;
        std::printf("%s\n", step.name.c_str());
        const int before = failures;
        if (through && s) {
            if (!s->story.leaving()) s->story.goTo(step.map, step.spot);
            s->story.leave(*s->world);
            compareLayers(*s, i);
        } else {
            s = std::make_unique<Session>(data);
            if (!startAtStep(s->story, s->decls, step.name)) return 1;
        }
        if (enter(*s, step)) {
            for (const Script& script : kScripts)
                if (step.name == script.step) {
                    std::istringstream lines(instead.empty() ? script.actions : instead);
                    for (std::string verb, what; lines >> verb >> what;) act(*s, i, verb, what);
                }
            if (instead.empty()) settle(*s, i);
        }
        summary += (failures == before ? "  ok    " : "  FAIL  ") + step.name + "\n";
    }
    std::printf("\n%s", summary.c_str());
    return failures ? 1 : 0;
}
