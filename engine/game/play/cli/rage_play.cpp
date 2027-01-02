// Plays a level without a screen: a script says what the player does, and pictures can be taken on the way.
//
//   rage_play GAMEDIR LEVEL [options] COMMAND...
//   rage_play GAMEDIR new --save FILE loop story town
#ifdef __linux__
#include <malloc.h>
#endif
#include <chrono>
#include <ctime>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <numeric>
#include <iterator>
#include <set>
#include <sstream>

#include "engine/core/memory.h"
#include "engine/game/app/doings.h"
#include "engine/game/app/feedback.h"
#include "engine/game/app/journal.h"
#include "engine/game/app/menu.h"
#include "engine/game/app/menu_facts.h"
#include "engine/game/town/crafting.h"
#include "engine/game/town/goods.h"
#include "engine/game/town/shop.h"
#include "engine/game/play/campaign.h"
#include "engine/game/play/openers.h"
#include "engine/game/play/car_combat.h"
#include "engine/game/play/car_gadgets.h"
#include "engine/game/play/deeds.h"
#include "engine/game/play/hints.h"
#include "engine/game/race/race_part.h"
#include "engine/game/play/cli/company.h"
#include "engine/game/play/cli/fall_report.h"
#include "engine/game/play/cli/bot.h"
#include "engine/game/play/cli/courier.h"
#include "engine/game/play/cli/monkey.h"
#include "engine/game/play/cli/one_thumb.h"
#include "engine/game/play/cli/watcher.h"
#include "engine/game/play/cli/gait.h"
#include "engine/game/play/cli/heard.h"
#include "engine/game/play/cli/stages.h"
#include "engine/game/play/cli/leaps.h"
#include "engine/game/play/cli/made_out.h"
#include "engine/game/play/cli/things.h"
#include "engine/game/play/cli/put_away.h"
#include "engine/game/play/cli/sudden_ends.h"
#include "engine/game/play/cli/revisit.h"
#include "engine/game/play/cli/twins.h"
#include "engine/game/play/cli/on_foot.h"
#include "engine/game/play/cli/gun_table.h"
#include "engine/game/play/cli/race_life.h"
#include "engine/game/play/cli/car_stranger.h"
#include "engine/game/play/cli/made_up_pad.h"
#include "engine/game/play/cli/shown.h"
#include "engine/game/play/cli/stranger.h"
#include "engine/game/play/credits.h"
#include "engine/game/play/game_sound.h"
#include "engine/game/vehicle/cli/thumb.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/job_board.h"
#include "engine/game/world/legend.h"
#include "engine/game/world/script_machine.h"
#include "engine/game/world/entities.h"
#include "engine/render/resolution_scaler.h"
#include "engine/render/preview/flash_meter.h"
#include "engine/render/page_room.h"
#include "engine/render/preview/flicker_meter.h"
#include "engine/render/preview/software_renderer.h"

using namespace rage;
using namespace rage::game;

namespace {

const char* const kBandages = "inventory/health/bandages";

const char* kUsage =
    "usage: rage_play GAMEDIR LEVEL [options] COMMAND...\n"
    "  LEVEL is an id such as sp:game/wasteland1/ghost_hideout, or for the campaign \"new\", \"continue\"\n"
    "  or \"step:NAME\", a point of the story as listed by rage_steps; \"step:ark\" is the very beginning\n"
    "  or \"try:NAME\", what \"Try something\" in the app starts: race, clock, show, resupply, toy, cards. It never saves\n"
    "options\n"
    "  --save FILE    of the campaign (default: nothing is saved)\n"
    "  --loads HOW    never: \"resume\" only saves, and the next level is entered without reading the save, as in the app while\n"
    "                 it runs; only a failed mission still goes on from the save. often: also once more in each level just entered\n"
    "  --out DIR      where pictures go (default .)\n"
    "  --size WxH     of pictures (default 960x540)\n"
    "  --seed N       of everything random\n"
    "  --damage F     factor on what the player takes\n"
    "  --settings A,B  as the app keeps them, in hundredths: \"difficulty 200,music 0\"\n"
    "  --skill N      0 easy, 1 normal, 2 hard, 3 nightmare: only what the data gives by it, so with --damage\n"
    "  --assist DEG   aim assist\n"
    "  --clock SECONDS  as if each level had gone on for that long already\n"
    "  --no-help      none for who falls again and again in the same place\n"
    "  --twins DIR    --loads never, and at each arrival it is tried whether the level is just the same for who loads that save;\n"
    "                 needs --save. Where not, it is tried once more by who was there but with the game loaded: whose fault it is\n"
    "  --twins-every SECONDS   not at the arrivals but on the way, whenever a save could be made and so much later\n"
    "  --twins-from, --twins-until SECONDS  only then\n"
    "  --twins-quick           whenever the app would save on its way to the background, also in a fight, and the other one is no\n"
    "                          new process but loads in this one\n"
    "  --twins-do COMMANDS     what both of them do, in one word: \"close census wait 25\"\n"
    "  --revisit DIR  each time the jobs or their notes have changed, a copy of him leaves the level and comes back to where he last\n"
    "                 came in: is the task the same, and does a note that has had its turn come again within a minute?\n"
    "  --losses       at the end: how much would be lost if the app was put away and ended, over all moments, and by what keeps\n"
    "                 it from saving\n"
    "  --no-spares    without the saves for an end without warning\n"
    "  --ends DIR     with continue: goes on in that folder of saves as the app does after an end without warning, with either answer,\n"
    "                 and compares with what was written down there when it saved; see killed\n"
    "  --put-away DIR  at awkward moments, each of them once, it saves as the app does when it is put away, and ends with code 77:\n"
    "                 to be started again with continue, until it ends with another. What there was is written down in that folder\n"
    "  --stop         at the first failure\n"
    "  --piles        print what is in use before each level is left; see memory\n"
    "  --log          print what happens in the level\n"
    "  --memory MB    to load the picture into, as on a phone (default: no limit)\n"
    "  --walls HOW    what is hidden behind walls: on (left out, as in the app), off (drawn all the same), or check: both,\n"
    "                 and how many pixels differ\n"
    "  --film SECONDS a picture every so often, film_0000.png and so on\n"
    "  --stages       pictures of all that is staged: the first seconds in each level, the films (with --watch), and who speaks to the player\n"
    "  --wav FILE     what it sounds like\n"
    "  --slow MS      with monkey: tells of steps that take longer\n"
    "  --most-links N it is a failure if a step looks at more links of the paths for the arrow. That is what makes steps long in large\n"
    "                 levels, and unlike the time it is the same on a busy machine. A line with HITCH for each\n"
    "  --paced        a step every 1/60 second as in the app, so that what works beside the game has its time; tells at the end how long steps took\n"
    "  --sums         every second a sum over all that a save would hold, over what is drawn and shown, and over what is\n"
    "                 heard, and of what the bot has pressed; of two runs that should be the same it shows where they part\n"
    "                 With RAGE_KEPT=PATH what would be saved is written to PATH0, PATH1 and so on, to find what differs\n"
    "  --draws        after every step all is asked for that a picture would show, as in the app, but no picture is made\n"
    "  --sums-from SECONDS  the same at every step from then on\n"
    "  --things-from N, --things-to N  between these steps: what has changed, by name, each with a sum; see same.sh\n"
    "  --pictures     loads all that pictures need, as the app does, though none may be asked for\n"
    "  --end-at N     the end, whatever is still to be done, after so many steps\n"
    "  --frames HOW   the game gets its time as from a phone: 60, 120, 30 or 15 pictures a second, or uneven, all of these in turn.\n"
    "                 The bot thinks 15 times a second then, and presses the same at any of them\n"
    "  --asks         as in the app, all that its pictures and its menu ask for is asked before the first step and every 7 after\n"
    "  --first again|leave  with --asks: the menu starts a race again, or leaves it, before its first step\n"
    "  --subtitles FILE  what is said, and what the picture shows of it; not together with --wav or --sounds\n"
    "  --sounds FILE  a table of all sounds that were asked for: how often, whether they exist, how long and how loud they were;\n"
    "                 tells of what goes on and on although whoever it belongs to is dead or gone (STILL HEARD)\n"
    "  --heard FILE   what became of each sound that was asked for, how well words could be understood and what the picture showed\n"
    "                 of them, a line each, for heard.py; not together with --asks\n"
    "  --echo F       how much of the echo of rooms, 0 to 1 (default 1); with --log and --wav the rooms are named\n"
    "  --phone        the sound as for the loudspeaker of a phone, not for headphones\n"
    "  --late N       what is seen blurred since its pages are not there yet, with N of them taken for each of 30 pictures a second (the app: 48)\n"
    "  --jumps        what jumps on the way where a shape for another distance is taken: drawn twice at every 12th step, and saved\n"
    "                 as jump_*a.png and b.png if it is much\n"
    "  --flashes      how much the picture flashes, measured at every second step: where there are more than 3 a second, and at the end\n"
    "  --calm         as with Reduce flashing in the settings\n"
    "  --brightness B as in the settings: 0.7 to 1.5, usually 1\n"
    "  --warm N       pictures as on a device that has too much to do: 1 without the extra effects, 2 to 5 smaller as well and\n"
    "                 from 3 on with the least of all effects; 6 that at full size, as when it is hot but keeps up\n"
    "  --haze         hot air and blasts bend what is behind them, which the app does not do yet\n"
    "  --focus        what is far is blurred as the level says; the same\n"
    "  --effects L    low, medium or high: the switch in the settings\n"
    "  --watch        cinematics to their end; otherwise they are skipped as soon as that is possible\n"
    "  --able, --careful   the bot fights as a careful person does: bursts at heads, out of sight when it is hurt, searches the\n"
    "                 dead, and looks for a view of whom it cannot get to\n"
    "  --defib HOW    how the bot gets up again when it fell: well (without it), badly or not\n"
    "  --emp          the bot makes EMP grenades as soon as it has the plan and the parts, for turrets and those of the Authority\n"
    "  --gadgets      the bot puts out sentry bots and turrets in a fight, and makes more of them from the parts it finds\n"
    "  --files        a level whose picture files are missing cannot be entered, as in the app\n"
    "  --knows-shields  the bot goes round who has a shield, or throws what bursts, before it has learnt that by falling\n"
    "  --shown        every text that comes over the picture, whether that was in a fight, and how long there was no arrow; see shown.h\n"
    "  --doings       tells what a report from the app would tell of what the player does\n"
    "  --person       the bot plays as slowly and unsteadily as somebody on a phone (guesses, see person.h), with the\n"
    "                 aim assist of the app; it is --able and --thrifty then, and gets up badly\n"
    "  --one-thumb    it does nothing at the same time as anything else, see one_thumb.h\n"
    "  --habit NAME   with --person, and more than one if wanted: clumsy (aims badly, without help), firstgun (another only when it is empty for good),\n"
    "                 nothrow (nor gadgets), nobandage, nosearch (of the dead), runs (past everybody unless nothing leads on),\n"
    "                 stands (still while he shoots, and never hides), empties (each magazine at whoever he sees), nodefib,\n"
    "                 doors (his only save is that of the way in: whoever falls begins the level again; needs --save),\n"
    "                 nofists (does not strike when nothing is left to fire), newcomer (does not know that a great enemy has weak spots)\n"
    "  --pad          the bot has nothing but a controller, see made_up_pad.h; with --shown the texts are those for it\n"
    "  --pad-goes S   the same, and every S seconds it goes for a moment, with whatever he held\n"
    "  --wary         with --person: takes cover at half of the health, heals at 40 and waits until it is well\n"
    "  --falls-behind  he falls, once for each, right after something has shut near him, and must get on from where he is back\n"
    "  --shuts-within FAR  with --falls-behind: how near that is, 1500 units if not given; a script may shut a door far behind him\n"
    "  --shuts-of NAME  with --falls-behind: only for this one; may be given again for more\n"
    "  --shuts-after SECONDS  with --falls-behind: how soon he falls, 3 if not given; where he wakes up may hang on it\n"
    "  --keep-shuts FOLDER  with --falls-behind: a save each from before that fall and from after it, to go on from\n"
    "  --robbed SECONDS  all of what \"emptybag\" takes is taken from him so often, on foot: whatever he must do has to go without\n"
    "  --company      for each level: how those on the player's side fare in a fight, whom of the others he has to look for,\n"
    "                 and how long he has no round for any gun\n"
    "  --ledger       for each level: the rounds he had, found, bought, used and has left\n"
    "  --deeds FILE   what counts for the achievements goes on from that file and back into it, as in the app\n"
    "  --gait FILE    writes whose feet slide, whose bones jump, who floats, and who looks away while talking\n"
    "  --faults       tells of enemies who slide, stand in a wall, shoot through closed things and the like\n"
    "  --collects     with --thrifty: it goes for every collector's card as soon as there is a way to it\n"
    "  --thrifty      the bot changes weapon when one is empty, picks up what is near after a hunt, and gets its time back\n"
    "                 when it dies\n"
    "commands\n"
    "  try COMMAND                 any of these, but it is no failure when it does not get there in its time\n"
    "  wait SECONDS                do nothing\n"
    "  move FORWARD RIGHT SECONDS  the stick, -1 to 1\n"
    "  struck AMOUNT YAW DAMAGE    the player, from that side; DAMAGE is a declaration, or \"-\"\n"
    "  sprint|crouch|aim on|off    held from here on\n"
    "  turn YAW PITCH              degrees; left and up are positive\n"
    "  look YAW PITCH              the same, absolute\n"
    "  face ENTITY                 look at it\n"
    "  fire N | jump | reload | use | heal | melee | throw | ammo\n"
    "  load AMMO                   this kind, for the weapon in hand\n"
    "  scope                       look closer through it, or not so close again\n"
    "  gadget                      puts to use again what was used last, such as a turret\n"
    "  bombcar X,Y,Z...|ENTITY [SECONDS]  sends one along these points, or after somebody, and sets it off\n"
    "  burst SECONDS               keeps the trigger down\n"
    "  wingsticks [SECONDS]        throw at the targets of the training as they come up\n"
    "  pull NAME                   use a lever or a button, until it does not offer itself any more\n"
    "  give ITEM [N]               \"weapon/regimeshotgun\", \"throwable/wingstick\"\n"
    "  friends                     everybody who is no quarry, what may blow up beside them, and whether the player's means hurt them\n"
    "  census                      every fighter that is up, and what he is about\n"
    "  surroundings                all that is no enemy: where it is, what burns and flies, what is shown\n"
    "  hollows                     where somebody has room to stand under a lift, wherever it stops: to be shut in there?\n"
    "  outandin                    leaves the level and comes back to it at once\n"
    "  emptybag                    no rounds, bandages, dollars, nothing to throw or to build with; the weapons stay\n"
    "  useitem ITEM                a turret is put up, an infusion is taken\n"
    "  page | press ID             what an open shop shows, and its buttons\n"
    "  trade                       buy one of everything in the shop that is open, sell what can be sold, and check it\n"
    "  outfit                      make bandages, go to whoever sells things here and stockup, as a careful player\n"
    "  shops                       the same, only with --person\n"
    "  stockup                     in the open shop: sell the junk, buy a gun for the rounds in the bag, then what is short\n"
    "  bench [RECIPE TIMES]        open the workbench and make one of everything, or one thing that often\n"
    "  reach                       fail for all of an open screen that a controller cannot get to\n"
    "  close                       leave the shop, if one is open\n"
    "  enter [SECONDS]             presses what a controller is on, over and over, until the screen can be left\n"
    "  weapon NAME|next            and waits until it is in the hands\n"
    "  throwable NAME              the one that throw throws\n"
    "  place X Y Z YAW             put the player somewhere\n"
    "  go ENTITY|X,Y,Z [SECONDS]   the bot walks there and fights on the way\n"
    "  touch ENTITY [SECONDS]      the bot walks into a trigger\n"
    "  run ENTITY|X,Y,Z [SECONDS]  the same without fighting\n"
    "  stroll [SECONDS]            anywhere but where the arrow leads: to things nearby, or off in some direction, leaps too\n"
    "  wander [PLACES [SECONDS]]   to places that one can walk to, or drive in the open country, one after the other, waits there, at times\n"
    "                              goes back to where it began. From then on the program ends as soon as a job or the level\n"
    "                              changes, or fails if that takes longer than SECONDS\n"
    "  afoot [SECONDS]             towards the goal without a vehicle, for as long as that gets it nearer\n"
    "  entrances                   once in each level for each thing to do there: \"stuck 0\", on for a while, and \"stuck 1\"\n"
    "  hunt [SECONDS]              the bot goes after everyone who is there\n"
    "  round [SECONDS]             the same until a screen opens, as between the rounds of a contest\n"
    "  near ENTITY DISTANCE        put the player in front of it, looking at it\n"
    "  bring ENTITY [DISTANCE]     puts somebody in front of the player, on the same floor (400 away)\n"
    "  meet ENTITY [DISTANCE]      the other way round: the player to where somebody is, with a free way between\n"
    "  gather [DISTANCE SECONDS]   the bot picks up rounds and bandages and searches the dead\n"
    "  shoot ENTITY|X,Y,Z TEXT [N] single rounds at it until TEXT is in the log, at most N\n"
    "  hold SECONDS                the bot defends itself\n"
    "  break ENTITY [SECONDS]      the bot looks for a place from where it can shoot a gas bottle, and does\n"
    "  foe [SECONDS]               the bot fights the great enemy whose health is shown\n"
    "  snipe [SECONDS]             the bot stays where it is and shoots at every enemy in sight, however far\n"
    "  hears                       the names of the sounds that go on and on now, with --asks or --sums; for --twins-do\n"
    "  listen                      with --sounds: puts the ear, and nothing else, at everything that sounds on and on, and names\n"
    "                 what is not to be heard even there\n"
    "  shot NAME                   save NAME.png\n"
    "  flicker NAME [SECONDS]      what flickers, seen from here with the eye still: at every step, then with the time still\n"
    "                              and the eye moved by less than a hair, where surfaces fight for one depth. NAME_*.png\n"
    "  shotof ENTITY NAME [ANGLE DISTANCE]   the same, of somebody; degrees from its front\n"
    "  sweep NAME [EVERY [FIRST COUNT]]   pictures from all over the floor and roads, one place each EVERY units, as NAME_0001_a.png\n"
    "                              and so on: the two widest views and the closest wall; from the FIRST place on\n"
    "  madeout NAME PLACES.txt [foes] [all]   how bright everything there to be taken or used is, or everybody hostile, and how it\n"
    "                              stands out from what is around it, with pictures. PLACES: from where, made by the first run;\n"
    "                              give the same to another build and compare the two outputs with made_out.py.\n"
    "                              all: also what only comes or shows later, or was taken\n"
    "  answer yes|no|story               to the offer of a job\n"
    "  agree                       yes, if there is an offer\n"
    "  visit INTERACTION [SECONDS] the bot walks up to whoever has it, until it can talk to them\n"
    "  talk [SECONDS]              use whoever is in front until there is an offer or nothing more to say\n"
    "  foot ENTITY|X,Y,Z [N [1]]   looks for a way with the player's own movement, jumps included, in N thousand places,\n"
    "                              walks it and takes what is there; 1: through narrow gaps as well\n"
    "  leaps [N [WIDE [FILE.txt [own]]]] from all the floor he can walk to, in N thousand places: which jumps lead through something\n"
    "                              solid, and into which places no wider than WIDE one gets but not out again; FILE: more\n"
    "                              places where he can stand, x y z each; own: only from those, not from all the floor of the paths\n"
    "  escape FX FY FZ HOW YAW X0 Y0 Z0 X1 Y1 Z1 [S]   makes that jump of leaps (HOW there: is put there), and then whether he gets out of the box by\n"
    "                              pressing everything for S seconds\n"
    "  take ENTITY                 the bot walks up to a thing and uses it\n"
    "  fetch S                     the bot walks up to what the arrow leads to, opens what is over it and takes it\n"
    "  walk ENTITY|X,Y,Z [SECONDS] on foot along the roads and paths of an open level\n"
    "  board | leave               the vehicle\n"
    "  tip                         turn the vehicle on its back\n"
    "  park X Y Z YAW              put the vehicle somewhere\n"
    "  floor ENTITY|X,Y,Z          the floor nearest to it, and whether the level knows a way there from here\n"
    "  ladders                     where they are\n"
    "  lifts                      stands on many points of every lift and tells where there is no arrow\n"
    "  arrows [EVERY]              puts the player all over the floor that he gets to from here, and tells where no arrow leads on\n"
    "  around                      what stands around him, as far as 150 units\n"
    "  relief ENTITY|X,Y,Z [EVERY]  how high the ground is around it; a star where something holds vehicles only\n"
    "  trek ENTITY|X,Y,Z           drives as near to it as a vehicle gets, over open ground too\n"
    "  takeoff DRONE X,Y,Z>X,Y,Z...  [N]  along a line at full power and off its end, until the drone was hit, at most N times\n"
    "  reaches DRONE               whether the vehicle can get to a drone in the air at all, with nobody at the wheel\n"
    "  leap DRONE [RUNS]           put the vehicle down all round a drone in the air and drive at it, until that works; with\n"
    "                              RUNS only on roads, and what is printed then can be given to vault\n"
    "  garage KEY|-                drives out of a town's garage with that one from here on\n"
    "  vault TARGET X,Y,Z BY|- [SPEED [TRIES]]   drives there, turns round, and jumps at the target from there, past BY; without help\n"
    "  footcars [SECONDS]          on foot, at the vehicles that come: how many shots each takes\n"
    "  carthings [SECONDS]         at the wheel: what the chosen thing, used again and again, does to those who come\n"
    "  foes [DISTANCE]             the other vehicles, and how the own one is\n"
    "  send VEHICLE                it comes now\n"
    "  wreck VEHICLE               blows it up, as he would\n"
    "  gang SECONDS                after every vehicle that comes, the nearest first\n"
    "  chase VEHICLE SECONDS       drive after it and shoot, until it is a wreck\n"
    "  ram VEHICLE SECONDS         the same without shooting\n"
    "  gun on|off                  the trigger, while driving\n"
    "  leaves on|off               leaves the fight to turrets, bots and bomb cars, and shoots only at who gets close\n"
    "  gunnext | repair            the vehicle's next weapon; mend it\n"
    "  memory NAME                 what is in use now, and how many things there are\n"
    "  cards [DISTANCE]            goes to every collector's card that near and takes it\n"
    "  greet [DISTANCE]            to everybody that near who has something to say or to offer, and yes to it\n"
    "  offers [JOB...]             for programs: people with something to say, doors, boards, the state of every job, and which\n"
    "                              of these jobs could be given now\n"
    "  deeds                       the achievements, what each lacks, and what was counted for them\n"
    "  hint NAME                   how that hint of the data reads here\n"
    "  carry NAME                  chooses what the vehicle has to use by the end of its name, and uses it\n"
    "  shotcar VEHICLE|mine NAME [ANGLE DISTANCE]   a picture of a vehicle\n"
    "  steer PEDAL WHEEL SECONDS   -1 to 1 each: the vehicle by hand; a PEDAL of 2 is with the boost\n"
    "  drive ENTITY|X,Y,Z [SECONDS]  along the roads, until it is there\n"
    "  deliver [SECONDS] [through]  Stanley's mail or meteors, one after the other as the arrow leads; fires at whoever is in the sights.\n"
    "                              through: without braking before each\n"
    "  courier [SECONDS GRIP CUTS] the same mail along the same way, driven by somebody who is in a hurry\n"
    "  ride ENTITY|X,Y,Z SECONDS   the same, but only for so long\n"
    "  thumb CLUMSY BOOST          how the bot drives: 0 to 1, and 0 or 1\n"
    "  visitmap MAP                into that level, whatever the story says of it\n"
    "  entry RACE                  as if somebody had taken the entry for it; then travel\n"
    "  race [SKILL SECONDS]        another one drives the race, that well\n"
    "  racers                      who drives in it, and where they are\n"
    "  event                       at a board of races: chooses what the mission needs, or buys what that needs, and goes back\n"
    "  racemenu again|leave        what the menu can do in a race, without a step before\n"
    "  guntable                    what every gun is like with every kind of round, measured; hands out all of them\n"
    "  carstranger PLACE short|mixed|things   the same at the wheel of every vehicle that the level has for him, about where his own stands.\n"
    "                              things: whether all that lies about can be taken, and what becomes of the vehicles of others when they are wrecked\n"
    "  stranger PLACE full|empty|mixed   tries everything there is in the hands and every button on the glass, here and as he stands now: what comes\n"
    "                              of each, and ODD where it is nothing. PLACE is only what the lines call it; hands out all of it.\n"
    "                              mixed: each button in the middle of each other one, and what he has must stay the same\n"
    "  throwbench                  throws what is chosen at whoever is there, from 3 to 45 m and with the eyes beside him\n"
    "  bagtable                    all else in the bag: what it does, costs and is made of\n"
    "  carguntable                 the same for the guns and rockets of vehicles\n"
    "  racelife RACE [RATE]        that race as on a phone with so many pictures a second: the app put away while it loads, at the\n"
    "                              lights and in the middle, left, entered again, lost, \"Race again\", won, and back. Needs --save;\n"
    "                              with --memory the system wants some back at the worst moments\n"
    "  racewild RACE [RATE]        that race by somebody who does anything at any moment: drives badly or backwards, is blown up around\n"
    "                              the finish, begins again, gives up, puts the app away. Says what it does not pay, or pays twice\n"
    "  travel [MAP]                use the way out in front; the next level loads\n"
    "  resume                      save, go on from the file, and compare\n"
    "  away                        the same at once, as when the app is left in the middle of a fight\n"
    "  things                      what is carried, and the jobs under way\n"
    "  ark                         from \"step:ark\" to the first settlement\n"
    "  newgame ark|hagar FILE      as in the menu of the app: what is played is saved, and another game begins in that save file\n"
    "  tryout NAME                 the same with something to try, see try:NAME; mygame leads back\n"
    "  mygame [FILE]               on from the last save, or from that of another game\n"
    "  loop                        the job of the first settlement from start to end\n"
    "  story                       after that: the jobs up to the mayor of Wellspring\n"
    "  job NAME STATE              as if it had come to that: ACCEPTED, READYTOTURNIN or COMPLETED\n"
    "  town                        after that: the town, its shops, the crater and the doctor, to where this version ends\n"
    "  layer NAME                  put a layer on\n"
    "  miss NAME...                pass these triggers by: nobody who walks into them sets them off, until\n"
    "  notice                      all of them can be walked into again\n"
    "  show ENTITY                 as if the level showed it\n"
    "  trigger ENTITY              as if the level set it off\n"
    "  tear ENTITY PART            a deadly hit there that may tear it off: head, left_lower_arm, ... or all\n"
    "  hurt ENTITY AMOUNT          hurts somebody, nobody knows who did it\n"
    "  killed [SECONDS] [in STATE] what follows goes on until this program is killed, at some moment within that time. Needs --ends\n"
    "                              STATE: menu, race, dead, screen, film, drives, zipline, air, fight or leaving\n"
    "  monkey [SECONDS] [wild]     random thumbs on everything, the menu, saving and loading in between, as the app does it; then sees\n"
    "                              whether the player can still get on. wild: also beside anything in the level. Needs --save, a copy\n"
    "  commute                     by every way out of the level and back in, the same way: can he move each time?\n"
    "  play [TIMES [MS]]           at the cards, dice, knife or banjo that is open, with a thumb that is off by so much\n"
    "  fiddle N [back]             moves N things on the pages of the app's settings; back: and puts them back before the next step\n"
    "  copied                      the text that the app would copy here, but for what only a device knows; with --doings\n"
    "  goon [fresh]                on from the last save, as from the menu; fresh: with a new game and not the same once more\n"
    "  restart                     after a mission that failed: from where it was saved last\n"
    "  until TEXT [SECONDS]        do nothing until a line with it turns up in the log\n"
    "  state                       print health, ammunition, mission and bandits\n"
    "  posts                       whether all enemies of the level have a floor, room and a way to the player\n"
    "  about [DISTANCE [1]]        print what can be used, or everything\n"
    "  car                         print where the vehicle is\n"
        "  box ENTITY                  print the space it takes up\n"
        "  rests                       put the player into each thing that moves at times and see whether he gets out\n"
        "  blocks [DISTANCE]           print what is solid around the player, apart from the level itself\n"
    "  trail SECONDS               from then on print where he is that often; 0: no more\n"
    "  complaints                  what the level's script asked for and nobody could do\n"
    "  script NAME                 what a variable of the level's script is\n"
        "  followjob JOB|-             as in the list of jobs: which one the arrow leads to; - leaves it to the story\n"
        "  who | things                print who can be talked to, and what the player has\n"
    "  follow [SECONDS [FIGHT]]    walk where the arrow leads, as a person would\n"
    "  arrow [SECONDS]             the same all the way, with the vehicle where the arrow leads to it\n"
    "  errand [SECONDS]            all that is asked for here: fights, follows the arrow and takes or uses what it leads to\n"
    "  approach [SECONDS]          like arrow, but only until the end of it is near\n"
    "  arrive [SECONDS]            the last steps to where the arrow ends, and nothing else: says what the button does there\n"
    "  roadside [N [SEED [FAR]]]   print N places about the roads that one walks to from there\n"
    "  route                       print the way that the arrow follows\n"
    "  expect job NAME STATE | alive | dead | kills N | phase NAME | map NAME | item NAME N | driving yes|no |\n"
    "         way ENTITY|vehicle|no      where the arrow leads, within 5 m\n"
    "                              fail unless it is so\n";

// Out of the Ark, past the ambush and into the vehicle that takes the player to the first settlement; films are skipped.
const char* const kArk[] = {
    "wait", "40", "go", "-23230,13450,-330", "10", "use", "wait", "4", "resume", "touch", "triggers_trigger_ghost_ambush", "20", "wait", "3", "resume", "wait", "6", "go", "-21930,12080,-660", "25", "wait", "0.5", "use", "wait", "12", "state",
};
// The first job, as a player would go about it: listen, take what lies ready, drive there, fight, drive back.
const char* const kLoop[] = {
    "wait", "1", "expect", "way", "ai_settlers_wasteland1_dan_hagar_1", "wait", "1", "visit", "pcinteractions/hagar/dan", "20", "resume", "talk", "60", "answer", "no",
    "wait", "1", "talk", "60", "answer", "yes", "wait", "0.5", "expect", "job", "jobs/wasteland1/hagar/quell_bandit_threat", "ACCEPTED", "resume", "expect", "way", "dan_pistol_1",
    "take", "dan_pistol_1", "take", "dan_sixpack_1", "take", "dan_sixpack_2", "take", "dan_sixpack_3", "take", "prop_health_bandages_dan_2", "wait", "12",
    "expect", "item", "weapon/pistol", "1", "expect", "item", "inventory/keys/jetter", "1", "resume", "expect", "way", "vehicle_jetter_hagar", "state",
    "go", "vehicle_jetter_hagar", "20", "board", "expect", "driving", "yes", "expect", "way", "volume_showgui_leveltransition_ghost_hideout", "ride", "info_null_ghostreturn", "20", "resume", "drive", "info_null_ghostreturn", "90", "leave", "resume", "state",
    "walk", "volume_showgui_leveltransition_ghost_hideout", "60", "travel", "game/wasteland1/ghost_hideout", "resume", "state",
    "hideout",
    "expect", "job", "jobs/wasteland1/hagar/quell_bandit_threat", "READYTOTURNIN", "resume", "expect", "way", "volume_showgui_leveltransition_1", "state",
    "go", "-5900,40,130", "20", "go", "-5900,-240,5", "20", "go", "volume_showgui_leveltransition_1", "60", "travel", "game/wasteland1/wasteland1", "resume", "expect", "way", "vehicle", "state",
    "walk", "info_null_ghostreturn", "60", "board", "expect", "way", "ai_settlers_wasteland1_dan_hagar_1", "ride", "-13288,-6808,48", "15", "resume", "drive", "-13288,-6808,48", "150", "leave", "resume", "state",
    "visit", "pcinteractions/hagar/dan", "60", "talk", "20",
    "expect", "job", "jobs/wasteland1/hagar/quell_bandit_threat", "COMPLETED", "expect", "item", "playerarmor/arkarmor", "1", "resume", "state",
};
// The jobs of the main story after it, up to the mayor of Wellspring, just along the arrow.
const char* const kStory[] = {
    "talk", "60", "answer", "yes", "wait", "1", "talk", "30", "arrow", "200", "talk", "60", "wait", "26", "state", "arrow", "100", "talk", "60", "answer", "yes", "talk", "10", "state", "resume",
    "arrow", "300", "take", "prop_inventory_jobitems_juno_remains_1", "wait", "2", "state", "resume", "arrow", "300", "talk", "60", "state", "resume",
    "arrow", "200", "talk", "90", "state", "resume", "wait", "1", "arrow", "100", "talk", "60", "answer", "yes", "talk", "20", "state", "resume",
    "wait", "1", "state", "arrow", "300", "talk", "60", "answer", "yes", "talk", "30", "state", "resume", "wait", "1", "arrow", "300", "state",
    "arrow", "60", "travel", "game/wasteland1/dam_facility", "resume", "state",
    "arrow", "400", "state", "take", "prop_pickup_wasted_garage_wg_alternator_1", "wait", "1", "resume",
    "arrow", "500", "state", "take", "prop_inventory_jobitems_wg_distributor_1", "wait", "1", "resume",
    "arrow", "500", "state", "take", "prop_pickup_wasted_garage_wg_piston_1", "wait", "1", "resume",
    "expect", "job", "jobs/wasteland1/outrigger/retrieve_the_buggy_parts", "READYTOTURNIN", "arrow", "300", "move", "1", "0", "0.4",
    "travel", "game/wasteland1/wasteland1", "wait", "1", "state", "resume",
    "arrow", "300", "talk", "120", "state", "arrow", "20", "take", "prop_inventory_jobitems_towtruckradio_1", "wait", "1", "wait", "15", "state", "resume",
    "wait", "1", "arrow", "200", "talk", "90", "answer", "yes", "talk", "30", "state", "weapon", "weapon/pistol", "resume",
    "follow", "90", "board", "arrow", "400", "state", "take", "func_mover_4_c4_use_volume_bb", "wait", "25", "state", "expect", "job",
    "jobs/wasteland1/hagar/destroy_the_barricade", "READYTOTURNIN", "resume", "state",
    "arrow", "300", "talk", "90", "answer", "yes", "talk", "60", "state", "resume", "wait", "1", "arrow", "600", "state",
    "arrow", "200", "walk", "25720,-24750,1130", "20", "face", "ai_settlers_wellspring_guard1_1", "wait", "0.5", "talk", "60", "state", "wait", "25", "state",
    "wait", "1", "arrow", "30", "travel", "game/wasteland1/wellspring", "resume", "wait", "1", "state",
    // Out again and back: the gate has to open more than once.
    "travel", "game/wasteland1/wasteland1", "resume", "wait", "1", "state", "arrow", "30", "travel", "game/wasteland1/wellspring", "resume", "wait", "1",
    "arrow", "200", "state", "talk", "60", "state", "expect", "job", "jobs/wasteland1/hagar/dans_message", "COMPLETED", "resume", "state",
};
// On from the mayor: the town and its shops, the guns for the vehicle, the crater and the doctor over the chasm, up to where
// this version ends.
const char* const kTown[] = {
    "wait", "1", "arrow", "120", "talk", "60", "wait", "1", "answer", "yes", "talk", "20", "arrow", "120", "talk", "40", "answer", "no", "wait", "1", "answer", "yes",
    "wait", "1", "close", "talk", "20", "close", "state", "arrow", "120", "talk", "60", "answer", "yes", "talk", "60", "arrow", "120", "talk", "60", "close", "state",
    "resume",
    "arrow", "100", "talk", "60", "answer", "yes", "talk", "60", "state", "resume", "arrow", "100", "talk", "60", "state", "close", "resume",
    // The first race with Slim, against the clock, pays just what the guns cost.
    "arrow", "60", "talk", "60", "wait", "1", "press", "races/dusty8/forward/timetrial", "press", "do race", "wait", "0.5", "travel", "game/tracks/dusty8", "race", "1", "400",
    "wait", "5", "close", "wait", "1", "travel", "game/wasteland1/wellspring", "wait", "1", "state", "resume",
    "arrow", "100", "talk", "40", "press", "inventory/vehicleupgrades/class2/dunebuster/weapons_machine_guns", "press", "do buy", "close", "state", "resume", "arrow",
    "100", "talk", "90", "expect", "job", "jobs/wasteland1/wellspring/resupplyhagar", "READYTOTURNIN", "state", "resume",
    "arrow", "100", "state", "go", "volume_showgui_leveltransition_garage", "15", "travel", "game/wasteland1/wasteland1", "wait", "1", "state", "resume", "arrow", "600",
    "talk", "60", "take", "prop_weapon_crossbow_1", "wait", "3", "state", "resume",
    "arrow", "600", "state", "travel", "game/wasteland1/wellspring", "wait", "1", "resume",
    // The Sheriff has something to do as well; the crater is the Mayor's.
    "visit", "pcinteractions/wellspring/mayor_clayton_layer2", "200", "talk", "60", "answer", "yes", "talk", "60", "state",
    "resume",
    "arrow", "100", "go", "volume_showgui_leveltransition_garage", "15", "travel", "game/wasteland1/wasteland1", "wait", "1", "state", "resume", "arrow", "600", "state",
    "wait", "1", "try", "pull", "msf_func_mover_panel_1", "wait", "20", "take", "prop_pickup_jobitems_feltrite_sample_2", "wait", "1", "state",
    "arrow", "600", "state", "travel", "game/wasteland1/wellspring", "wait", "1", "state", "resume", "arrow", "100", "talk", "60", "answer", "yes", "talk", "60",
    "state", "resume",
    // The Dead City is next, and there are rounds in the bag for guns that are sold here.
    "try", "shops",
    "arrow", "100", "go", "volume_showgui_leveltransition_garage", "15", "travel", "game/wasteland1/wasteland1", "wait", "1", "state", "resume", "arrow", "900", "state",
    "resume", "pull", "func_mover_kvasir_intercomm_brush", "wait", "40", "state", "arrow", "100", "travel", "game/wasteland1/scientist", "wait", "1", "state", "resume",
    "go", "triggers_trigger_approached_kvasir", "40", "wait", "25", "pull", "func_mover_placeforfeltrite", "wait", "95", "talk", "60", "talk", "60", "answer", "yes",
    "talk", "60", "state", "resume",
    "expect", "job", "jobs/wasteland1/wellspring/upgradedefib", "ACCEPTED", "arrow", "30", "travel", "game/wasteland1/wasteland1", "wait", "1", "state", "resume",
    "arrow", "900", "state",
};
// The middle of the first one, by the order of the triggers.
const char* const kHideout[] = {
    "touch", "game_triggers_trigger_loot", "40", "touch", "game_triggers_trigger_6", "30", "crouch", "on", "run", "-4400,-600,20", "8", "run", "-4300,-620,20", "8", "crouch", "off",
    "run", "-4200,-647,60", "5", "move", "1", "0", "0.6", "touch", "game_triggers_trigger_53", "40",
};
const char* const kHideoutFights[] = {"58", "16", "9", "39", "save", "sneaktut", "41", "20", "24", "25", "26", "50", "28", "30", "29", "42"};
const char* const kHideoutEnd[] = {"go", "-970,525,1984", "60", "face", "prop_zipline_2", "wait", "0.2", "use", "wait", "12", "state", "touch", "game_triggers_trigger_38", "30", "wait", "3", "state"};

// Milliseconds that this thread has worked. A busy computer lets it wait, which is no hitch of the game.
double atWork() {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6;
}

// As a display shows a smaller picture.
Image stretched(const Image& from, uint32_t width, uint32_t height) {
    const auto mixed = [](float a, float b, float t) { return a + (b - a) * t; };
    Image to;
    to.width = width, to.height = height, to.rgba.resize(size_t(width) * height * 4);
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) {
            const float u = std::clamp((float(x) + 0.5f) * float(from.width) / float(width) - 0.5f, 0.0f, float(from.width - 1)), v = std::clamp((float(y) + 0.5f) * float(from.height) / float(height) - 0.5f, 0.0f, float(from.height - 1));
            const uint32_t x0 = uint32_t(u), y0 = uint32_t(v), x1 = std::min(x0 + 1, from.width - 1), y1 = std::min(y0 + 1, from.height - 1);
            const auto at = [&](uint32_t i, uint32_t k, size_t c) { return float(from.rgba[(size_t(k) * from.width + i) * 4 + c]); };
            for (size_t c = 0; c < 4; ++c)
                to.rgba[(size_t(y) * width + x) * 4 + c] = uint8_t(mixed(mixed(at(x0, y0, c), at(x1, y0, c), u - float(x0)), mixed(at(x0, y1, c), at(x1, y1, c), u - float(x0)), v - float(y0)) + 0.5f);
        }
    return to;
}

class Session {
public:
    std::string gameDir, level, out = ".", wav, table;
    std::FILE* told = nullptr;
    std::unique_ptr<Heard> heard;  // outlives the sound
    std::unique_ptr<Stages> stages;
    bool fresh = false;  // a level that `stages` has not heard of
    bool inFilm = false;
    std::string lastTold;
    uint32_t width = 960, height = 540;
    GameOptions options;
    float filmEvery = 0, echo = 1;
    bool phone = false;
    bool hideBehindWalls = true, checkWalls = false;
    RenderQuality quality;
    size_t memory = 0;  // see LoadOptions::memoryBudget

    // The campaign: the level is the one it is in.
    std::shared_ptr<Campaign> campaign;
    TryOutWatch tryWatch;  // of "try:NAME"
    bool tryOver = false;
    size_t saves = 0;
    double slowestSave = 0, slowestPack = 0;
    int deaths = 0, rises = 0;
    FallReport falls;
    std::set<std::string> shut;  // levels entered that no player can go to yet, see Campaign::openMaps
    bool files = false;  // --files: what has no page files cannot be entered, as in the app
    std::string defib;  // see getUp
    int thumbs = 0;     // steps of getUp
    bool lies = false;

    // The other one, for an end without warning.
    void saveSpare() {
        if (!spares || !campaign || !campaign->keeps() || game->leaving() || !(game->takeSpareWish() || wantsSpare())) return;
        const auto t = std::chrono::steady_clock::now();
        const std::vector<uint8_t> packed = campaign->pack(*game);
        spareTook.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
        if (std::string error; !campaign->writeSudden(packed, error)) std::printf("FAILED to save: %s\n", error.c_str()), ++broken;
#ifdef __linux__
        ends.wrote("sudden", *game, *campaign);
#endif
        unspared = 0;
    }
#ifdef __linux__
    SuddenEnds ends;
    PutAway putAway;
    bool wantsSpare() const { return ends.wantsSudden(*game); }
#else
    bool wantsSpare() const { return false; }
#endif
    bool spares = true;
    std::vector<double> spareTook;  // milliseconds
    bool save(std::string& error) {
        const auto since = [t = std::chrono::steady_clock::now()] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); };
        const std::vector<uint8_t> packed = campaign->pack(*game);
        const double pack = since();  // the app does the rest beside the game
        if (!campaign->write(packed, error)) return false;
#ifdef __linux__
        ends.wrote("last", *game, *campaign);
#endif
        slowestPack = std::max(slowestPack, pack), slowestSave = std::max(slowestSave, since());
        unsaved = unspared = 0;
        return ++saves, true;
    }
    const std::vector<Material>& materials() const { return scene.materials; }

    // What would be lost if the app went to the background now and was ended there, and if it broke off without a chance to save.
    struct Loss {
        size_t steps = 0, much = 0, more = 0, longest = 0;
        std::string where;
    };
    std::map<std::string, Loss> lost;
    bool losses = false;
    size_t unsaved = 0, unspared = 0;  // steps since the last save; since one of either kind
    void risk() {
        ++unsaved, ++unspared;
        if (credits) return;  // there is nothing left to lose
        const auto note = [&](const std::string& what, size_t n) {
            Loss& l = lost[what];
            ++l.steps, l.much += n > size_t(30 * kTicksPerSecond), l.more += n > size_t(60 * kTicksPerSecond);
            if (n > l.longest) l.longest = n, l.where = level + ", " + std::to_string(int(time())) + " s";
        };
        const char* why = game->whyNot();
        note(why ? std::string("not saved: ") + why : "saved", why ? unspared : 0);
        note("put away at any moment", why ? unspared : 0);
        if (why && level.find("/tracks/") != std::string::npos) note("  of that on a race track", unspared);
        note("broken off at any moment", unspared);
        note("  without the save for that", unsaved);
    }
    void printLosses() const {
        std::vector<double> took = spareTook;
        std::sort(took.begin(), took.end());
        if (!took.empty()) std::printf("LOSS %zu saves for a sudden end: %.1f ms to pack, one in a hundred more than %.1f, at most %.1f\n", took.size(), took[took.size() / 2], took[took.size() * 99 / 100], took.back());
        for (const auto& [what, l] : lost) std::printf("LOSS %-44s %8zu steps, %6zu of them more than 30 s, %6zu more than a minute, longest %4.0f s in %s\n", what.c_str(), l.steps, l.much, l.more, double(l.longest) / kTicksPerSecond, l.where.c_str());
    }

    // Goes on where the campaign is. `again`: in the same level as before.
    // Rounds, things to throw and bandages: what came in, from the level and from shops, and what was used.
    struct Flow {
        int first = 0, found = 0, bought = 0, used = 0, now = 0;
    };
    std::map<std::string, Flow> flows;
    std::string flowsOf;
    bool ledger = false, companyToo = false;
    Company company;
    std::optional<Shown> shown;
    std::optional<MadeUpPad> pad;
    const Screen* reached = nullptr;
    Deeds deeds;            // over all runs with the same file, or of this run
    std::string deedsFile;
    void account() {
        std::map<std::string, int> have;
        for (const auto& [item, n] : game->inventory().state().items)
            if ((isAmmo(item) && item.rfind("ammo/vehicle", 0) != 0) || isThrowable(item) || item == "inventory/health/bandages") have[item] += n;
        const HudState h = game->hud();
        for (const Inventory::Weapon& w : game->inventory().weapons())
            if (!w.ammo.empty()) have[w.ammo] += w.name == game->inventory().heldName() && !game->driving() ? h.clip : w.clip;
        const bool fresh = flowsOf.empty();
        if (fresh) flowsOf = campaign ? campaign->map() : level;
        for (auto& [item, f] : flows)
            if (!have.count(item)) have[item] = 0;
        for (const auto& [item, n] : have) {
            Flow& f = flows[item];
            if (fresh) f.first = f.now = n;
            const int more = n - f.now;
            (more < 0 ? f.used : game->screen() ? f.bought : f.found) += std::abs(more);
            f.now = n;
        }
    }
    void printLedger() {
        for (const auto& [item, f] : flows)
            if (f.found || f.bought || f.used || f.now) std::printf("  ledger %s %s: %d, found %d, bought %d, used %d, left %d\n", flowsOf.c_str(), item.c_str(), f.first, f.found, f.bought, f.used, f.now);
        if (!flowsOf.empty()) std::printf("  ledger %s money %d kills %d\n", flowsOf.c_str(), game->hud().money, game->hud().kills);
        flows.clear(), flowsOf.clear();
    }

    bool begin(std::string& error, bool again) {
        if (ledger && game && !again) printLedger();
        if (companyToo && game && !again) company.end();
        unsaved = 0;
        if (campaign) {
            const std::string missing = campaign->missingFor(campaign->map());
            if (pictures && !missing.empty()) return error = Campaign::missingText(campaign->map(), missing), false;
            level = campaign->level();
            options.story = &campaign->story();
            if (files) options.noWayTo = campaign->wayCheck(), options.notHere = campaign->fileCheck();
            if (!Campaign::finished(campaign->map())) {
                std::printf("NOT FOR PLAYERS: a player could not go here, %s is not open. Nothing that is done here is proven.\n", campaign->map().c_str());
                shut.insert(campaign->map());
            }
            options.deeds = campaign->keeps() ? &deeds : nullptr;  // as in the app, what is only tried does not count
        }
        nextFilm = filmEvery / 4;  // the clock starts again
        return again ? startGame(error) : open(error);
    }

    bool open(std::string& error) {
        return withMemory([&] { return load(error); }, error);
    }

    bool load(std::string& error) {
        // What depended on the last level goes before it does.
        bot.reset(), sound.reset(), game.reset(), pages.reset(), late.reset(), whole.reset();
        frame = DynamicFrame(), scene = Scene(), decoded.clear(), meter.clear();
        auto now = [] { return std::chrono::steady_clock::now(); };
#ifdef __GLIBC__
        malloc_trim(0);  // so that what comes is this level's
#endif
        mostMemory();
        const double left = mostMemory();
        double inGame = 0, inLevel = 0;
        const auto t0 = now();
        if (!loadGameAssets(gameDir, mapOfLevel(level), assets, error, campaign ? campaign->carWishes() : CarWishes(), campaign && campaign->opening(), campaign ? campaign->tripLayers() : std::set<std::string>{})) return false;
        const auto t1 = now();
        inGame = mostMemory();
        if (pictures) {
            LevelRegistry registry;
            LoadOptions load;
            load.collision = false;
            load.memoryBudget = memory;
            load.bends = haze;
            assets.addTo(load);
            const LevelRegistry::Entry* entry = nullptr;
            const std::vector<LevelRegistry::Entry> list = registry.list(gameDir);
            for (const LevelRegistry::Entry& e : list)
                if (e.info.id == level) entry = &e;
            if (!entry) return error = "no such level: " + level, false;
            if (!LevelRegistry::load(*entry, gameDir, load, scene, error)) return false;
            inLevel = mostMemory();
            assets.bind(scene);
            finalize(scene);
            if (!validate(scene, &error)) return false;
            for (const std::string& f : scene.missingFiles) std::printf("missing: %s\n", f.c_str());
            const SceneStats sizes = sceneStats(scene);
            if (log) std::printf("picture: geometry %.1f MB, textures %.1f MB, pages %.1f MB\n", double(sizes.geometryBytes) / 1048576, double(sizes.textureBytes) / 1048576, double(scene.virtualPoolBytes) / 1048576);
            pages = std::make_unique<SoftwarePages>(scene, 2);
            pageRoom.begin(poolBytes());
            DrawList draws;
            draws.build(scene);
            const auto w = now();
            walls.build(scene, draws);
            if (log) std::printf("walls: %zu triangles, %zu KB, %.0f ms\n", walls.triangles(), walls.bytes() >> 10, std::chrono::duration<double>(now() - w).count() * 1000);
        }
        assets.settle();
        const auto t2 = now();
        if (!startGame(error)) return false;
        fresh = true;
        std::printf("loaded: %s, game %.1f s, level %.1f s, start %.2f s; %zu models, %zu moving solids\n", level.c_str(), std::chrono::duration<double>(t1 - t0).count(),
                    std::chrono::duration<double>(t2 - t1).count(), std::chrono::duration<double>(now() - t2).count(), assets.models.size(), game->solids().movingCount());
        if (log) std::printf("  memory at most: %.0f MB before, %.0f for the game, %.0f for the level, %.0f after that\n", left, inGame, inLevel, mostMemory());
        if (log) std::printf("  %s\n  %s\n", assets.loadTimes.c_str(), scene.loadTimes.c_str());
        return true;
    }

    void forget() { bot.reset(), sound.reset(), game.reset(); }
    // What this program itself remembers of before.
    void anew() {
        pressed = 0, steps = asked = 0, listened_ = 0, trailed = 0, still = 0, lies = within = false;
        tried = putOut = turretOut = made = loaded = -1e9, quietSince = 0;
        if (deedsFile.empty()) deeds = Deeds();
        shutOnce.clear(), shutOut.clear(), shutMap.clear(), shutLast = 1e9, shutNow.clear(), shutIn = nullptr, shutBy.clear(), shutWhen = 0, shutFalls = 0;
        thumbs = 0, flows.clear(), flowsOf.clear(), cardNear.clear(), wandered.reset();
        led.clear(), left_.clear(), waitingFor.clear(), room = kNoEntity;
    }
    // The settings of the app, once one of them was given or changed; all that PlaySession::apply does with them.
    std::optional<app::Settings> settings;
    void apply() {
        if (!settings) return;
        options.damageToPlayer = settings->damageToPlayer(), options.aimAssist = settings->assistAngle(), options.skill = settings->difficulty, options.help = settings->help;
        if (!game) return;
        game->senses().setAmount(settings->senses), game->senses().setShaking(settings->shakes(false)), game->setCalm(settings->isCalm(calm)), game->setTears(settings->gore), game->setPlaces(settings->places);
        game->tune(options.damageToPlayer, options.aimAssist, options.skill, options.help);
        if (!sound) return;
        SoundSystem& s = sound->system();
        s.setGroupVolume(SoundGroup::Music, settings->music), s.setGroupVolume(SoundGroup::Voice, settings->voices), s.setEcho(settings->echo);
        for (const SoundGroup g : {SoundGroup::Effects, SoundGroup::Ambient, SoundGroup::Interface}) s.setGroupVolume(g, settings->effects);
    }
    // Goes through all pages of the settings in the app's menu and moves things there, as often as asked. Returns what was moved.
    std::string fiddle(uint32_t& chance, int times) {
        app::MenuFacts f;
        f.playing = f.mission = f.campaign = f.controller = true, f.displayRate = 120, f.languages = {"english", "german", "french"};
        const auto roll = [&chance](size_t n) { return chance = chance * 1664525u + 1013904223u, size_t(chance >> 8) % n; };
        std::string moved;
        while (times-- > 0) {
            app::Menu m;
            m.open(f, settings.value_or(app::Settings()), app::MenuPage(size_t(app::MenuPage::Controls) + roll(4)));
            const size_t row = roll(m.rows().size());
            const app::MenuRow& r = m.rows()[row];
            if (!r.change && !r.slide) {
                ++times;
                continue;
            }
            moved += (moved.empty() ? "" : ", ") + r.title;
            const app::MenuCommand c = r.slide && roll(2) ? m.slide(int(row), float(roll(101)) / 100) : roll(3) ? m.press(int(row)) : m.step(int(row), roll(2) ? 1 : -1);
            if (c.kind == app::MenuCommand::Kind::Settings) settings = app::Settings::parse(m.settings().text()), apply();  // as they are kept
        }
        return moved;
    }
    void addUp() {
        const auto text = [](uint64_t h, const std::string& s) { return hashBytes(s.data(), s.size(), hashBytes("|", 1, h)); };
        const auto number = [](uint64_t h, float v) { return hashBytes(&v, sizeof v, h); };
        uint64_t kept = 0, seen = 0;
        if (campaign) {
            game->store();
            // When somebody played is not how.
            auto& extras = campaign->story().extras();
            const auto entrances = extras.extract("entrances");
            // The screens in the level are only there with its pictures.
            std::map<std::string, std::vector<uint8_t>> shown;
            for (auto e = extras.lower_bound("part consoles "); e != extras.end() && e->first.compare(0, 14, "part consoles ") == 0;) shown.insert(extras.extract(e++));
            const std::vector<uint8_t> all = campaign->story().save(game->world(), 0);
            if (!entrances.empty()) extras.insert_or_assign(entrances.key(), entrances.mapped());
            extras.merge(shown);
            kept = hashBytes(all.data(), all.size());
            if (const char* to = std::getenv("RAGE_KEPT")) std::ofstream(std::string(to) + std::to_string(summed++), std::ios::binary).write(reinterpret_cast<const char*>(all.data()), std::streamsize(all.size()));
        } else {
            const std::vector<uint8_t> all = game->world().saveState();
            kept = hashBytes(all.data(), all.size());
        }
        game->draw(frame);
        for (const auto* list : {&frame.world, &frame.viewModel})
            for (const DynamicInstance& i : *list) seen = hashBytes(&i.mesh, sizeof i.mesh, hashBytes(&i.transform, sizeof i.transform, seen));
        if (!frame.joints.empty()) seen = hashBytes(frame.joints.data(), frame.joints.size() * sizeof frame.joints[0], seen);
        for (const Sprite& p : frame.sprites) seen = hashBytes(&p.position, sizeof p.position, seen);
        const HudState h = game->hud();
        for (const std::string* t : {&h.objective, &h.prompt, &h.weapon, &h.subtitle, &h.text}) seen = text(seen, *t);
        for (const float v : {h.health, float(h.clip), float(h.money), h.wayYaw, float(h.kills)}) seen = number(seen, v);
        const GameView v = game->picture();
        seen = hashBytes(&v.eye, sizeof v.eye, number(number(seen, v.yaw), v.pitch));
        // Not the samples themselves: a thread of its own reads the files, sooner or later by a step.
        uint64_t heard = 0;
        if (sound) {
            std::multiset<std::string> all;
            for (const auto& [name, where] : sound->system().loops()) all.insert(name);
            for (const std::string& name : all) heard = text(heard, name);
            heard = hashBytes(&room, sizeof room, heard);
        }
        std::printf("%8.2f  sums: kept %08x, seen %08x, heard %08x, pressed %08x\n", time(), unsigned(kept ^ kept >> 32), unsigned(seen ^ seen >> 32), unsigned(heard ^ heard >> 32), unsigned(pressed ^ pressed >> 32));
    }

    // What a picture is late by, or early: the same time and the same thumbs in other pieces.
    void inFrames(const GameInput& in) {
        constexpr float kTick = 1.0f / kTicksPerSecond;
        // A tap is over with the picture it came in, however long that is. Pressed again is only what was let go in between.
        constexpr bool GameInput::*kTaps[] = {&GameInput::jump, &GameInput::reload, &GameInput::heal, &GameInput::nextWeapon, &GameInput::previousWeapon, &GameInput::nextAmmo, &GameInput::throwItem,
                                              &GameInput::nextThrowable, &GameInput::nextScope, &GameInput::gadget, &GameInput::melee, &GameInput::accept, &GameInput::decline, &GameInput::recover};
        GameInput now = in;
        for (const auto tap : kTaps) now.*tap = in.*tap && !(tapped.*tap);
        tapped = in;
        const auto picture = [&](float ticks) {
            game->update(ticks * kTick, now);
            if (draws) game->draw(frame);
            now.yaw = now.pitch = 0;
            for (const auto tap : kTaps) now.*tap = false;
            now.weapon = -1, now.riseLeft = now.riseRight = 0;
        };
        const int pace = frames == "uneven" ? int(unevenly() % 5) : frames == "120" ? 0 : frames == "60" ? 1 : frames == "30" ? 2 : 3;
        if (pace == 4) picture(0.7f), picture(1.6f), picture(0.4f), picture(1.3f);
        else for (int k = 0; k < 8 >> pace; ++k) picture(0.5f * float(1 << pace));
    }

    // Each thing that is another one than a step ago, by name.
    void tellThings() {
        std::map<std::string, uint64_t> now;
        const auto put = [&](const std::string& name, const std::vector<uint8_t>& bytes) { now[name] = hashBytes(bytes.data(), bytes.size()); };
        if (campaign) {
            game->store();
            for (const auto& [name, bytes] : campaign->story().extras())
                if (name != "entrances" && name.compare(0, 14, "part consoles ") != 0) put(name, bytes);
        }
        for (const Entity& e : game->world().entities()) {
            if (!e.active) continue;
            StateIo io;
            Entity& own = const_cast<Entity&>(e);  // writing changes nothing
            io.io(own.hidden), io.io(own.removed), io.io(own.origin), io.io(own.axis.x), io.io(own.axis.y), io.io(own.axis.z);
            if (own.actor) io.io(own.actor->health), io.io(own.actor->dead), io.io(own.actor->inCombat);
            if (own.logic) own.logic->state(io);
            if (own.script) own.script->state(io);
            put("entity " + std::to_string(e.id) + " " + e.name + " (" + e.className + ")", io.bytes());
        }
        StateIo io;
        Vec3 feet = game->playerFeet();
        float yaw = game->yaw(), pitch = game->pitch();
        io.io(feet), io.io(yaw), io.io(pitch), io.io(pressed);
        put("where the player is, and what he presses", io.bytes());
        const std::vector<uint8_t> all = game->world().saveState();
        put("the rest of the level: random numbers, clocks, who comes next", all);
        for (const auto& [name, sum] : now)
            if (const auto was = things.find(name); was == things.end() || was->second != sum) std::printf("thing\t%zu\t%.2f\t%s\t%08x\n", steps, time(), name.c_str(), unsigned(sum ^ sum >> 32));
        for (const auto& [name, sum] : things)
            if (!now.count(name)) std::printf("thing\t%zu\t%.2f\t%s\tgone\n", steps, time(), name.c_str());
        things = std::move(now);
    }

    bool startGame(std::string& error) {
        bot.reset();
        // The app keeps its sound where the level stays.
        if (!asks) sound.reset();
        game.reset();
        game = std::make_unique<Game>(assets);
        options.trace = true;
        if (!game->start(options, error)) return false;
        game->setCalm(calm), apply();
        {
            // As in the app, whose first picture comes before the first step.
            DynamicFrame first;
            game->draw(first), game->hud(), game->picture();
        }
        if (asks) {
            if (!sound) sound = std::make_unique<GameSound>(assets);
            sound->begin(*game), askAll();
        }
        if (Race* race = first.empty() ? nullptr : Race::of(*game)) first == "again" ? race->restart(*game) : race->leave(*game), askAll();
        bot = std::make_unique<Bot>(*game);
        bot->thrifty = thrifty, bot->able = able, bot->knowsShields = knowsShields, bot->collects = collects, bot->savesEmps = emps;
        if (person) bot->beLike(has("clumsy") ? clumsyPlayer() : wary ? waryPlayer() : PhonePlayer(), options.seed + uint32_t(steps));
        bot->habits = {has("firstgun"), has("nosearch"), has("runs"), has("stands"), has("newcomer")};
        if (!sound && (sums || heard || !wav.empty() || !table.empty())) {
            sound = std::make_unique<GameSound>(assets);
            if (heard) heard->begin(*sound, assets.map);
            if (!table.empty()) sound->system().setReport(&fates[assets.map]);
            sound->system().setEcho(echo), sound->system().setSmallSpeaker(phone), apply(), sound->begin(*game), room = kNoEntity;
        }
        flush();
        return true;
    }

    // How near one could walk to each card of the level by now, whenever that is nearer than ever before.
    std::map<std::string, float> cardNear;
    void cardWays() {
        NavOptions o;
        o.maxDrop = 420, o.snapDistance = 110;
        o.obstacles = game->solids().obstacles(Mover::Player).data(), o.obstacleCount = game->solids().obstacles(Mover::Player).size();
        NavScratch scratch;
        NavPath way;
        for (const Entity& e : game->world().entities()) {
            if (!e.present() || e.fields.text("inventoryDecl").find("collectorcard") == std::string::npos) continue;
            const NavHit floor = assets.nav.nearest(e.origin, 200);
            const bool all = assets.nav.findPath(game->playerFeet(), e.origin, o, scratch, way) && way.complete;
            const float off = way.points.empty() ? 99999 : length(way.points.back().position - e.origin);
            if (const auto [was, first] = cardNear.try_emplace(assets.map + e.name, 1e9f); off < was->second - 20) {
                was->second = off;
                const Vec3 end = way.points.empty() ? Vec3() : way.points.back().position;
                std::printf("%8.2f  card %s: %s, up to %.0f from it at (%.0f %.0f %.0f), %.0f to walk; floor %.0f off\n", time(), e.name.c_str(), all ? "A WAY" : "no way", double(off), double(end.x), double(end.y), double(end.z), double(way.length()), floor ? double(floor.distance) : -1.0);
            }
        }
    }

    // All that the app asks for in a picture, whether there was a step before it or not, and what its menu asks for besides.
    void askAll() {
        game->update(0, {});
        if (sound) sound->update(1.0f / 240, *game);
        game->draw(frame);
        if (Screen* s = game->screen()) s->page({874, 402});
        game->hud(), game->picture(), game->choices(), game->rising(), game->calm(), game->failed(), game->finished();
        for (const Game::Thing& t : game->things()) game->usable(t.item);
        app::MenuFacts menu;
        app::tellOfGame(menu, *game), app::readMarks(*game), app::quickChoices(*game);
        std::vector<Game::Hum> hums = game->hums();
        for (Game::Car* c : game->otherCars()) c->vehicle.middle();
        game->tune(options.damageToPlayer, options.aimAssist, options.skill, options.help);
        if (campaign && game->canLeave()) campaign->pack(*game);
        ++asked;
    }

    // The most memory that was in use since this was last asked for, in MB; 0 where that is not known.
    static double mostMemory() {
        size_t most = 0;
#ifdef __linux__
        if (std::FILE* f = std::fopen("/proc/self/status", "r")) {
            char line[256];
            while (std::fgets(line, sizeof line, f)) std::sscanf(line, "VmHWM: %zu", &most);
            std::fclose(f);
        }
        if (std::FILE* f = std::fopen("/proc/self/clear_refs", "w")) std::fputs("5", f), std::fclose(f);
#endif
        return double(most) / 1024;
    }

    // What is in use, and how many there are of what could pile up.
    void printMemory(const std::string& name) {
        size_t used = 0, whole = 0;
#ifdef __GLIBC__
        malloc_trim(0);
        const struct mallinfo2 m = mallinfo2();
        used = m.uordblks + m.hblkhd;
        if (std::FILE* f = std::fopen("/proc/self/statm", "r")) {
            size_t pages = 0, resident = 0;
            if (std::fscanf(f, "%zu %zu", &pages, &resident) == 2) whole = resident * 4096;
            std::fclose(f);
        }
#endif
        const double most = mostMemory();
        size_t open = 0;
#ifdef __linux__
        std::error_code none;
        for (std::filesystem::directory_iterator i("/proc/self/fd", none), end; !none && i != end; i.increment(none)) ++open;
#endif
        size_t there = 0;
        for (const Entity& e : game->world().entities()) there += e.active;
        std::printf("  memory %s: %.1f MB in use, %.1f MB resident, %.1f at most, %zu files, %zu entities (%zu active), %zu bandits, %zu moving solids", name.c_str(), double(used) / 1048576,
                    double(whole) / 1048576, most, open, game->world().entities().size(), there, game->bandits().size(), game->solids().movingCount());
        if (sound) std::printf(", %d sounds", sound->system().stats().active), std::printf(", %.1f MB of recordings", double(sound->system().library().bytesLoaded()) / 1048576);
        if (campaign) std::printf(", save %zu", campaign->pack(*game).size());
        const size_t n = steps - toldSteps;
        std::printf(", %.3f ms a step since the last time, %.0f s in the level\n", n ? (total - toldTotal) / double(n) : 0, time());
        toldSteps = steps, toldTotal = total;
    }
    size_t toldSteps = 0;  // by printMemory
    double toldTotal = 0;

    // One picture of the app, with all that is asked for in it. 0 seconds: behind the menu, where nothing goes on.
    void appPicture(float dt, const GameInput& in) {
        const auto t = std::chrono::steady_clock::now();
        const double worked = atWork();
        if (dt > 0) game->update(dt, in);
        const double ms = atWork() - worked, all = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        total += ms, ++steps, worst = std::max(worst, ms);
        if (ms > slow) std::printf("%8.2f  took %.1f ms, %.1f of them at work\n", time(), all, ms);
        if (dt > 0 && sound) {
            sound->update(dt, *game);
            float left[4800], right[4800];
            sound->mixer().render(left, right, std::min(4800, int(dt * 48000)));
        }
        game->draw(frame);
        if (Screen* s = game->screen(); s && dt > 0) s->page({874, 402});
        game->picture(), game->hud();
        if (seen += dt; dt > 0) morePages();
        if (std::string error; campaign && campaign->keeps() && dt > 0 && !game->leaving() && game->takeSaveWish() && !save(error)) std::printf("FAILED to save: %s\n", error.c_str()), ++broken;
        if (dt > 0) saveSpare();
        flush();
#ifdef __linux__
        ends.step(*game, double(dt), level);
#endif
    }
    double slow = 1e9;  // milliseconds; longer steps of appPicture are said
    bool paced = false;
    std::chrono::steady_clock::time_point stepAt{};
    std::vector<float> stepTimes;  // of a paced run
    int broken = 0;

    // Where the player fell, what was left, and who was near.
    void fell() {
        const Vec3 at = game->playerFeet();
        int near = 0;
        for (const auto& b : game->bandits()) {
            const Entity* e = b->dead() || !b->fighting() ? nullptr : game->world().get(b->entity());
            near += e && length(e->origin - at) < 1500;
        }
        std::string left;
        for (const Inventory::Weapon& w : game->inventory().weapons())
            if (const int n = w.clip + (w.ammo.empty() ? 0 : game->inventory().count(w.ammo)); n > 0) left += ", " + w.name + " " + std::to_string(n);
        std::printf("%8.2f  fell at (%.0f %.0f %.0f), %d fighting near; left: %d bandages%s\n", time(), double(at.x), double(at.y), double(at.z), near, game->inventory().bandages(), left.c_str());
    }

    // As fast as somebody with quick thumbs, or slowly, every fourth time the wrong way and without waiting for the light.
    void getUp(GameInput& in) {
        const HudState::Rise r = game->hud().rise;
        if (!r.on || defib == "not") return void(thumbs = 0);
        const bool bad = defib == "badly";
        // Steps are longer for him while all is slow: about 21 make a second.
        const int each = bad ? 22 : 10;
        if (r.arrows) {
            thumbs = std::max(0, thumbs) + 1;
            const bool wrong = bad && thumbs / each % 4 == 0;
            if (thumbs % each == 0) in.riseLeft = wrong ? uint8_t(r.left % 4 + 1) : r.left;
            if (thumbs % each == each / 2) in.riseRight = wrong ? uint8_t(r.right % 4 + 1) : r.right;
        } else if (r.aiming) {
            thumbs = std::min(0, thumbs) - 1;
            in.riseHold = bad ? thumbs == -25 : thumbs % 2 == 0 && std::fabs(r.light - r.mark) < 0.08f;
        } else {
            thumbs = 0;
        }
    }

    int still = 0;  // steps since its clock last went on
    bool credits = false;
    double trail = 0, trailed = 0;  // seconds between two lines that say where he is; 0: none
    void restSound() {
        if (sound) sound->system().library().rest();
    }
    // Only what does not end by itself, so that it can be compared with who has loaded.
    void hears() {
        std::map<std::string, int> all;
        if (sound)
            for (const auto& [name, where] : sound->system().loops(true)) ++all[name];
        for (const auto& [name, n] : all) std::printf("hears %s x%d\n", name.c_str(), n);
        std::printf("hears %zu sounds that go on and on\n", all.size());
    }
    void listen() {
        if (!sound) return;
        SoundSystem& system = sound->system();
        const SoundListener ear = system.listener();
        std::map<std::string, int> places;
        std::set<std::string> silent;
        std::vector<float> left(800), right(800);
        for (const auto& [name, at] : system.loops()) {
            ++places[name];
            std::map<std::string, SoundSystem::Fate> here;
            system.setReport(&here);
            system.setListener(at, 0, 0);
            // The recordings are read on the side.
            for (int i = 0; i < 400 && here[name].seconds < 0.5; ++i) {
                system.update(1.0f / kTicksPerSecond);
                sound->mixer().render(left.data(), right.data(), 800);
                if (here[name].seconds == 0) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            const SoundSystem::Fate& f = here[name];
            std::printf("listen: %s at %.0f %.0f %.0f: %.0f dB%s\n", name.c_str(), double(at.x), double(at.y), double(at.z), double(f.loudest), f.broken ? ", cannot be read" : f.seconds == 0 ? f.crowded > 0 ? ", others are louder" : ", not heard" : "");
            if (f.seconds == 0) silent.insert(name);
        }
        std::printf("listen: %zu sounds go on and on; of these not heard: %zu\n", places.size(), silent.size());
        system.setListener(ear);
        system.setReport(table.empty() ? nullptr : &fates[assets.map]);
    }

    // --doings: what the report about something that went wrong would tell of the last half minute.
    bool doingsToo = false;
    std::vector<std::string> did;
    app::Doings doings;
    const void* doingsOf = nullptr;

    // --falls-behind: once for each thing of a level that shuts near him he falls soon after, until he is back at some earlier
    // place. Whatever that is, he must get on from there.
    bool fallsBehind = false;
    float shutsWithin = 1500;   // see --shuts-within
    double shutsAfter = 3;      // see --shuts-after
    std::set<std::string> shutsOnly;  // see --shuts-of
    std::string shutSaves;      // see --keep-shuts
    size_t shutSaved = 0;
    void keepShut(const char* when) {
        if (shutSaves.empty() || !campaign) return;
        const std::string name = shutSaves + "/" + assets.map.substr(assets.map.rfind('/') + 1) + "_" + std::to_string(++shutSaved) + "_" + shutBy + "_" + when + ".save";
        if (std::string error; !writeSaveFile(name, campaign->pack(*game), error)) std::printf("FAILED to keep a save: %s\n", error.c_str()), ++broken;
    }
    double robbed = 0;  // seconds, see --robbed
    std::map<std::string, std::set<std::string>> shutOnce;  // by level
    std::set<std::string> shutOut;                          // levels that he was sent out of because he fell
    std::string shutMap;
    double shutLast = 1e9;  // seconds since he fell there
    std::set<EntityId> shutNow;
    const void* shutIn = nullptr;
    std::string shutBy;
    double shutWhen = 0;
    int shutFalls = 0;
    Vec3 fellThere;
    void fallBehind() {
        std::set<EntityId> now;
        World& w = game->world();
        shutLast += 30.0 / kTicksPerSecond;
        const auto shuts = [&](EntityId id, Vec3 at) {
            now.insert(id);
            const Entity* const e = w.get(id);
            if (!e || shutIn != &w || shutNow.count(id) || shutOut.count(assets.map) || length(at - game->playerFeet()) > shutsWithin || shutOnce[assets.map].count(e->name)) return;
            if (!shutsOnly.empty() && !shutsOnly.count(e->name)) return;
            // What shuts while he falls for another is told, not taken for tried.
            if (!shutBy.empty()) return void(std::printf("%8.2f  %s shut as well, he falls for %s\n", time(), e->name.c_str(), shutBy.c_str()));
            shutOnce[assets.map].insert(e->name);
            shutBy = e->name, shutWhen = time() + shutsAfter, shutFalls = 0;
        };
        for (const Aabb& b : game->solids().obstacles(Mover::Player))
            if (const EntityId id = game->solids().ownerOf(b); id != kNoEntity) shuts(id, (b.min + b.max) * 0.5f);
        for (const Entity& e : w.entities())
            if (const auto* const d = e.present() ? dynamic_cast<const DoorLogic*>(e.logic.get()) : nullptr; d && d->state() == DoorLogic::State::Closed) shuts(e.id, e.origin);
        // What appears, as the door of the Ark does behind him, may be neither.
        for (const Entity& e : w.entities())
            if (e.present() && !e.actor && !now.count(e.id) && e.className != "idMover" && game->solids().boxOf(e.id).valid()) shuts(e.id, e.origin);
        // A fall in a show loses it: once is enough there, or it would never be won.
        if (shutIn && shutIn != &w && shutFalls > 0 && shutLast < 15) shutOut.insert(shutMap);
        if (shutIn != &w) shutBy.clear(), shutFalls = 0;
        shutNow = std::move(now), shutIn = &w, shutMap = assets.map;
        if (shutBy.empty() || time() < shutWhen || !game->playerAlive() || game->driving() || game->phase() != Game::Phase::Playing) return;
        const Vec3 feet = game->playerFeet();
        if (shutFalls > 0 && (length(feet - fellThere) > 60 || shutFalls > 4)) {
            std::printf("%8.2f  %s shut: fell at %.0f %.0f %.0f, back at %.0f %.0f %.0f\n", time(), shutBy.c_str(), double(fellThere.x), double(fellThere.y), double(fellThere.z), double(feet.x), double(feet.y), double(feet.z));
            keepShut("back");
            return shutBy.clear();
        }
        if (shutFalls == 0) keepShut("there");
        ++shutFalls, fellThere = feet, shutLast = 0;
        game->world().damage(w.player(), 1e6f, kNoEntity);
    }

    // Seconds of this level, whatever --clock says.
    double time() const { return double(game->ticks() - uint64_t(options.clock) * kTicksPerSecond) / kTicksPerSecond; }

    int own(const std::string& item) const { return std::max(campaign->story().count(item), game->inventory().count(item)); }
    // How many stand around there whom a blast would reach.
    int around(Vec3 at, float within, EntityId but = kNoEntity) const {
        int n = 0;
        for (const auto& b : game->bandits()) {
            const Entity* e = game->world().get(b->entity());
            n += e && e->present() && !b->dead() && b->quarry() && b->entity() != but && length(b->feet() - at) < within && game->solids().sees(b->chest(), at + Vec3{0, 0, 40});
        }
        return n;
    }
    // The one with most of the others about him, among those in view.
    const Bandit* crowd(int least, float nearest, float furthest, bool leads) const {
        const Bandit* best = nullptr;
        for (const auto& b : game->bandits()) {
            const Entity* e = game->world().get(b->entity());
            if (!e || !e->present() || b->dead() || !b->quarry()) continue;
            const float d = length(b->feet() - game->playerFeet());
            if (d < nearest || d > furthest || std::fabs(b->feet().z - game->playerFeet().z) > (leads ? 600 : 110) || !game->solids().sees(game->playerEye(), b->chest())) continue;
            if (leads && (!b->canBeControlled(*game) || std::count(led.begin(), led.end(), b->entity()))) continue;
            if (const int n = around(b->feet(), leads ? 600 : 260, b->entity()); n >= least) best = b.get(), least = n + 1;
        }
        return best;
    }
    // A bomb car into the midst of them.
    bool sends() {
        const char* car = nullptr;
        for (const char* kind : {"vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"})
            if (own(kind) > 0) car = kind;
        const Bandit* aim = car && !carDone() ? crowd(2, 150, 1300, false) : nullptr;
        if (!aim) return false;
        if (!game->useItem(car)) return std::printf("%8.2f  no place for a bomb car\n", time()), false;
        std::printf("%8.2f  sends a bomb car among %d\n", time(), around(aim->feet(), 200));
        const double end = time() + 14;
        for (int n = 0; n < 20; ++n) step({});
        Vec3 stood = game->view().eye;
        double since = time();
        while (game->hud().remote && time() < end && game->playerAlive()) {
            const GameView v = game->view();
            const Vec3 at = v.eye + forwardFromAngles(v.yaw, 0) * 60;
            if (around(at, 170) >= 3) break;
            const Bandit* to = nullptr;
            float best = 1e9f;
            for (const auto& b : game->bandits())
                if (!b->dead() && b->quarry() && length(b->feet() - at) < 2000)
                    if (const float d = length(b->feet() - at) - 300.0f * float(around(b->feet(), 200, b->entity())); d < best) to = b.get(), best = d;
            if (!to) break;
            const Vec3 d = to->feet() - at;
            const float a = std::remainder(std::atan2(d.y, d.x) - v.yaw, 2 * kPi);
            GameInput in;
            in.throttle = std::fabs(a) > 1 ? 0.4f : 1, in.right = clampf(-2.5f * a, -1, 1);
            if (length(v.eye - stood) > 30) stood = v.eye, since = time();
            if (time() - since > 1) in.throttle = -1, in.right = -in.right;
            if (time() - since > 1.8) since = time();
            step(in);
        }
        const GameView v = game->view();
        std::printf("%8.2f  it goes off among %d\n", time(), around(v.eye + forwardFromAngles(v.yaw, 0) * 60, 200));
        GameInput off;
        off.fire = true;
        for (int n = 0; n < 40; ++n) step(n < 6 ? off : GameInput());
        return true;
    }
    // One of them, led among the others.
    bool leads() {
        constexpr const char* kBolt = "ammo/crossbow/controller";
        const Bandit* aim = !ledDone() && own(kBolt) > 0 && own("weapon/crossbow") > 0 ? crowd(3, 100, 1100, true) : nullptr;
        if (!aim) return false;
        const EntityId who = aim->entity();
        if (!game->choose("weapon/crossbow", kBolt)) return false;
        std::printf("%8.2f  a bolt for one of %d\n", time(), around(aim->feet(), 500));
        for (const double end = time() + 6; time() < end && game->playerAlive() && game->hud().prompt != "Blow him up";) {
            const Bandit* b = game->banditAt(who);
            if (!b || b->dead()) return true;
            GameInput in = bot->look(b->chest());
            in.fire = std::fabs(in.yaw) + std::fabs(in.pitch) < 0.01f && steps % 20 < 10 && game->solids().sees(game->playerEye(), b->chest());
            step(in);
        }
        if (game->hud().prompt == "Blow him up") led.push_back(who);
        // The longer it takes, the fewer have to be near.
        for (const double begun = time(); time() < begun + 25 && game->playerAlive() && game->hud().prompt == "Blow him up";) {
            const Bandit* b = game->banditAt(who);
            if (!b || b->dead()) break;
            const double took = time() - begun;
            GameInput in;
            if (const int near = around(b->feet(), 200, who); near >= (took < 9 ? 3 : took < 13 ? 2 : 0)) {
                in.fire = steps % 10 < 5;
                if (steps % 10 == 0) std::printf("%8.2f  he goes off among %d\n", time(), near);
            }
            const Bandit* to = nullptr;
            float best = 1e9f;
            for (const auto& o : game->bandits())
                if (!o->dead() && o->quarry() && o->entity() != who)
                    if (const float d = length(o->feet() - b->feet()) - 300.0f * float(around(o->feet(), 200, o->entity())); d < best) to = o.get(), best = d;
            if (to) {
                const Vec3 d = to->feet() - b->feet();
                in.yaw = clampf(std::remainder(std::atan2(d.y, d.x) - game->yaw(), 2 * kPi), -0.1f, 0.1f), in.forward = 1;
            }
            step(in);
        }
        return true;
    }
    // Rockets, or else the rifle, at somebody who comes down on a jet pack, before he has landed.
    bool downs() {
        if (!game->deeds() || game->deeds()->count("RAGE_STAT_JETPACKER_SHOT") > 0) return false;
        // The highest one, for he takes the longest. Those with shields are only followed, with the gun up for the next one.
        const auto next = [&] {
            const Bandit* aim = nullptr;
            float best = -1e9f;
            for (const auto& b : game->bandits())
                if (const Vec3 d = b->feet() - game->playerFeet(); !b->dead() && b->packed() && b->quarry() && length(d) < 4000 && d.z - (b->behindShield() ? 1e5f : 0) > best && game->solids().sees(game->playerEye(), b->chest())) aim = b.get(), best = d.z - (b->behindShield() ? 1e5f : 0);
            return aim;
        };
        const Bandit* aim = next();
        // With the gun ready before the first one comes, as whoever has seen it once does.
        if (!aim) return std::any_of(game->bandits().begin(), game->bandits().end(), [&](const auto& b) { return b->packed() && !b->dead(); }) && game->choose("weapon/rifle", "") && false;
        const Vec3 gap = aim->feet() - game->playerFeet();
        bool rocket = length(gap) > 600 && own("weapon/regimerocketlauncher") > 0 && game->choose("weapon/regimerocketlauncher", "") && game->hud().clip + game->hud().reserve > 0;
        const bool rifle = !rocket && own("weapon/rifle") > 0 && game->choose("weapon/rifle", "");
        std::printf("%8.2f  one on a jet pack, %.0f away and %.0f up: %s\n", time(), double(length(gap)), double(gap.z), rifle ? "rifle" : rocket ? "rocket launcher" : "what is in hand");
        EntityId who = kNoEntity;
        Vec3 was, falls{0, 0, -900};
        double launched = 0;
        for (const double end = time() + 12; time() < end && game->playerAlive();) {
            const Bandit* const b = next();
            if (!b) break;
            // One rocket leaves him little; there is no time for a second one, but for the rifle.
            if (rocket && launched && time() - launched > 0.15) rocket = false, game->choose("weapon/rifle", "");
            if (b->entity() != who) who = b->entity(), was = b->feet();
            if (const Vec3 v = (b->feet() - was) * float(kTicksPerSecond); length(v) > 1) falls = v;
            was = b->feet();
            // Where he is by the time that it gets there, and not below the floor.
            Vec3 at = b->chest();
            TraceHit floor;
            const float up = at.z - was.z, low = game->solids().trace(at, at - Vec3{0, 0, 3000}, kShotContents, floor) ? floor.position.z + up : at.z - 3000;
            if (rocket) at = at + falls * (length(at - game->playerEye()) / 1800), at.z = std::max(at.z, low);
            // The turn follows him at a distance: it is led by as much, and the shot goes off once the sights are on him.
            const float led = falls.z * 0.08f;
            GameInput in = bot->look(at + Vec3{0, 0, led});
            in.aim = !rocket;
            in.fire = !b->behindShield() && std::fabs(in.yaw) + std::fabs(in.pitch - led / length(at - game->playerEye())) < (rocket ? 0.015f : 3 / length(at - game->playerEye())) && steps % 12 < 6;
            const int clip = game->hud().clip;
            step(in);
            if (rocket && in.fire && game->hud().clip < clip) launched = time();
        }
        return true;
    }
    // A bolt for somebody who has not noticed him.
    bool atStand = false;  // the rifle is what he has been given for this
    bool stalks() {
        if (atStand) return false;
        if (!game->deeds() || game->deeds()->count("RAGE_STAT_STEALTH_KILLS_CROSSBOW") >= 10 || own("weapon/crossbow") <= 0 || own("ammo/crossbow/steeltip") <= 0) return false;
        const Bandit* aim = nullptr;
        float best = 1500;
        Vec3 head;
        for (const auto& b : game->bandits())
            if (!b->dead() && b->quarry() && !b->fighting() && bot->headOf(*b, head))
                if (const float d = length(b->feet() - game->playerFeet()); d < best) aim = b.get(), best = d;
        if (!aim || !game->choose("weapon/crossbow", "ammo/crossbow/steeltip")) return false;
        const EntityId who = aim->entity();
        std::printf("%8.2f  stalks somebody %.0f away\n", time(), double(best));
        for (const double end = time() + 7; time() < end && game->playerAlive();) {
            Bandit* b = game->banditAt(who);
            if (!b || b->dead() || b->fighting() || !bot->headOf(*b, head)) break;
            GameInput in = bot->look(head);
            in.crouch = true, in.aim = true;
            in.fire = std::fabs(in.yaw) + std::fabs(in.pitch) < 0.006f && steps % 20 < 10;
            step(in);
        }
        return true;
    }
    // Wingsticks at the heads of whoever comes near, until that has been done often enough.
    bool sticks() {
        const char* stick = nullptr;
        for (const char* kind : {"throwable/wingstick", "throwable/wingstick_multitarget"})
            if (own(kind) > 0) stick = kind;
        if (!stick || !game->deeds() || game->deeds()->count("RAGE_STAT_HEADSHOT_KILLS_WINGSTICK") >= 10) return false;
        const Bandit* aim = nullptr;
        float best = 900;
        for (const auto& b : game->bandits())
            if (Vec3 head; !b->dead() && b->quarry() && length(b->feet() - game->playerFeet()) > 120 && bot->headOf(*b, head))
                if (const float d = length(b->feet() - game->playerFeet()); d < best) aim = b.get(), best = d;
        if (!aim || !game->selectThrowable(stick)) return false;
        const EntityId who = aim->entity();
        const int had = own(stick);
        for (const double end = time() + 1.2; time() < end && game->playerAlive() && own(stick) == had;) {
            Bandit* b = game->banditAt(who);
            Vec3 head;
            if (!b || b->dead() || !bot->headOf(*b, head)) return true;
            GameInput in = bot->look(b->head());  // the middle of it, as that is what a wingstick then flies to
            in.throwItem = std::fabs(in.yaw) + std::fabs(in.pitch) < 0.03f && steps % 12 < 6;
            step(in);
        }
        if (own(stick) < had) std::printf("%8.2f  throws a wingstick from %.0f\n", time(), double(best));
        for (int n = 0; n < 25; ++n) step({});
        return true;
    }
    bool carDone() const { return !leaves && game->deeds() && game->deeds()->count("RAGE_STAT_BOMBCAR_SINGLE_MAX_KILLS") >= 3; }
    bool ledDone() const { return game->deeds() && game->deeds()->count("RAGE_STAT_MIND_CONTROLLED_SINGLE_MAX_KILLS") >= 3; }

    // At the workbench that he carries along.
    bool makes(const char* item, const char* plan) {
        game->openWorkbench();
        Screen* const bench = game->screen();
        if (!bench) return false;
        const int had = own(item);
        for (const char* id : {"make", plan, "do make"}) bench->page({874, 402}), pressOn(*bench, id);
        step({});  // what was made is counted a moment later
        bench->page({874, 402}), pressOn(*bench, "close");
        if (own(item) <= had) return false;
        std::printf("%8.2f  makes %s\n", time(), item);
        return true;
    }

    // What stops a turret and what the Authority wears, once he has the plan for it and nobody is near.
    bool emps = false;
    void makesEmps() {
        constexpr const char *kEmp = "throwable/grenade/emp", *kPlan = "inventory/recipes/emp_grenade";
        if (!campaign || !game->playerAlive() || game->driving() || game->screen() || game->phase() != Game::Phase::Playing || own(kPlan) < 1 || own(kEmp) > 0 || bot->nearest(true)) return;
        if (makes(kEmp, kPlan)) std::printf("%8.2f  makes EMP grenades\n", time());
    }
    // Puts out a sentry bot or turret where somebody fights him, and makes the next out of the parts in the bag once it is
    // quiet. Two of what a lock grinder needs are kept.
    void puts() {
        if (!campaign || !game->playerAlive() || game->driving() || game->screen() || game->hud().remote || game->phase() != Game::Phase::Playing) return;
        constexpr std::array<std::pair<const char*, const char*>, 4> kKinds = {{{"deployable/sentrybotupgrade", "inventory/recipes/sentrybot_upgrade"}, {"deployable/turretfull", "inventory/recipes/turretfull"}, {"deployable/sentrybot", "inventory/recipes/sentrybot"}, {"deployable/turret", "inventory/recipes/turret"}}};
        if (downs()) return;
        if (const Bandit* const by = bot->nearest(true)) {
            quietSince = time();
            // Not while one that he put out shoots at the same ones.
            const bool alone = std::fabs(time() - putOut) > 12;
            if (std::fabs(time() - tried) > 1.5 && (tried = time(), (alone && (sends() || leads())) || stalks() || sticks())) return;
            if (time() - putOut < (leaves ? 5 : 15) || length(by->feet() - game->playerFeet()) > 900) return;
            for (const auto& [item, plan] : kKinds)
                if (own(item) > 0 && game->useItem(item)) return void((putOut = time(), turretOut = item[11] == 't' ? putOut : -1e9, std::printf("%8.2f  puts out %s\n", time(), item)));
            return;
        }
        // Launcher and rifle are loaded before the next ones come down on jet packs.
        if (game->deeds() && game->deeds()->count("RAGE_STAT_JETPACKER_SHOT") < 1 && own("weapon/rifle") > 0 && std::fabs(time() - loaded) > 20) {
            loaded = time();
            const std::string before = game->inventory().heldName();
            for (const std::string gun : {"weapon/regimerocketlauncher", "weapon/rifle"}) {
                const auto& all = game->inventory().weapons();
                if (std::none_of(all.begin(), all.end(), [&](const auto& w) { return w.name == gun && w.clip < 3; }) || bot->nearest(true) || !game->choose(gun, "")) continue;
                for (int n = 0; n < 60; ++n) step({});
                GameInput in;
                in.reload = true;
                step(in);
                for (int n = 0; n < 200 && !bot->nearest(true); ++n) step({});
                std::printf("%8.2f  %s holds %d\n", time(), gun.c_str(), game->hud().clip);
                game->choose(before, "");
            }
        }
        if (time() - quietSince < 4 || time() - made < 20) return;
        made = time();
        if (!carDone() && own("inventory/recipes/rcbomb") > 0 && own("vehicle/rcbombcontroller") < 1 && own("inventory/ingredients/rc_carkit") > 0 && makes("vehicle/rcbombcontroller", "inventory/recipes/rcbomb")) return;
        if (!ledDone() && own("inventory/recipes/mindsnare_bolt") > 0 && own("ammo/crossbow/controller") < 2 && own("inventory/ingredients/ghost_toxin") > 0 && own("ammo/crossbow/steeltip") >= 12 && makes("ammo/crossbow/controller", "inventory/recipes/mindsnare_bolt")) return;
        for (const auto& [item, plan] : kKinds) {
            if (own(plan) <= 0 || own(item) >= 2) continue;
            if (own("inventory/ingredients/electricalwirekit") <= 2 || own("inventory/ingredients/hardwarepacket") <= 1) continue;
            if (makes(item, plan)) return;
        }
    }

    std::function<void()> eachStep;
    std::set<std::string> habits;  // see --habit
    bool sprays = false, begins = false;  // the latter: he fell, and has no save but that of the way in
    bool has(const char* habit) const { return habits.count(habit) != 0; }
    void habitual(GameInput& in) {
        if (habits.empty()) return;
        const HudState h = game->hud();
        bot->mustFight = !h.way || game->wayMan() || !h.foe.empty();
        if (has("nothrow")) in.throwItem = in.gadget = false;
        if (has("nobandage")) in.heal = false;
        if (has("nofists")) in.melee = false;
        if (!has("empties") || game->driving() || h.film) return;
        if (h.clip <= 0) sprays = false;
        else sprays |= in.fire || bot->nearest(true);
        if (!sprays || in.weapon >= 0 || in.nextAmmo || h.reloading) return;
        in.fire = game->gun().def().automatic || steps % 12 < 6, in.reload = false;
    }

    void pressOn(Screen& screen, const std::string& id) {
        if (!pad) return screen.press(id);
        if (pressByKeys(screen, id)) return;
        std::printf("%8.2f  NOT WITH A CONTROLLER: %s\n", time(), id.c_str());
        screen.press(id);
    }

    void step(GameInput in) {
        if (eachStep) eachStep();
        if (losses && campaign) risk();
        getUp(in);
        if (emps && !within && steps % 60 == 0) within = true, makesEmps(), within = false;
        if (gadgets && !within && steps % 15 == 0) within = true, puts(), within = false;
        bot->lookAround();
        if (trail > 0 && std::fabs(time() - trailed) >= trail) {
            const Vec3 p = game->playerFeet();
            trailed = time(), std::printf("%8.2f  at (%.0f %.0f %.0f)", trailed, double(p.x), double(p.y), double(p.z));
            if (game->hud().way && game->driving()) std::printf(", arrow %.0f, warns %zu", double(game->hud().wayYaw + game->view().yaw) * 180 / double(kPi), game->guide().warnings());
            std::printf("\n");
        }
        if (gun && game->driving()) in.fire = true;
        // Leaves them to the turret as long as nobody gets close.
        if ((leaves && std::fabs(time() - putOut) < 40 && !game->driving()) || (std::fabs(time() - turretOut) < 20 && game->deeds() && game->deeds()->count("RAGE_STAT_TURRET_SINGLE_MAX_KILLS") < 5)) {
            const Bandit* const by = bot->nearest(true);
            if (by && length(by->feet() - game->playerFeet()) > 160) in.fire = in.throwItem = false;
        }
        in.sprint |= sprint, in.crouch |= crouch, in.aim |= aim;
        habitual(in);
        if (!watch && game->phase() == Game::Phase::Cinematic && steps % 8 == 0) in.use |= game->hud().prompt == "Skip";
        const auto t = std::chrono::steady_clock::now();
        const double worked = atWork();
        const bool alive = game->playerAlive();
        const double before = time();
        if (oneThumb) in = thumb.step(in, game->driving(), game->climbing(), 1.0f / kTicksPerSecond);
        if (pad) {
            in = pad->step(in, *game, 1.0f / kTicksPerSecond);
            if (Screen* const open = game->screen(); open != reached) {
                reached = open;
                if (open)
                    for (const std::string& id : outOfReach(*open, {874, 402})) std::printf("%8.2f  NOT WITH A CONTROLLER: %s\n", time(), id.c_str());
            }
        }
        falls.before(*game);
        if (sums) {
            for (const float v : {in.forward, in.right, in.yaw, in.pitch, in.throttle}) pressed = hashBytes(&v, sizeof v, pressed);
            for (const bool b : {in.fire, in.aim, in.jump, in.use, in.reload, in.heal, in.sprint, in.crouch, in.throwItem, in.melee}) pressed = hashBytes(&b, sizeof b, pressed);
        }
        if (paced) {
            stepAt = std::max(stepAt + std::chrono::microseconds(1000000 / kTicksPerSecond), std::chrono::steady_clock::now() - std::chrono::milliseconds(4));
            std::this_thread::sleep_until(stepAt);
        }
        const auto stepped = std::chrono::steady_clock::now();
        const bool onScreen = game->screen();
        const uint64_t linksBefore = game->wayWork();
        if (frames.empty()) game->step(in);
        else inFrames(in);
        const uint64_t links = game->wayWork() > linksBefore ? game->wayWork() - linksBefore : 0;
        mostLinks = std::max(mostLinks, links);
        if (linksAllowed && links > linksAllowed) ++tooMany, std::printf("%8.2f  HITCH: %zu links of the paths in one step\n", time(), size_t(links));
        if (heard && (in.use || in.accept || in.decline || (onScreen && !game->screen()))) heard->pressed();
        if (paced) stepTimes.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - stepped).count());
        if (doingsToo) {
            if (doingsOf != game.get()) doings.reset(), doingsOf = game.get();
            for (const std::string& d : doings.look(game->hud(), in, game->playerFeet(), 1.0f / kTicksPerSecond)) std::printf("%8.2f  doing: %s\n", time(), d.c_str()), did.push_back(d);
        }
        // A command that waits for a clock that stands still, before an open screen or on the way out, would wait forever.
        still = time() > before ? 0 : still + 1;
        credits |= dynamic_cast<CreditsScreen*>(game->screen()) != nullptr;  // they are gone once they have been read
        if (still > 60000 && ledger) printLedger();
        if (still > 60000 && companyToo) company.end();
        if (still > 60000 && credits && watcher) watcher->report();
        if (still > 60000 && credits && gait) gait->report();
        if (still > 60000 && credits && losses) printLosses();
        if (still > 60000 && credits) std::printf("the end of the game: the names of who made it\n"), std::fflush(stdout), std::exit(0);
        if (still > 60000) std::printf("FAILED: the game stands still\n"), std::fflush(stdout), std::exit(3);
        if (wandered && double(steps - *wandered) / kTicksPerSecond > wanderedLimit) state(), std::printf("DOES NOT GET ON\n"), std::fflush(stdout), std::exit(5);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        total += ms, ++steps, worst = std::max(worst, ms);
        if (log && ms > 12) std::printf("%8.2f  took %.1f ms, %.1f of them at work, %zu links\n", time(), ms, atWork() - worked, size_t(links));
        flush();
        if (log) falls.after(*game);
        if (watcher) watcher->step(*game);
        if (gait) gait->step(*game);
        if (shown) shown->step(*game, campaign ? campaign->map() : level, pad.has_value());
        if (asks && steps % 7 == 0) askAll();
        if (collects > 0 && log && steps % 150 == 0) cardWays();
        if (ledger && steps % 6 == 0) account();
        if (companyToo) company.step(*game, in, campaign ? campaign->map() : level);
        if (companyToo && bot) company.rounds(*game, bot->armed(), [&] { Vec3 at; return bot->rounds({}, at); });
        if (alive && !game->playerAlive()) fell(), lies = true;
        if (fallsBehind && steps % 30 == 0) fallBehind();
        if (robbed > 0 && steps % size_t(robbed * kTicksPerSecond) == 0 && game->playerAlive() && !game->driving() && !game->screen()) game->emptyBag();
        if (lies && (game->playerAlive() || !game->rising())) begins |= !game->playerAlive() && has("doors"), (game->playerAlive() ? rises : deaths) += 1, lies = false;
        std::string error;
        if (campaign && !campaign->keeps() && tryWatch.step(*game) && !tryOver) tryOver = true, std::printf("%8.2f  what was tried is over\n", time());
        if (campaign && game->takeSaveWish() && !has("doors") && !save(error)) std::printf("FAILED to save: %s\n", error.c_str());
        if (!has("doors")) saveSpare();
#ifdef __linux__
        ends.step(*game, 1.0 / kTicksPerSecond, level);
        if (!putAway.folder.empty()) {
            putAway.look(*game, level);
            if (std::string why; campaign && putAway.step(*game, 1.0 / kTicksPerSecond)) {
                if (!save(why)) std::printf("FAILED to save: %s\n", why.c_str()), ++broken;
                putAway.end(*game, *campaign);
            }
        }
#endif
        if (sound) {
            sound->update(1.0f / kTicksPerSecond, *game);
            if (log && sound->room() != room) {
                const Entity* e = game->world().get(room = sound->room());
                std::printf("%8.2f  room %s\n", time(), e ? (e->name + " " + e->def).c_str() : "none");
            }
            sound->system().library().waitForLoads();  // it runs faster than a player's game: they would come late
            float left[800], right[800];
            sound->mixer().render(left, right, 800);
            if (heard) heard->step(*sound, *game, 1.0 / kTicksPerSecond);
            if ((heard || !table.empty()) && ++listened_ % 60 == 0) leftOver();
            for (int k = 0; k < 800 && !wav.empty(); ++k) samples.push_back(left[k]), samples.push_back(right[k]);
        } else {
            const std::vector<SoundCue> cues = game->takeSounds();
            if (told) tell(cues);
        }
        if (draws) game->draw(frame);
        if (sums && (steps % size_t(frames.empty() ? kTicksPerSecond : kTicksPerSecond / kThought) == 0 || time() >= sumsFrom)) addUp();
        if (steps >= thingsFrom && steps <= thingsTo) tellThings();
        if (steps >= endAt) std::printf("ended after %zu steps\n", steps), std::fflush(stdout), std::_Exit(0);
        if (flashes) measureFlashes();
        if (stages) {
            if (std::exchange(fresh, false)) stages->begin(assets.map);
            for (const Stages::Shot& s : stages->step(*game, 1.0 / kTicksPerSecond)) shot(s.name, s.from ? &*s.from : nullptr);
            // No command runs out of time while a film goes on.
            if (watch && !inFilm) {
                inFilm = true;
                for (int i = 0; i < 600 * kTicksPerSecond && game->phase() == Game::Phase::Cinematic; ++i) {
                    GameInput press;  // some wait for that
                    const std::string prompt = i % kTicksPerSecond == 0 ? game->hud().prompt : "";
                    press.use = !prompt.empty() && prompt != "Skip";
                    step(press);
                }
                inFilm = false;
            }
        }
        if (jumps > 0 && steps % jumps == 0) measureJumps();
        if (latePages > 0 && steps % 2 == 0) measureLate();
        if (filmEvery > 0 && time() >= nextFilm) {
            char name[32];
            std::snprintf(name, sizeof name, "film_%04d", filmed++);
            nextFilm = time() + filmEvery;
            shot(name);
        }
    }

    // What was said, and what was shown of it. The speaker's name goes in the same line of the picture.
    void tell(const std::vector<SoundCue>& cues) {
        for (const SoundCue& c : cues)
            if (!c.sound.empty() && (c.kind == SoundCue::Kind::Speech || c.kind == SoundCue::Kind::Voice || c.kind == SoundCue::Kind::Announce || c.sound.find("vo/") != std::string::npos))
                std::fprintf(told, "%.2f\tSAID\t%s\t%s\n", time(), c.kind == SoundCue::Kind::Speech ? "speech" : c.kind == SoundCue::Kind::Voice ? "voice" : "sound", c.sound.c_str());
        const HudState h = game->hud();
        if (h.subtitle == lastTold) return;
        lastTold = h.subtitle;
        std::fprintf(told, "%.2f\tSHOWN\t%s\t%s\n", time(), h.speaker.c_str(), h.subtitle.c_str()), std::fflush(told);
    }

    // Second by second. How fast the player looks around stands with it: turning past bright things is his own doing.
    void measureFlashes() {
        if (steps % 2) return;
        const GameView v = game->picture();
        RenderStats r;
        const double now = time(), whole = std::floor(now);
        const bool moved = length(v.eye - lastView.eye) > 1 || std::fabs(v.yaw - lastView.yaw) + std::fabs(v.pitch - lastView.pitch) > 0.002f || v.fovY != lastView.fovY;
        game->draw(frame);
        Image before;
        // The gun is before the eye wherever that is.
        lastFrame.viewModel.clear(), frame.viewModel.clear();
        if (moved && flashSecond >= 0) before = paint(v, lastFrame, lastTime, 192, 88, r);
        const Image shown = paint(v, frame, now, 192, 88, r);
        const FlashMeter::Now& m = meter.add(shown, now, before.rgba.empty() ? nullptr : &before);
        // The same without what moves by itself: somebody pale before a dark wall is no light that flashes.
        if (flashSecond >= 0) {
            const auto effect = [&](const DynamicInstance& i) { return i.jointCount == 0 && scene.meshes[i.mesh].name.rfind("effect", 0) == 0; };
            std::vector<DynamicInstance> world;
            for (const DynamicInstance& i : frame.world)
                if (!effect(i)) world.push_back(i);
            for (const DynamicInstance& i : lastFrame.world)
                if (effect(i)) world.push_back(i);
            lastFrame.world = std::move(world), lastFrame.joints = frame.joints, lastFrame.wounds = frame.wounds;
            before = paint(v, lastFrame, lastTime, 192, 88, r);
            const FlashMeter::Now& l = lightMeter.add(shown, now, &before);
            lightNow = std::max({lightNow, l.flashes, l.red});
        }
        lastFrame = frame, lastTime = now;
        turned = std::max(turned, std::fabs(std::remainder(v.yaw - lastView.yaw, 2 * kPi)) + std::fabs(v.pitch - lastView.pitch)), lastView = v;
        if (whole != flashSecond) {
            const float most = std::max(flashNow.flashes, flashNow.red);
            lightSeconds += lightNow > 3, lightMost = std::max(lightMost, lightNow);
            flashSeconds += most > 3, faintSeconds += flashNow.faint > 3;
            if (std::max(most, flashNow.faint) > 3) std::printf("%8.0f  FLASHES %.1f, of light alone %.1f, red %.1f, faint ones %.1f in a second, light %.2f to %.2f, looks around at %.0f degrees a second\n", flashSecond, double(flashNow.flashes), double(lightNow), double(flashNow.red), double(flashNow.faint), double(lightLow), double(lightHigh), double(turned) * 30 * 180 / double(kPi));
            flashMost = std::max(flashMost, most), faintMost = std::max(faintMost, flashNow.faint);
            flashSecond = whole, flashNow = {}, lightNow = 0, lightLow = lightHigh = m.light, turned = 0;
        }
        flashNow.flashes = std::max(flashNow.flashes, m.flashes), flashNow.red = std::max(flashNow.red, m.red), flashNow.faint = std::max(flashNow.faint, m.faint);
        lightLow = std::min(lightLow, m.light), lightHigh = std::max(lightHigh, m.light);
    }
    std::map<uint32_t, std::shared_ptr<const void>> decoded;
    FlashMeter meter, lightMeter;
    float lightNow = 0, lightMost = 0;
    int lightSeconds = 0;
    FlashMeter::Now flashNow;
    GameView lastView;
    DynamicFrame lastFrame;
    double lastTime = 0;
    double flashSecond = -1;
    float turned = 0, lightLow = 0, lightHigh = 0, flashMost = 0, faintMost = 0;
    int flashSeconds = 0, faintSeconds = 0;
    bool flashes = false, calm = false, haze = false, focus = false;
    float brightness = 1;
    int warm = 0;  // see --warm

    Image paint(const GameView& v, const DynamicFrame& frame, double time, uint32_t w, uint32_t h, RenderStats& r) {
        RenderParams p;
        p.width = w, p.height = h;
        p.threads = 2;
        p.eye = v.eye;
        p.view = viewMatrix(v);
        p.fovY = v.fovY;
        p.nearPlane = 0.05f * assets.unitsPerMeter;
        p.time = time;
        p.dynamic = &frame;
        p.quality = quality, p.quality.calm = calm, p.quality.brightness = brightness, p.quality.focus = focus;
        p.decoded = &decoded, p.chosenFrom = chosenFrom;
        if (hideBehindWalls) p.walls = &walls, walls.wake();
        const PageStreamer::View view = streamingView(p);
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(w) / float(h), p.nearPlane) * p.view, p.eye);
        pages->update(view, streamedMeshes(frame, draws, p.eye));
        Image image = renderSoftware(scene, p, &r, pages.get());
        const float fade = game->hud().fade;
        for (size_t i = 0; i < image.rgba.size() && fade > 0; ++i)
            if (i % 4 != 3) image.rgba[i] = uint8_t(float(image.rgba[i]) * (1 - fade));
        return image;
    }

    // What the app does when the system wants memory back: fewer pages. All that the view needs has to come again, as far as
    // there is room. Says what is wrong.
    std::string lessPages() {
        if (!pages) return {};
        PageStreamer& p = pages->streamer();
        const size_t now = poolBytes(), to = pageRoom.cut(seen, now), before = p.stats().loaded;
        if (!to || !p.shrink(to, steps % 2 == 0)) return {};
        return pagesMoved("less", now, to, before) ? "" : "pages do not come back after a memory warning";
    }
    // And more of them again after a while, as if there was plenty.
    void morePages() {
        if (!pages) return;
        PageStreamer& p = pages->streamer();
        const size_t now = poolBytes(), before = p.stats().loaded, to = pageRoom.more(seen, now, size_t(1) << 32);
        if (!to || !p.grow(p.grown(to))) return;
        if (!pagesMoved("more", now, to, before) || poolBytes() <= now || poolBytes() > to) std::printf("FAILED to have more pages\n"), ++broken;
    }
    size_t poolBytes() const {
        size_t sum = 0;
        for (const PagePool& pool : pages->streamer().pools()) sum += pool.bytes();
        return sum;
    }
    bool pagesMoved(const char* what, size_t from, size_t to, size_t before) {
        shot(what);
        const PageStreamer::Stats s = pages->streamer().stats();
        std::printf("%8.2f  pages from %zu to %zu MB: %zu loaded before, %zu now, %zu waiting, sharpness %.2f\n", time(), from >> 20, to >> 20, before, s.loaded, s.waiting, double(s.sharpness));
        return s.loaded > 0 && s.waiting == 0;
    }

    // The level as it is now, for MadeOut.
    Image look(const GameView& v, ViewMode mode) {
        game->draw(frame);
        frame.viewModel.clear();
        RenderParams p;
        p.width = MadeOut::kWide, p.height = MadeOut::kHigh, p.threads = 2, p.mode = mode;
        p.eye = v.eye, p.view = viewMatrix(v), p.fovY = v.fovY, p.nearPlane = 0.05f * assets.unitsPerMeter, p.time = time(), p.dynamic = &frame;
        p.quality = quality, p.quality.calm = calm, p.quality.brightness = brightness;
        if (mode == ViewMode::Shaded) {
            DynamicDraws draws;
            draws.build(scene);
            draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(p.width) / float(p.height), p.nearPlane) * p.view, p.eye);
            const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
            for (int i = 0; i < 4; ++i) pages->update(streamingView(p), moving);
        }
        return renderSoftware(scene, p, nullptr, pages.get());
    }

    // What is seen blurred because its pages have not come yet. As in the app 30 times a second a few pages are taken and a small
    // picture tells what is seen, only that here the readers have as much time as they want: `latePages` is all that holds them up.
    void measureLate() {
        constexpr float kHigh = 1080;  // of the picture that the small one stands for
        const GameView v = game->picture();
        if (game->hud().fade >= 1) return;
        game->draw(frame), frame.viewModel.clear(), frame.sprites.clear();
        RenderParams p;
        p.width = 160, p.height = 76, p.threads = 2, p.supersample = 1;
        p.eye = v.eye, p.view = viewMatrix(v), p.fovY = v.fovY, p.nearPlane = 0.05f * assets.unitsPerMeter, p.time = time(), p.dynamic = &frame, p.quality = quality;
        PageStreamer::View view = streamingView(p);
        view.pixelsPerRadian *= kHigh / float(p.height);
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(p.width) / float(p.height), p.nearPlane) * p.view, p.eye);
        const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
        if (!late) {
            late = std::make_unique<SoftwarePages>(scene, 2), whole = std::make_unique<SoftwarePages>(scene, 2);
            late->compareWith(whole.get(), kHigh / float(p.height));
            late->streamer().setView(view, moving);
            while (late->streamer().stats().loaded < 1536 && late->streamer().wait()) late->update(view, moving, 64);  // kFirstPages of the app
        }
        late->update(view, moving, size_t(latePages)), whole->update(view, moving);
        renderSoftware(scene, p, nullptr, late.get());
        const SoftwarePages::Late l = late->late();
        std::vector<PageStreamer::Seen> seenNow;
        if (steps % 12 == 0) late->addFeedback(&seenNow), whole->streamer().addFeedback(seenNow);  // kFeedbackEvery of the app
        if (log) { const auto st = late->streamer().stats(); std::printf("%8.2f  LATE seen %zu waiting %zu missing %zu loaded %zu wanted %zu cap %zu read %zu plan %.0f some %.2f much %.2f sharp %.2f\n", time(), seenNow.size(), st.waiting, st.missing, st.loaded, st.wanted, st.capacity, st.read, double(st.planMs), double(l.some) / double(l.pixels), double(l.much) / double(l.pixels), double(st.sharpness)); }
        if (!l.pixels) return;
        const double some = double(l.some) / double(l.pixels), much = double(l.much) / double(l.pixels);
        const auto say = [&](const char* what, const auto& s) { std::printf("%8.2f  %s %.2f s, at worst %.0f %% of the picture, %.1f %% on average and %.1f %% by two levels or more\n", time(), what, double(s.count) / 30, s.worst * 100, s.some * 100 / double(s.count), s.much * 100 / double(s.count)); };
        for (auto* s : {&lateNow, &lateAll}) {
            if (s == &lateNow && some < 0.02) {
                if (s->count > 5) say("late pages for", *s), std::printf("          until %.0f,%.0f,%.0f yaw %.0f, %zu waiting\n", double(v.eye.x), double(v.eye.y), double(v.eye.z), double(v.yaw * 180 / kPi), late->streamer().stats().waiting);
                *s = {};
                continue;
            }
            s->worst = std::max(s->worst, some), s->some += some, s->much += much, ++s->count;
        }
        if (steps % 600 == 0) say("late pages in all of", lateAll);
    }

    // The same moment drawn twice: with the shapes for the distance chosen from here, and from where the eye was the last
    // time. What differs is what jumps on the way, and nothing else.
    void measureJumps() {
        const GameView v = game->picture();
        const Vec3 was = lastChosen;
        lastChosen = v.eye;
        const float way = length(v.eye - was);
        if (way < 0.01f || way > 1500 || game->hud().fade > 0) return;
        game->draw(frame), frame.viewModel.clear(), frame.sprites.clear();
        RenderStats r;
        const bool walls = hideBehindWalls;
        hideBehindWalls = false;
        const Image now = paint(v, frame, time(), 640, 360, r);
        chosenFrom = &was;
        const Image before = paint(v, frame, time(), 640, 360, r);
        chosenFrom = nullptr, hideBehindWalls = walls;
        constexpr uint32_t kCell = 16;
        size_t all = 0, most = 0;
        uint32_t x = 0, y = 0;
        for (uint32_t cy = 0; cy + kCell <= 360; cy += kCell)
            for (uint32_t cx = 0; cx < 640; cx += kCell) {
                size_t n = 0;
                for (uint32_t j = cy; j < cy + kCell; ++j)
                    for (uint32_t i = cx; i < cx + kCell; ++i) {
                        const uint8_t *a = now.pixel(i, j), *b = before.pixel(i, j);
                        n += std::abs(a[0] * 54 + a[1] * 183 + a[2] * 19 - b[0] * 54 - b[1] * 183 - b[2] * 19) >= 24 * 256;
                    }
                all += n;
                if (n > most) most = n, x = cx + kCell / 2, y = cy + kCell / 2;
            }
        if (!all) return;
        const float share = float(all) / (640 * 360) * 100;
        std::printf("%8.2f  jump %.3f %% of the picture, most at %u,%u %.0f %%, on %.0f units of way, from %.0f,%.0f,%.0f yaw %.1f, before %.0f,%.0f,%.0f\n", time(), double(share), x, y, double(most) / (kCell * kCell) * 100, double(way),
                    double(v.eye.x), double(v.eye.y), double(v.eye.z), double(v.yaw * 180 / kPi), double(was.x), double(was.y), double(was.z));
        if (most < kCell * kCell / 4 && share < 0.2f) return;
        char name[48];
        std::snprintf(name, sizeof name, "jump_%06.0f_", time() * 100);
        writePng(out + "/" + name + "a.png", before), writePng(out + "/" + name + "b.png", now);
    }
    int jumps = 0;
    int latePages = 0;  // taken with each picture, 30 a second
    std::unique_ptr<SoftwarePages> late, whole;  // of measureLate(): as the app has them, and with all that there is room for
    struct { double since = -1, worst = 0, some = 0, much = 0; size_t count = 0; } lateNow, lateAll;
    Vec3 lastChosen;
    const Vec3* chosenFrom = nullptr;

    void flicker(const std::string& name, double seconds) {
        GameView v = game->picture();
        RenderStats r;
        const auto tell = [&](const FlickerMeter& meter, const char* how, int least, const Image& last) {
            const std::vector<FlickerMeter::Spot> spots = meter.spots(least);
            std::printf("%8.2f  flicker %s %s: %.3f %% of the picture, %zu places of 16 pixels;", time(), name.c_str(), how, double(meter.share(least) * 100), spots.size());
            for (size_t i = 0; i < spots.size() && i < 5; ++i) std::printf(" %u,%u %.0f %% %.0f times", spots[i].x, spots[i].y, double(spots[i].share * 100), double(spots[i].often));
            std::printf("\n");
            if (meter.share(least) > 0) writePng(out + "/" + name + "_" + how + ".png", meter.map(last));
        };
        Image last;
        const auto see = [&](FlickerMeter& meter, const GameView& from) { meter.add(last = paint(from, frame, time(), width, height, r)); };
        const auto stage = [&] { game->draw(frame), frame.viewModel.clear(); };
        FlickerMeter still, near;
        stage();
        for (int i = 0; i < 6; ++i) paint(v, frame, time(), width, height, r);  // until its pages are there
        for (const double end = time() + seconds; time() < end;) step({}), stage(), see(still, v);
        tell(still, "time", std::max(4, int(seconds)), last);
        writePng(out + "/" + name + "_seen.png", last);
        const Vec3 at = v.eye;
        for (int i = 0; i < 24; ++i) {
            const Vec3 to = at + Vec3{0.01f * float(i % 3 - 1), 0.01f * float(i % 5 - 2), 0.01f * float(i % 7 - 3)};
            for (Sprite& s : frame.sprites)
                if (s.onLens) s.position += to - v.eye;
            v.eye = to;
            see(near, v);
        }
        tell(near, "depth", 4, last);
    }

    void shot(const std::string& name) { shot(name, nullptr); }
    void shot(const std::string& name, const GameView* from) {
        if (!pictures) return;
        const GameView v = from ? *from : game->picture();
        game->draw(frame);
        if (from) frame.viewModel.clear();
        RenderParams p;
        const float scale = ResolutionScaler::kSteps[warm < 1 || warm > 5 ? 0 : warm - 1];
        p.width = std::max(16u, uint32_t(std::lround(float(width) * scale))), p.height = std::max(16u, uint32_t(std::lround(float(height) * scale)));
        p.threads = 2;
        p.eye = v.eye;
        p.view = viewMatrix(v);
        p.fovY = v.fovY;
        p.nearPlane = 0.05f * assets.unitsPerMeter;
        p.time = time();  // of what flickers and flows
        p.dynamic = &frame;
        const PageStreamer::View view = streamingView(p);
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(width) / float(height), p.nearPlane) * p.view, p.eye);
        const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
        for (int i = 0; i < 4; ++i) pages->update(view, moving);
        // The same as the app's updateResolution: ResolutionScaler::effectShare() goes with the size.
        p.quality = quality.with(warm > 2 && warm < 6 ? 1 - 0.2f * float(warm - 2) : 1).spared(warm > 0, warm > 2), p.quality.calm = calm, p.quality.brightness = brightness, p.quality.focus = focus && warm == 0;
        RenderStats r;
        if (hideBehindWalls) p.walls = &walls, walls.wake();
        Image image = renderSoftware(scene, p, &r, pages.get());
        if (checkWalls) {
            p.walls = nullptr;
            RenderStats all;
            const Image whole = renderSoftware(scene, p, &all, pages.get());
            size_t differ = 0;
            for (size_t i = 0; i < whole.rgba.size(); i += 4) differ += !std::equal(&whole.rgba[i], &whole.rgba[i] + 4, &image.rgba[i]);
            std::printf("%8.2f  %s behind walls: draws %zu to %zu, triangles %zu to %zu, %zu pixels differ; %.2f ms\n", time(), name.c_str(), all.drawCalls, r.drawCalls, all.trianglesSubmitted, r.trianglesSubmitted, differ, r.wallsMs);
            if (differ) writePng(out + "/" + name + "_whole.png", whole);
        }
        if (log) std::printf("%8.2f  %s: %zu draws, %zu triangles, %zu sprites, shaded %.2f pictures full and %.2f blended, from %.0f,%.0f,%.0f yaw %.1f pitch %.1f\n", time(), name.c_str(), r.drawCalls, r.trianglesSubmitted, r.sprites, double(r.covered), double(r.blended), double(game->playerFeet().x), double(game->playerFeet().y), double(game->playerFeet().z), double(game->yaw() * 180 / kPi), double(game->pitch() * 180 / kPi));
        const float fade = game->hud().fade;
        if (fade > 0)
            for (size_t i = 0; i < image.rgba.size(); ++i)
                if (i % 4 != 3) image.rgba[i] = uint8_t(float(image.rgba[i]) * (1 - fade));
        if (image.width != width || image.height != height) image = stretched(image, width, height);
        const std::string path = out + "/" + name + ".png";
        if (!writePng(path, image)) std::printf("could not write %s\n", path.c_str());
    }

    void state() {
        const HudState h = game->hud();
        const Vec3 p = game->playerFeet();
        std::printf("%8.2f  state %s health %.0f ammo %d/%d kills %d at (%.0f %.0f %.0f) yaw %.0f objective \"%s\"%s\n", time(), phaseName(game->phase()), double(h.health),
                    h.clip, h.reserve, h.kills, double(p.x), double(p.y), double(p.z), double(game->yaw() * 180 / kPi), h.objective.c_str(), h.prompt.empty() ? "" : (" prompt " + h.prompt).c_str());
        if (!h.hintTouch.empty()) std::printf("          hint \"%s\" %s / %s\n", h.hintTitle.c_str(), h.hintTouch.c_str(), h.hintPad.c_str());
        if (h.way) {
            const WayGuide& g = game->guide();
            std::printf("          the way: %.0f m, turn %.0f degrees%s; %.0f m %s\n", double(h.wayMeters), double(h.wayYaw * 180 / kPi), h.wayName.empty() ? "" : (", " + h.wayName).c_str(),
                        double(g.length() / 39.37f), g.known() ? "by road or floor" : "with a straight part");
        }
        std::printf("          %s%s%s, %d of %s, money %d\n", h.weapon.c_str(), h.ammo.empty() ? "" : " with ", h.ammo.c_str(), h.throwables, h.throwable.empty() ? "nothing to throw" : h.throwable.c_str(), h.money);
        // What there is to shoot with all in all, and what only fits a gun that is not there.
        std::string rounds;
        int idle = 0;
        for (const auto& [item, n] : game->inventory().state().items)
            if (isAmmo(item) && item.rfind("ammo/vehicle", 0) != 0 && !game->hasGunFor(item)) idle += n;
        for (const Inventory::Weapon& w : game->inventory().weapons()) {
            WeaponDef gun;
            if (!readWeapon(*game->assets().decls, w.name, gun) || gun.melee) continue;
            const bool held = w.name == game->inventory().heldName();
            rounds += " " + w.name.substr(w.name.find('/') + 1) + " " + std::to_string((held ? h.clip : w.clip) + roundsFor(gun, [&](const std::string& a) { return game->inventory().count(a); }));
        }
        std::printf("          rounds:%s, for no gun %d\n", rounds.c_str(), idle);
        if (h.gadgets > 0 || h.remote || h.stronger > 0)
            std::printf("          gadget %s (%d)%s, stronger for %.0f s\n", h.gadget.c_str(), h.gadgets, h.remote ? ", steering from afar" : "", double(h.stronger));
        if (h.remote) std::printf("          the machine goes %.0f km/h, signal %.2f, eye at (%.0f %.0f %.0f)\n", double(h.speed), double(h.signal), double(game->view().eye.x), double(game->view().eye.y), double(game->view().eye.z));
        for (const auto& b : game->bandits()) {
            const Entity* e = game->world().get(b->entity());
            if (!e || !e->present() || b->dead()) continue;
            std::printf("          %s %s health %.0f at (%.0f %.0f %.0f), %.0f away\n", e->name.c_str(), stateName(b->state()), double(e->actor->health), double(b->feet().x), double(b->feet().y),
                        double(b->feet().z), double(length(b->feet() - p)));
        }
    }

    // Writes 16-bit stereo.
    void saveSound() {
        if (!table.empty()) {
            std::ofstream f(table);
            const char* const groups[] = {"effects", "ambient", "music", "voice", "interface"};
            f << "level\tsound\tgroup\tasked\tunknown\tbroken\tfar\trefused\tseconds\tcrowded\tloudest\tnearest\n";
            for (const auto& [level, all] : fates)
                for (const auto& [name, t] : all)
                    f << level << '\t' << name << '\t' << groups[size_t(t.group)] << '\t' << t.asked << '\t' << t.unknown << '\t' << t.broken << '\t' << t.far << '\t' << t.refused << '\t' << t.seconds << '\t' << t.crowded << '\t' << t.loudest << '\t' << t.nearest << '\n';
        }
        if (wav.empty()) return;
        std::ofstream f(wav, std::ios::binary);
        auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        const uint32_t bytes = uint32_t(samples.size() * 2);
        f << "RIFF", u32(36 + bytes), f << "WAVEfmt ", u32(16), u16(1), u16(2), u32(48000), u32(192000), u16(4), u16(16), f << "data", u32(bytes);
        for (float s : samples) u16(uint16_t(int16_t(clampf(s, -1, 1) * 32767)));
    }

    GameAssets assets;
    std::unique_ptr<Game> game;
    std::unique_ptr<Bot> bot;
    bool sums = false, draws = false;  // see addUp
    size_t summed = 0;
    double sumsFrom = 1e9;
    size_t thingsFrom = SIZE_MAX, thingsTo = SIZE_MAX, endAt = SIZE_MAX;
    std::map<std::string, uint64_t> things;
    static constexpr int kThought = 4;  // steps, with --frames
    std::string frames;
    GameInput tapped;
    std::mt19937 unevenly{7};
    uint64_t pressed = 0;
    bool asks = false;  // see askAll
    size_t asked = 0;
    std::string first;  // what the menu does in a race before the first step
    bool neverLoads = false, loadsOften = false;  // see --loads
    bool sprint = false, crouch = false, aim = false, gun = false, pictures = true, log = false, watch = false, thrifty = false, able = false, leaves = false, person = false, knowsShields = false, gadgets = false;
    bool within = false;
    std::vector<EntityId> led;
    double tried = -1e9, putOut = -1e9, turretOut = -1e9, made = -1e9, loaded = -1e9, quietSince = 0;
    bool oneThumb = false;
    OneThumb thumb;
    bool wary = false;  // and that person takes care, see waryPlayer()
    float collects = 0;
    std::unique_ptr<Watcher> watcher;
    std::unique_ptr<Gait> gait;
    bool piles = false;  // print what is in use before each level is left
    std::string waitingFor;  // cleared when it was logged
    std::optional<size_t> wandered;  // the step it was over at, see "wander"
    double wanderedLimit = 0;
    double total = 0, worst = 0;
    uint64_t mostLinks = 0;  // of the paths, looked at for the arrow in one step
    uint64_t linksAllowed = 0;  // 0: any number
    int tooMany = 0;            // steps that looked at more
    size_t steps = 0;

private:
    void flush() {
        for (const std::string& l : game->takeLog()) {
            if (log) std::printf("%s\n", l.c_str());
            if (watcher) watcher->hear(*game, l);
#ifdef __linux__
            putAway.hear(*game, level, l);
#endif
            if (log) falls.hear(*game, l);
            // Whoever wandered about is on his way again as soon as the story is.
            if (wandered && (l.find(" JobChanged ") != std::string::npos || l.find(" LevelTransition ") != std::string::npos))
                std::printf("GOT ON after %.0f s: %s\n", double(steps - *wandered) / kTicksPerSecond, l.c_str()), std::fflush(stdout), std::exit(0);
            if (!waitingFor.empty() && l.find(waitingFor) != std::string::npos) waitingFor.clear();
        }
    }

    Scene scene;
    std::unique_ptr<SoftwarePages> pages;
    PageRoom pageRoom;  // for them
    double seen = 0;  // seconds of appPicture
    Occluders walls;
    // What goes on and on of somebody who is dead or gone: whoever began it forgot to end it.
    void leftOver() {
        std::map<SoundHandle, int> now;
        for (const SoundSystem::Loop& l : sound->system().owned()) {
            if (l.owner >= 1ull << 31) continue;  // no entity
            const Entity* e = game->world().get(EntityId(l.owner));
            if (e && e->active && !(e->actor && e->actor->dead)) continue;
            const auto it = left_.find(l.handle);
            const int seconds = now[l.handle] = it == left_.end() ? 1 : it->second + 1;
            if (seconds == 4 && heard) heard->leftOver(l.name, e ? e->name : "somebody", e && e->active ? "dead" : "gone");
            if (seconds == 4) std::printf("%8.2f  STILL HEARD %s of %s, who is %s\n", time(), l.name.c_str(), e ? e->name.c_str() : "somebody", e && e->active ? "dead" : "gone");
        }
        left_ = std::move(now);
    }
    std::map<SoundHandle, int> left_;  // seconds since then
    uint32_t listened_ = 0;
    std::unique_ptr<GameSound> sound;
    EntityId room = kNoEntity;  // whose echo is heard
    std::vector<float> samples;
    std::map<std::string, std::map<std::string, SoundSystem::Fate>> fates;  // by level
    DynamicFrame frame;
    double nextFilm = 0;
    int filmed = 0;
};

// Places all over the floor of the characters, one each so many units.
std::vector<Vec3> floorPlaces(const NavMesh& nav, float every) {
    std::vector<Vec3> places;
    const auto free = [&](Vec3 p) {
        return std::none_of(places.begin(), places.end(), [&](Vec3 q) { return std::abs(q.z - p.z) < 120 && length(q - p) < every; });
    };
    for (uint32_t a = 1; a < nav.areaCount(); ++a) {
        const size_t n = nav.cornerCount(a);
        if (n < 3) continue;
        Vec3 middle;
        for (size_t i = 0; i < n; ++i) middle = middle + nav.corner(a, i) * (1.0f / float(n));
        if (free(middle)) places.push_back(middle);
        // Large pieces of floor have more than one.
        for (size_t i = 0; i < n; ++i) {
            const Vec3 way = nav.corner(a, i) - middle;
            for (float d = every; d < length(way) - 30; d += every)
                if (const Vec3 p = middle + normalize(way) * d; free(p)) places.push_back(p);
        }
    }
    return places;
}

// Throws what is chosen at whoever is there, from set distances and with the eyes so far beside him. Says for each what came of it.
void throwBench(Session& s) {
    const std::vector<Vec3> places = floorPlaces(s.assets.nav, 90);
    Game& g = *s.game;
    std::mt19937 rng(s.options.seed);
    const std::string item = g.inventory().throwable();
    for (int round = 0; round < 6; ++round)
        for (const float metres : {3.0f, 6.0f, 10.0f, 20.0f, 30.0f, 45.0f})
            for (const float beside : {0.0f, 6.0f, 12.0f, 20.0f}) {
                // Somebody who is up, and a place on his floor that far away from which he is seen.
                Bandit* who = nullptr;
                Vec3 spot;
                std::vector<Bandit*> all;
                for (const std::unique_ptr<Bandit>& b : g.bandits())
                    if (const Entity* e = g.world().get(b->entity()); e && e->present() && !b->dead() && b->quarry() && !b->friendly() && e->actor && !e->actor->unhurt) all.push_back(b.get());
                std::shuffle(all.begin(), all.end(), rng);
                for (Bandit* b : all) {
                    std::vector<Vec3> can;
                    for (const Vec3& p : places)
                        if (const float d = length(p + Vec3{0, 0, 65} - b->chest()) / 39.37f; std::abs(d - metres) < std::max(0.6f, metres * 0.08f) && g.solids().sees(p + Vec3{0, 0, 65}, b->chest())) can.push_back(p);
                    if (can.empty()) continue;
                    who = b, spot = can[rng() % can.size()];
                    break;
                }
                if (!who) continue;
                g.give(item, 5, true);
                const auto turn = [&] {
                    const Vec3 d = who->chest() - g.playerEye();
                    return Vec3{std::atan2(d.y, d.x), std::atan2(d.z, std::hypot(d.x, d.y)), 0};
                };
                g.placePlayer(spot, std::atan2(who->chest().y - spot.y, who->chest().x - spot.x));
                const float side = radians(beside) * (rng() % 2 ? 1 : -1);
                const int before = g.inventory().count(item);
                const auto left = [&] {
                    const Entity* e = g.world().get(who->entity());
                    return e && e->actor && !e->actor->dead ? float(e->actor->health) : 0.0f;
                };
                const float health = left();
                GameInput in;
                int n = 0;
                const auto mine = [&]() -> const Projectile* {
                    for (const Projectile& p : g.flying())
                        if (p.thrower() == g.world().player()) return &p;
                    return nullptr;
                };
                for (; n < 240 && !mine(); ++n) {
                    const Vec3 to = turn();
                    in.yaw = std::remainder(to.x + side - g.yaw(), 2 * kPi), in.pitch = to.y - g.pitch();
                    in.throwItem = n > 20 && n % 4 == 0;
                    s.step(in);
                }
                if (!mine()) continue;
                // He may have fallen down from there, or the other has gone behind something: that says nothing.
                TraceHit between;
                const float far = length(who->chest() - g.playerEye()) / 39.37f;
                if (std::abs(far - metres) > std::max(1.0f, metres * 0.2f) || g.solids().trace(g.playerEye(), who->chest(), kShotContents, between)) {
                    for (n = 0; n < 400 && mine(); ++n) s.step({});
                    continue;
                }
                const double thrown = s.time();
                double hit = -1;
                float near = 1e9f;
                Vec3 end, from = g.playerEye();
                const Vec3 him = who->chest();
                const float off = std::acos(clampf(dot(normalize(him - from), forwardFromAngles(g.yaw(), g.pitch())), -1, 1)) * 180 / kPi;
                for (n = 0; n < 720 && mine(); ++n) {
                    end = mine()->position(), near = std::min(near, length(end - who->chest()));
                    s.step({});
                    if (hit < 0 && left() < health) hit = s.time() - thrown;
                }
                const int back = g.inventory().count(item) - before;
                std::printf("THROW %.0f m, %.0f beside: %s after %.2f s, %s in %.2f s; %.1f degrees, passed at %.0f, ended %.0f from the start; %s was at (%.0f %.0f %.0f), is at (%.0f %.0f %.0f), %d\n", double(metres), double(beside), hit < 0 ? "missed" : left() <= 0 ? "killed" : "hit", hit, back >= 0 ? "caught" : "lost", s.time() - thrown, double(off), double(near), double(length(end - from)),
                            g.world().get(who->entity())->name.c_str(), double(him.x), double(him.y), double(him.z), double(who->chest().x), double(who->chest().y), double(who->chest().z), int(who->state()));
                for (n = 0; n < 60; ++n) s.step({});
            }
}

// Whether somebody with something to do is led there from wherever he may be: on every piece of floor that he gets to from
// here, as things are now.
void arrows(Session& s, float every) {
    const NavMesh& nav = s.assets.nav;
    std::vector<Vec3> all = floorPlaces(nav, every), places;
    const auto reached = [&](const Vec3 home) {
        places.clear();
        const std::vector<Aabb> shut = s.game->solids().obstacles(Mover::Player);
        NavOptions options;
        options.moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
        options.obstacles = shut.data(), options.obstacleCount = shut.size();
        NavScratch scratch;
        for (const Vec3 p : all)
            if (NavPath path; nav.findPath(home, p, options, scratch, path) && path.complete) places.push_back(p);
    };
    reached(s.game->playerFeet());
    int asked = 0, none = 0;
    size_t stood = 0;
    float longest = 0;
    const std::string map = s.game->assets().map;
    while (!places.empty()) {
        const Vec3 p = places.front();
        places.erase(places.begin());
        all.erase(std::find_if(all.begin(), all.end(), [&](Vec3 a) { return lengthSq(a - p) < 1; }));
        for (int i = 0; i < 1200 && !s.game->playerAlive(); ++i) s.step({});
        if (s.game->assets().map != map || s.game->leaving() || !s.game->playerAlive() || s.game->driving()) break;
        s.game->placePlayer(p, 0);
        ++stood;
        const double from = s.time();
        HudState h;
        // A film may take him to where there is no way back from: then it is about the places there.
        bool taken = false;
        Vec3 last = p;
        const auto step = [&] {
            s.step({});
            const Vec3 now = s.game->playerFeet();
            taken |= std::hypot(now.x - last.x, now.y - last.y) > 200;
            last = now;
        };
        do {
            for (int i = 0; i < 15; ++i) step();
            h = s.game->hud();
        } while (!h.way && s.time() - from < 6 && s.game->playerAlive() && !s.game->leaving());
        if (taken) {
            for (int i = 0; i < 1200 && s.game->hud().film; ++i) s.step({});
            reached(s.game->playerFeet());
            continue;
        }
        if (h.objective.empty() || h.film || h.remote || !s.game->playerAlive() || s.game->screen() || s.game->leaving()) continue;
        ++asked;
        if (h.way) {
            longest = std::max(longest, float(s.time() - from));
            continue;
        }
        ++none;
        const Entity* const opener = s.game->world().get(s.game->wayOpener());
        const std::string by = opener ? opener->name : "-";
        while (!s.game->hud().way && s.time() - from < 40 && s.game->playerAlive() && !s.game->leaving()) step();
        const Vec3 at = s.game->playerFeet();
        const Entity* const goal = s.campaign ? s.game->world().get(s.campaign->story().objective(s.game->world()).entity) : nullptr;
        std::printf("NO ARROW %s at (%.0f %.0f %.0f) \"%s\" to %s, opener %s, %s, then at (%.0f %.0f %.0f)\n", map.c_str(), double(p.x), double(p.y), double(p.z), h.objective.c_str(), goal ? goal->name.c_str() : "nothing", by.c_str(),
                    s.game->hud().way ? (std::to_string(int(s.time() - from)) + " s").c_str() : "never", double(at.x), double(at.y), double(at.z));
    }
    std::printf("ARROWS %s: %zu places, %d asked, %d without, %.1f s at most\n", map.c_str(), stood, asked, none, double(longest));
}

// Pictures of a whole level, to look through for what is wrong with it.
void sweep(Session& s, const std::string& name, float every, int first, int count) {
    const NavMesh& nav = s.assets.nav;
    every = std::max(every, 50.0f);
    std::vector<Vec3> places = floorPlaces(nav, every);
    // Along the roads of an open level, with more between.
    for (const RoadNetwork::Road& r : s.assets.roads.roads())
        for (const RoadPoint& p : r.points)
            if (std::none_of(places.begin(), places.end(), [&](Vec3 q) { return length(q - p.position) < every * 2.5f; })) places.push_back(p.position);
    // Roads don't say how high they lie: from below the ground up to it.
    int raised = 0;
    for (Vec3& p : places) {
        TraceHit hit;
        if (s.game->solids().trace(p + Vec3{0, 0, 62}, p - Vec3{0, 0, 250}, kShotContents, hit)) continue;
        for (const float high : {500.0f, 1200.0f, 2500.0f})
            if (s.game->solids().trace(p + Vec3{0, 0, high}, p + Vec3{0, 0, 62}, kShotContents, hit)) {
                p.z = hit.position.z, ++raised;
                break;
            }
    }
    // One after the other as one would walk.
    Vec3 at = s.game->playerFeet();
    // A level without a floor for characters: wherever one gets to from here.
    if (places.empty()) places.push_back(at);
    for (size_t i = 0; nav.empty() && i < places.size() && places.size() < 1000; ++i)
        for (int k = 0; k < 8; ++k) {
            const Vec3 chest = places[i] + Vec3{0, 0, 40}, to = chest + Vec3{std::cos(float(k) * kPi / 4), std::sin(float(k) * kPi / 4), 0} * every * 0.5f;
            TraceHit hit;
            if (s.game->solids().trace(chest, to, kShotContents, hit) || !s.game->solids().trace(to, to - Vec3{0, 0, 140}, kShotContents, hit)) continue;
            if (const Vec3 p = to - Vec3{0, 0, 140 * hit.fraction}; std::none_of(places.begin(), places.end(), [&](Vec3 q) { return length(q - p) < every * 0.4f; })) places.push_back(p);
        }
    for (size_t i = 0; i < places.size(); ++i) {
        const auto next = std::min_element(places.begin() + long(i), places.end(), [&](Vec3 a, Vec3 b) { return length(a - at) < length(b - at); });
        std::swap(places[i], *next), at = places[i];
    }
    std::printf("  %zu places, %d raised to the ground\n", places.size(), raised);
    constexpr int kWays = 12;
    for (int i = std::max(0, first); i < int(places.size()) && i - first < count; ++i) {
        // He goes there himself and looks about: smoke and sparks are only made where he sees them.
        if (!s.game->driving()) s.game->placePlayer(places[size_t(i)], 0);
        for (int k = 0; k < 30; ++k) s.step({});
        GameView v = s.game->view();
        v.eye = places[size_t(i)] + Vec3{0, 0, 62}, v.pitch = 0;
        float open[kWays];
        for (int k = 0; k < kWays; ++k) {
            TraceHit hit;
            const float yaw = float(k) * 2 * kPi / kWays;
            open[k] = s.game->solids().trace(v.eye, v.eye + Vec3{std::cos(yaw), std::sin(yaw), 0} * 4000, kShotContents, hit) ? hit.fraction * 4000 : 4000;
        }
        const int far = int(std::max_element(open, open + kWays) - open);
        int other = (far + kWays / 2) % kWays, wall = -1;
        for (int k = 0; k < kWays; ++k) {
            const int apart = std::min((k - far + kWays) % kWays, (far - k + kWays) % kWays);
            if (apart >= 4 && open[k] > open[other]) other = k;
            if (apart >= 2 && open[k] > 70 && (wall < 0 || open[k] < open[wall])) wall = k;
        }
        const int ways[3] = {far, other, wall};
        for (int k = 0; k < 3; ++k) {
            if (ways[k] < 0 || (k == 2 && wall == other)) continue;
            char tail[16];
            std::snprintf(tail, sizeof tail, "_%04d_%c", i, 'a' + k);
            v.yaw = float(ways[k]) * 2 * kPi / kWays;
            std::printf("  %s%s at %.0f,%.0f,%.0f yaw %d open %.0f\n", name.c_str(), tail, double(v.eye.x), double(v.eye.y), double(v.eye.z - 62), ways[k] * 360 / kWays, double(open[ways[k]]));
            if (!s.game->driving()) s.game->placePlayer(places[size_t(i)], v.yaw), s.step({});
            s.shot(name + tail, &v);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::fputs(kUsage, stderr), 2;
    Session s;
    s.gameDir = argv[1], s.level = argv[2];
    std::string saveFile;
#ifdef __linux__
    Twins twins;
    Revisit revisit;
#endif
    bool stop = false, loads = false;
    int i = 3;
    for (; i < argc && !std::strncmp(argv[i], "--", 2); ++i) {
        const std::string o = argv[i];
        auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (o == "--out") s.out = next();
        else if (o == "--size") {
            const char* v = next();
            unsigned w = 0, h = 0;
            if (std::sscanf(v, "%ux%u", &w, &h) != 2 || w < 16 || h < 16 || w > 4096 || h > 4096) return std::fputs(kUsage, stderr), 2;
            s.width = w, s.height = h;
        } else if (o == "--seed") s.options.seed = uint32_t(std::atoi(next()));
        else if (o == "--damage") s.options.damageToPlayer = float(std::atof(next()));
        else if (o == "--settings") {
            std::string given = next();
            std::replace(given.begin(), given.end(), ',', '\n');
            s.settings = app::Settings::parse(given), s.apply();
        } else if (o == "--skill") s.options.skill = std::clamp(std::atoi(next()), 0, 3);
        else if (o == "--no-help") s.options.help = false;
        else if (o == "--clock") s.options.clock = uint32_t(std::max(0, std::atoi(next())));
        else if (o == "--assist") s.options.aimAssist = radians(float(std::atof(next())));
        else if (o == "--save") saveFile = next();
#ifdef __linux__
        else if (o == "--twins") twins.dir = next(), s.neverLoads = true;
        else if (o == "--revisit") revisit.dir = next();
        else if (o == "--twins-every") twins.every = std::atof(next());
        else if (o == "--twins-from") twins.from = std::atof(next());
        else if (o == "--twins-until") twins.until = std::atof(next());
        else if (o == "--twins-quick") twins.quick = true;
        else if (o == "--twins-do") {
            std::istringstream in(next());
            twins.plan.assign(std::istream_iterator<std::string>(in), {});
        }
#endif
        else if (o == "--loads") {
            const std::string how = next();
            if (how != "never" && how != "often") return std::fprintf(stderr, "--loads never, or --loads often\n"), 2;
            s.neverLoads = how == "never", s.loadsOften = how == "often";
        }
#ifdef __linux__
        else if (o == "--ends") s.ends.folder = next();
        else if (o == "--put-away") s.putAway.folder = next();
#endif
        else if (o == "--losses") s.losses = true;
        else if (o == "--no-spares") s.spares = false;
        else if (o == "--stop") stop = true;
        else if (o == "--piles") s.piles = true;
        else if (o == "--log") s.log = true;
        else if (o == "--defib") s.defib = i + 1 < argc ? argv[++i] : "";
        else if (o == "--thrifty") s.thrifty = true;
        else if (o == "--gadgets") s.gadgets = true;
        else if (o == "--emp") s.emps = true;
        else if (o == "--collects") s.collects = 4000;
        else if (o == "--faults") s.watcher = std::make_unique<Watcher>();
        else if (o == "--gait") s.gait = std::make_unique<Gait>(next());
        else if (o == "--one-thumb") s.oneThumb = true;
        else if (o == "--person") s.person = s.able = s.thrifty = true, s.options.aimAssist = PhonePlayer().assist, s.defib = "badly";
        else if (o == "--knows-shields") s.knowsShields = true;
        else if (o == "--ledger") s.ledger = true;
        else if (o == "--company") s.companyToo = true;
        else if (o == "--falls-behind") s.fallsBehind = true;
        else if (o == "--shuts-within" && i + 1 < argc) s.shutsWithin = float(std::atof(argv[++i]));
        else if (o == "--shuts-of") s.shutsOnly.insert(next());
        else if (o == "--shuts-after" && i + 1 < argc) s.shutsAfter = std::max(0.0, std::atof(argv[++i]));
        else if (o == "--keep-shuts" && i + 1 < argc) s.shutSaves = argv[++i];
        else if (o == "--robbed") s.robbed = std::max(1.0, std::atof(next()));
        else if (o == "--deeds") {
            s.deedsFile = next();
            std::ifstream in(s.deedsFile);
            s.deeds = Deeds::parse(std::string(std::istreambuf_iterator<char>(in), {}));
        }
        else if (o == "--files") s.files = true;
        else if (o == "--doings") s.doingsToo = true;
        else if (o == "--shown") s.shown.emplace();
        else if (o == "--pad") s.pad.emplace();
        else if (o == "--pad-goes") s.pad ? void() : void(s.pad.emplace()), s.pad->goesEvery = std::stof(next());
        else if (o == "--wary") s.wary = true;
        else if (o == "--habit") s.habits.insert(next());
        else if (o == "--able" || o == "--careful") s.able = true;
        else if (o == "--watch") s.watch = true;
        else if (o == "--walls") {
            const std::string how = next();
            s.hideBehindWalls = how != "off", s.checkWalls = how == "check";
        }
        else if (o == "--memory") s.memory = size_t(std::atoi(next())) << 20;
        else if (o == "--stages") s.stages = std::make_unique<Stages>();
        else if (o == "--film") s.filmEvery = float(std::atof(next()));
        else if (o == "--flashes") s.flashes = true;
        else if (o == "--jumps") s.jumps = 12;
        else if (o == "--late") s.latePages = std::max(1, std::atoi(next()));
        else if (o == "--calm") s.calm = true;
        else if (o == "--brightness") s.brightness = float(std::atof(next()));
        else if (o == "--warm") s.warm = std::clamp(std::atoi(next()), 0, 6);
        else if (o == "--haze") s.haze = true;
        else if (o == "--focus") s.focus = true;
        else if (o == "--effects") {
            const std::string v = next();
            s.quality = RenderQuality::of(v == "low" ? EffectLevel::Low : v == "medium" ? EffectLevel::Medium : EffectLevel::High);
        }
        else if (o == "--draws") s.draws = true;
        else if (o == "--sums") s.sums = true;
        else if (o == "--sums-from") s.sums = true, s.sumsFrom = std::atof(next());
        else if (o == "--things-from") s.thingsFrom = size_t(std::max(0, std::atoi(next())));
        else if (o == "--things-to") s.thingsTo = size_t(std::max(0, std::atoi(next())));
        else if (o == "--end-at") s.endAt = size_t(std::max(1, std::atoi(next())));
        else if (o == "--pictures") loads = true;
        else if (o == "--frames") {
            s.frames = next();
            const char* const ways[] = {"15", "30", "60", "120", "uneven"};
            if (std::find(std::begin(ways), std::end(ways), s.frames) == std::end(ways)) return std::fputs(kUsage, stderr), 2;
        }
        else if (o == "--asks") s.asks = true;
        else if (o == "--slow") s.slow = std::atof(next());
        else if (o == "--most-links") s.linksAllowed = uint64_t(std::max(0.0, std::atof(next())));
        else if (o == "--paced") s.paced = true;
        else if (o == "--first") s.first = next(), s.asks = true;
        else if (o == "--wav") s.wav = next();
        else if (o == "--sounds") s.table = next();
        else if (o == "--heard") {
            const char* const path = next();
            s.heard = std::make_unique<Heard>(path);
            if (!s.heard->open()) return std::fprintf(stderr, "could not write %s\n", path), 1;
        }
        else if (o == "--subtitles") s.told = std::fopen(next(), "w");
        else if (o == "--phone") s.phone = true;
        else if (o == "--echo") s.echo = float(std::atof(next()));
        else return std::fputs(kUsage, stderr), 2;
    }
    s.pictures = s.filmEvery > 0 || s.stages || s.flashes || s.jumps || s.latePages || loads;
#ifdef __linux__
    for (int k = 3; k < i; ++k) {
        const std::string o = argv[k];
        if (o == "--save" || o == "--twins" || o == "--twins-every" || o == "--twins-do" || o == "--twins-from" || o == "--twins-until") ++k;
        else if (o != "--stop") twins.options.push_back(o);
    }
#endif
    std::vector<std::string> todo(argv + i, argv + argc);
    for (const std::string& c : todo) s.pictures |= c == "shot" || c == "flicker" || c == "sweep" || c == "madeout" || c == "shotof" || c == "shotcar" || ((c == "racelife" || c == "racewild") && s.memory > 0);
    // Without the materials no fire is drawn.
    s.pictures |= std::count(todo.begin(), todo.end(), "surroundings") > 0;
#ifdef __linux__
    s.pictures |= std::count(twins.plan.begin(), twins.plan.end(), "surroundings") > 0;
#endif
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string error;
    if (s.level.compare(0, 4, "try:") == 0) {
        // As from the menu of the app: beside the game in the save file, which stays as it is.
        Campaign own;
        if (!own.open(s.gameDir, saveFile, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        if (!(s.campaign = own.trying(s.level.substr(4), s.options.seed))) return std::fprintf(stderr, "no such thing to try\n"), 1;
        s.tryWatch = TryOutWatch(*findTryOut(s.campaign->tried()));
        s.campaign->setSaveFile(saveFile);
    } else if (const bool step = s.level.compare(0, 5, "step:") == 0; step || s.level == "new" || s.level == "continue") {
        s.campaign = std::make_shared<Campaign>();
        bool on = s.campaign->open(s.gameDir, saveFile, error);
#ifdef __linux__
        const bool asked = !s.ends.folder.empty();
        if (asked && s.level != "continue") return std::fprintf(stderr, "--ends: only to continue\n"), 2;
        if (asked) s.ends.begin(s.options.seed);
        if (on && asked) on = s.ends.goOn(*s.campaign, error), saveFile = s.campaign->saveFile();
        if (!on && asked) std::printf("ENDS WRONG refused: %s\n", error.c_str());
#else
        const bool asked = false;
#endif
        if (!on || (s.level == "continue" && !asked && !s.campaign->resume(error))) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        if (step && !s.campaign->startAt(s.level.substr(5))) return std::fprintf(stderr, "no such step\n"), 1;
    }
    if (s.has("clumsy")) s.options.aimAssist = clumsyPlayer().assist;
    if (s.has("nodefib")) s.defib = "not";
    if (!s.begin(error, false)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
#ifdef __linux__
    if (!s.ends.folder.empty()) s.ends.compare(*s.game, *s.campaign);
    if (!s.putAway.folder.empty() && s.campaign) s.putAway.begin(s.options.seed), s.putAway.compare(*s.game, *s.campaign);
#endif
    if (s.has("doors") && !s.save(error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    int failures = 0, oncemore = 0;
    std::shared_ptr<Campaign> own = s.campaign && s.campaign->keeps() ? s.campaign : nullptr;  // where the app goes back to from what is only tried
    // What follows is to be the same as in a program that has just been started.
    std::vector<std::function<void()>> afresh;  // what the commands remember of before, as it was at first
    std::shared_ptr<Campaign> loadedFor;  // that the level was loaded for
    const auto fromMenu = [&](const std::string& what) {
        // The app keeps the level only for the same game, and for one more try.
        const bool again = s.game && (loadedFor == s.campaign || (!loadedFor->keeps() && !s.campaign->keeps())) && s.campaign->fits(s.assets);
        if (!again) s.forget();
        s.anew();
        for (const auto& f : afresh) f();
        std::printf("===== %s, %s\n", what.c_str(), again ? "in the level that is there" : "with a level to load");
        return s.begin(error, again);
    };
    // Before anything else is begun.
    const auto putAway = [&] {
        if (s.campaign && s.campaign->keeps() && s.game->canLeave() && !s.save(error)) return false;
        return true;
    };

    size_t at = 0;
    auto word = [&] { return at < todo.size() ? todo[at++] : std::string(); };
    auto number = [&](float fallback) {
        if (at >= todo.size()) return fallback;
        char* end = nullptr;
        const float v = std::strtof(todo[at].c_str(), &end);
        if (end == todo[at].c_str() || *end) return fallback;
        ++at;
        return v;
    };
    float clumsy = 0.5f;
    uint32_t moves = 7;  // see "fiddle"
    bool boost = false, through = false;
    std::vector<std::string> passedBy;
    auto run = [&](float seconds, const GameInput& in) {
        for (int n = int(seconds * kTicksPerSecond + 0.5f); n > 0; --n) s.step(in);
    };
    auto press = [&](bool GameInput::*button) {
        GameInput in;
        in.*button = true;
        run(0.1f, in);
        run(0.05f, {});
    };
    auto place = [&](const std::string& name, Vec3& p) {
        float x, y, z;
        if (name == "arrow") return run(0.6f, {}), p = s.game->guide().roadEnd(), true;
        if (std::sscanf(name.c_str(), "%f,%f,%f", &x, &y, &z) == 3) return p = {x, y, z}, true;
        for (const Entity& e : s.game->world().entities())
            if (sameName(e.name, name)) return p = e.clip && e.clipBounds.valid() ? Vec3{e.clipBounds.center().x, e.clipBounds.center().y, e.clipBounds.min.z} : e.origin, true;
        return false;
    };
    // Whoever died on the way goes it again, from where the arrow was last followed, and tries once more what failed.
    std::vector<std::pair<size_t, size_t>> since;  // the commands from there on
    size_t begun = 0, triedUpTo = 0;
    int diedBefore = 0, attempts = 0;
    double errandEnd = std::numeric_limits<double>::infinity();  // of the errand under way
    bool onward = false;  // rather than to fight without a round
    int raced = 0;        // races for what a mission needs
    Vec3 errandAt;        // where the errand has got to, and since when
    double errandSince = 0;
    std::vector<Vec3> noRounds;  // lying behind bars, say: tried once in a level
    std::string noRoundsIn;
    bool trying = false;
    auto fail = [&](const std::string& what) {
        if (trying) return void(std::printf("%8.2f  not yet: %s\n", s.time(), what.c_str()));
        if (s.campaign && !s.thrifty && !since.empty() && s.deaths > diedBefore && (at > triedUpTo || attempts < 2)) {
            std::printf("%8.2f  %s, but died on the way: once more\n", s.time(), what.c_str());
            ++oncemore;
            std::vector<std::string> more;
            const size_t failed = begun;
            for (const auto& [from, to] : since)
                if (const std::string& n = todo[from]; n == "arrow" || n == "walk" || n == "go" || n == "face" || from == failed) more.insert(more.end(), todo.begin() + std::ptrdiff_t(from), todo.begin() + std::ptrdiff_t(to ? to : at));
            attempts = at > triedUpTo ? 1 : attempts + 1;
            diedBefore = s.deaths;
            todo.insert(todo.begin() + std::ptrdiff_t(at), more.begin(), more.end());
            triedUpTo = at + more.size();
            return;
        }
        std::printf("%8.2f  FAILED %s\n", s.time(), what.c_str());
        ++failures;
    };
    // Whoever died and stands at an earlier place gets the time for the way again.
    bool wasDead = false;
    auto again = [&](double& end, float limit, int& lives) {
        const bool dead = !s.game->playerAlive();
        if (s.thrifty && wasDead && !dead && lives-- > 0) end = s.time() + double(limit);
        else if (s.bot->busy() && end < s.time() + double(limit)) end += 0.8 / kTicksPerSecond;  // a careful fight takes its time, though not for ever
        wasDead = dead;
    };
    // The clock of the game stands still on the way out and behind some screens.
    const auto before = [&](double end) { return s.time() < end && !s.begins && !s.game->leaving() && !(s.game->screen() && s.game->screen()->pauses()); };
    auto gather = [&](float within, float seconds, double each = 8) {
        const double end = s.time() + double(seconds);
        std::vector<Vec3> leave;
        Vec3 at;
        while (before(end) && s.bot->find(within, leave, at)) {
            const double patience = s.time() + each;
            Vec3 now = at;
            while (before(std::min(end, patience)) && length(now - at) < 5 && s.game->playerAlive()) {
                s.step(s.bot->toward(at));
                if (s.bot->noWay() || !s.bot->find(length(at - s.game->playerFeet()) + 1, leave, now)) break;
            }
            leave.push_back(at);
        }
    };

    std::string garageKey;  // of the vehicle to take out of a town's garage, or whatever is chosen there
    // Back to the vehicle that threw him off.
    const auto remount = [&] {
        for (const double end = s.time() + 60; s.game->car() && !s.game->driving() && s.game->playerAlive() && before(end);) {
            GameInput in = s.bot->straight(s.game->car()->vehicle.position());
            in.use = int(s.time() * 5) % 2 == 0;
            s.step(in);
        }
        return s.game->driving();
    };
    // Along the roads with the thumb on the stick, and a stop at the end.
    bool elsewhere = false;  // it stopped because the arrow leads to another place by now
    std::optional<Vec3> getOff;  // no road leads all the way for a vehicle, only as far as this
    auto driveTo = [&](Vec3 p, double end, double patience, const std::function<bool()>& until = nullptr, bool arrow = false) {
        // Before the first step he may only be about to be put into his vehicle.
        if (s.time() <= 0) s.step({});
        if (!s.game->driving()) return;
        const double begun = s.time();
        double turned = begun;
        elsewhere = false, getOff.reset();
        auto* const mine = s.game->car();
        if (!mine) return;
        Vehicle& v = mine->vehicle;
        // Whoever falls, or comes to another level, may have another one after a step, or none; `v` is gone by then.
        const auto kept = [&] { return s.game->car() == mine; };
        std::vector<RoadPoint> way;
        const auto plan = [&] {
            way = s.assets.roads.route(v.position(), p, until ? RoadNetwork::Use::LeapThenWalk : RoadNetwork::Use::Drive);
            // Straight ahead from there is against the next cliff, or it is right above. The arrow leads him to where he gets off.
            const auto near = [&] { return !way.empty() && length(Vec3{way.back().position.x - p.x, way.back().position.y - p.y, 0}) < 700 && std::fabs(way.back().position.z - p.z) < 300; };
            if (!until && !near()) {
                std::vector<RoadPoint> walks = s.assets.roads.route(v.position(), p, RoadNetwork::Use::DriveThenWalk);
                const bool nearer = !walks.empty() && walks.back().onFoot && (way.empty() || length(walks.back().position - p) < length(way.back().position - p));
                walks.erase(std::find_if(walks.begin(), walks.end(), [](const RoadPoint& r) { return r.onFoot; }), walks.end());
                if (nearer && !walks.empty()) way = std::move(walks), getOff = p = way.back().position;
            }
            // The road marks run close by some walls; whoever sits in a vehicle keeps off them.
            for (RoadPoint& r : way) {
                const Vec3 at = r.position + Vec3{0, 0, 50};
                Vec3 off;
                for (int i = 0; i < 8; ++i) {
                    const Vec3 d{std::cos(float(i) * kPi / 4), std::sin(float(i) * kPi / 4), 0};
                    TraceHit hit;
                    if (traceSegment(s.assets.solids.model(), at, at + d * 140, kContentsSolid | kContentsVehicleClip, hit) && std::fabs(hit.normal.z) < 0.3f) off -= d * (140 * (1 - hit.fraction));
                }
                if (const float l = length(off); l > 100) off = off * (100 / l);
                r.position += off;
            }
            way.push_back({p, 200});
        };
        plan();
        double planned = begun;
        Thumb thumb(clumsy, s.options.seed);
        thumb.racing = until != nullptr, thumb.through = through;
        DriveInput d;
        double stuck = 0;
        float top = 0, nearest = 1e9f;
        double since = begun, hereSince = begun;
        Vec3 here = v.position();
        int helped = 0, thrown = 0;
        while (s.game->driving() && before(end) && !(until && until()) && thumb.drive(v, way, boost, d)) {
            GameInput in;
            in.right = thumb.stick().x, in.forward = thumb.stick().y, in.boost = thumb.boosting();
            in.fire = until && s.game->hud().vehicleLock >= 1;
            // Whoever means to get out soon takes it easy: over a bridge, say.
            if (arrow && clumsy > 0 && length(v.position() - p) < 3500 && v.speed() > 550) in.forward = v.speed() > 750 ? -1.0f : 0.0f, in.boost = false;
            stuck = v.stuck() ? stuck + 1.0 / kTicksPerSecond : 0;
            // To and fro in the same spot, as in a ditch, is no better.
            if (length(v.position() - here) > (until ? 900 : 350)) here = v.position(), hereSince = s.time();
            if (stuck > (until ? 1.5 : 4) || s.time() - hereSince > (until ? 4.5 : 15)) in.recover = true, stuck = 0, ++helped, hereSince = s.time();
            s.step(in);
            if (!kept()) break;
            if (!s.game->driving() && v.spec().throwsDriver && s.game->playerAlive() && remount() && kept()) ++thrown, plan(), thumb.restart(), planned = since = hereSince = s.time();
            if (!kept()) break;
            // The marks on the ground are found anew all the time, so who has strayed gets others.
            if (thumb.off > 350 && s.time() - planned > 3) plan(), thumb.restart(), planned = s.time();
            top = std::max(top, s.game->hud().speed);
            // The arrow may lead elsewhere by now.
            if (!arrow || !s.game->hud().way || length(s.game->guide().roadEnd() - p) < 1000) turned = s.time();
            else if (s.time() - turned > 1.5) {
                elsewhere = true;
                break;
            }
            // He is told to go on on foot.
            if (arrow && length(v.position() - s.game->onFootFrom()) < 800 && length(v.position() - p) < 6000) break;
            // Near enough to walk, when something is in the way.
            if (const float away = length(v.position() - p); away < nearest - 40) nearest = away, since = s.time();
            else if (away < 1500 && s.time() - since > patience) break;
            else if (away < 3000 && s.time() - since > 2 * patience && helped > 0) break;  // a gate too narrow for how it drives
        }
        GameInput brake;
        for (int n = 0; n < 240 && !until && kept() && s.game->driving() && std::fabs(v.speed()) > 40; ++n) brake.forward = v.speed() > 0 ? -1.0f : 1.0f, s.step(brake);
        std::printf("%8.2f  drove to %.0f %.0f for %.0f s, up to %.0f km/h, put back %d times%s\n", s.time(), double(p.x), double(p.y), s.time() - begun, double(top), helped, thrown ? (", thrown off " + std::to_string(thrown)).c_str() : "");
    };
    // Full speed ahead, up to `speed`; slower round the place that is only on the way.
    const auto towards = [](const Vehicle& v, Vec3 at, bool turns, float speed) {
        const Vec3 to = at - v.position();
        const float most = turns ? std::min(speed, 1000.0f) : speed;
        GameInput in;
        in.throttle = v.speed() < most ? 1 : v.speed() > most * 1.08f ? -0.5f : 0, in.boost = !turns && v.speed() < speed * 0.97f && length(to) < 5000;
        in.right = clampf(-2.5f * std::remainder(std::atan2(to.y, to.x) - v.yaw(), 2 * kPi), -1, 1);
        return in;
    };
    // All ground that a vehicle gets to from those places, and for each from which of the others.
    const auto spreads = [&](std::vector<Vec3>& spots, std::vector<size_t>& onto, Vec3 middle, float within) {
        constexpr float kCell = 150;
        std::set<std::array<int, 3>> been;
        const auto cell = [&](Vec3 q) { return std::array<int, 3>{int(std::floor(q.x / kCell)), int(std::floor(q.y / kCell)), int(std::floor(q.z / 200))}; };
        for (const Vec3& q : spots) been.insert(cell(q));
        for (size_t i = 0; i < spots.size() && spots.size() < 60000; ++i)
            for (int side = 0; side < 8; ++side) {
                const Vec3 from = spots[i], to = from + forwardFromAngles(float(side) * kPi / 4, 0) * kCell;
                TraceHit ground, wall;
                if (std::hypot(to.x - middle.x, to.y - middle.y) > within || !s.game->solids().trace(to + Vec3{0, 0, 120}, to - Vec3{0, 0, 120}, kContentsSolid, ground) || ground.normal.z < 0.86f) continue;
                if (!been.insert(cell(ground.position)).second) continue;
                if (s.game->solids().trace(from + Vec3{0, 0, 45}, ground.position + Vec3{0, 0, 45}, kContentsSolid | kContentsVehicleClip, wall)) continue;
                spots.push_back(ground.position), onto.push_back(i);
            }
    };
    // The way there from the road, every other step of it.
    const auto wayTo = [](const std::vector<Vec3>& spots, const std::vector<size_t>& onto, size_t at) {
        std::vector<Vec3> way;
        for (int step = 0;; ++step, at = onto[at]) {
            if (step % 2 == 0 || onto[at] == at) way.push_back(spots[at]);
            if (onto[at] == at) break;
        }
        std::reverse(way.begin(), way.end());
        return way;
    };
    const auto roadsNear = [&](Vec3 goal, float least, float most) {
        std::vector<Vec3> spots;
        for (const RoadNetwork::Road& r : s.assets.roads.roads())
            for (size_t i = 0; i < r.points.size() && !r.onFoot && !r.leap; ++i)
                for (int k = 0; k < 4; ++k) {
                    const Vec3 q = i + 1 < r.points.size() ? r.points[i].position + (r.points[i + 1].position - r.points[i].position) * (float(k) / 4) : r.points[i].position;
                    if (const float far = std::hypot(q.x - goal.x, q.y - goal.y); far > least && far < most) spots.push_back(q);
                }
        return spots;
    };
    // Along such a way: by road to where it begins, then straight from one place to the next.
    const auto drives = [&](const std::vector<Vec3>& way) {
        driveTo(way.front(), s.time() + 400, 60);
        for (size_t i = 1; i < way.size() && s.game->driving(); ++i)
            for (int k = 0; k < 60 * 12 && s.game->driving() && std::hypot(way[i].x - s.game->car()->vehicle.position().x, way[i].y - s.game->car()->vehicle.position().y) > 130; ++k) s.step(towards(s.game->car()->vehicle, way[i], true, 450));
    };
    // Once thrown off the vehicle, until he lies on the ground or `there` says that he passed where he was to.
    const auto flies = [&](Vec3 goal, float& near, float& above, const auto& there) {
        int lies = 0;
        for (int n = 0; n < 60 * 5 && !s.game->driving() && s.game->playerAlive() && !there(); ++n) {
            if (const Vec3 to = goal - s.game->playerFeet(); length(to) < near) near = length(to), above = -to.z;
            const float z = s.game->playerFeet().z;
            s.step({});
            if ((lies = std::fabs(s.game->playerFeet().z - z) < 0.05f ? lies + 1 : 0) > 3) break;
        }
    };
    // Nobody goes about something else while he is being shot at.
    const auto fends = [&](double most) {
        const auto who = [&]() -> const Bandit* { return s.bot->able && s.game->playerAlive() && !s.game->driving() && !s.game->leaving() && !s.game->screen() && s.bot->armed() ? s.bot->nearest(true) : nullptr; };
        const double till = s.time() + most;
        while (const Bandit* b = before(till) ? who() : nullptr) s.step(s.bot->toward(b->feet()));
    };
    // Walks along the marks on the ground; toward somebody to fight, that comes first.
    // The marks do not know what small things lie about: like anybody, it jumps and steps aside when it gets nowhere, and then
    // tries to get on top: a run-up and a jump with the legs drawn in.
    bool fromArk = false;
    std::mt19937 strolls(s.options.seed);
    std::set<std::string> entered;  // see "entrances": levels, each with what was to be done there
    Vec3 stoodAt;
    double stoodSince = 0, asideUntil = 0, upSince = -9;
    double benchAt = -99;
    float aside = 1;
    int tries = 0;
    std::set<std::string> doors;  // where the arrow has led to, see "arrow"
    afresh.push_back([&] { stoodSince = asideUntil = 0, upSince = -9, aside = 1, tries = 0, doors.clear(), passedBy.clear(), wasDead = elsewhere = false, garageKey.clear(); });
    auto along = [&](bool fight) {
        const WayGuide& way = s.game->guide();
        const Vec3 feet = s.game->playerFeet();
        // He may have pressed the button beside a mounted gun. There he only sits, so he gets up once nobody comes any more.
        if (s.game->hud().prompt == "Leave the gun" && (!fight || !s.bot->nearest(true))) {
            GameInput up;
            up.use = int(s.time() * 5) % 2 == 0;
            return s.step(up);
        }
        // Before a lock he is told that he needs a grinder, and to make one.
        if (std::fabs(s.time() - benchAt) > 20 && s.game->hud().prompt == "Grind the lock open" && s.own("inventory/lockgrinder") < 1 && s.own("inventory/recipes/lockgrinder") > 0 && !s.bot->nearest(true)) {
            benchAt = s.time();
            if (s.makes("inventory/lockgrinder", "inventory/recipes/lockgrinder")) return;
        }
        // On a lift under way.
        if (way.line().empty() && !s.game->driving() && !s.game->assets().nav.empty()) return s.step({});
        // By a lever or a zipline it goes on, and onto a lift.
        if (const Entity* const lever = s.game->driving() || s.bot->carried() ? nullptr : s.game->world().get(s.game->wayLever())) {
            const Vec3 grip = s.game->gripOf(*lever), d = grip - feet;
            return s.step(length(Vec3{d.x, d.y, 0}) > 80 ? s.bot->straight(grip) : s.bot->reach(grip));
        }
        if (const auto onto = s.game->wayOnto(); onto && !s.game->driving()) return s.step(s.bot->straight(*onto));
        Vec3 to = way.line().empty() ? feet : s.game->wayAhead(90);
        // Round the corner of a ledge one goes close, and does not step off it on the inside.
        for (const float t : {0.3f, 0.6f, 0.85f}) {
            const Vec3 p = lerp(feet, to, t);
            const float low = std::min(feet.z, to.z) - 30;
            TraceHit hit;
            if (s.game->solids().trace(p + Vec3{0, 0, 20}, {p.x, p.y, low}, kContentsSolid | kContentsPlayerClip, hit)) continue;
            to = s.game->wayAhead(30);
            break;
        }
        const double now = s.time();
        if (now < stoodSince) stoodSince = asideUntil = now, upSince = -9;  // another level
        // Without any rounds there is nothing to stop for.
        const HudState hud = s.game->hud();
        GameInput other;
        if (Vec3 aside; fight && !s.game->driving() && !s.bot->nearest(true) && s.bot->turnsAside(aside)) return s.step(s.bot->toward(aside));
        if (fight && hud.clip + hud.reserve <= 0 && s.bot->rearm(other) && (other.nextAmmo || other.weapon >= 0)) return s.step(other);
        if (fight && hud.clip + hud.reserve > 0 && (s.bot->nearest(true) || (s.able && s.bot->gun()))) {
            stoodAt = feet, stoodSince = now;
            GameInput in = s.bot->toward(to);
            in.crouch |= s.game->wayLow();
            return s.step(in);
        }
        // But whoever strikes from close by is struck.
        if (Bandit* b = fight ? s.bot->nearest(true) : nullptr; b && length(b->feet() - feet) < 130 && now - stoodSince < 20) {
            GameInput in = s.bot->look(b->chest());
            in.forward = length(b->feet() - feet) > 60 ? 1 : 0, in.melee = int(now * 4) % 2 == 0;
            in.heal = hud.health < 45 && int(now * 4) % 2 == 1;
            return s.step(in);
        }
        GameInput in = s.bot->straight(to);
        in.crouch |= s.game->wayLow();
        if (length(feet - stoodAt) > 40) stoodAt = feet, stoodSince = now, tries = 0;
        else if (now - stoodSince > 2 && ++tries % 3 == 0) upSince = stoodSince = now;
        else if (now - stoodSince > 2) aside = -aside, asideUntil = now + 0.9, stoodSince = now, in.jump = true;
        if (now < asideUntil) in.right = aside, in.forward = std::min(in.forward, 0.3f);
        const double up = std::max(0.0, now - upSince);
        if (up < 0.35) in.forward = -1, in.right = 0;
        in.jump |= up > 0.6 && up < 0.7, in.crouch |= up > 0.72 && up < 1.8;
        s.step(in);
    };
    // Or in front of somebody behind a desk.
    auto atGoal = [&] {
        // A vehicle may stand on a lift, over the ground that the line ends on.
        const HudState h = s.game->hud();
        if (h.way && !h.wayName.empty() && s.game->car() && s.game->car()->vehicle.canEnter(s.game->playerFeet())) return true;
        const std::vector<Vec3>& line = s.game->guide().line();
        // In the arena it leads through triggers as thin as a curtain.
        const float near = s.campaign->map().find("bash_tv") != std::string::npos ? 20 : h.prompt.compare(0, 8, "Talk to ") == 0 ? 170 : 90;
        // Before what opens the way he is not there yet.
        if (const Entity* const first = s.game->world().get(s.game->wayOpener()); first && first->className == "idTrigger" && h.prompt.empty()) return false;
        return !line.empty() && s.bot->arrived(line.back(), near);
    };

    const auto storeOf = [&](const Objective& o) {
        const Entity* e = s.game->world().get(o.entity);
        return e && e->className == "idTrigger_RcBombcar_Damage" ? e : nullptr;
    };
    // The bomb car that is steered: along the points, or after somebody, and off it goes at the last of them.
    auto steer = [&](std::vector<Vec3> way, double end, const std::function<const Entity*()>& chased) {
        Vec3 stood = s.game->view().eye, was = stood;
        double since = s.time(), gained = since;
        size_t furthest = 0;
        // The squares of the way go close to walls and pillars; where there is room, keep off.
        for (size_t i = 1; i + 1 < way.size(); ++i)
            for (int n = 0; n < 4; ++n) {
                Vec3 off;
                for (int k = 0; k < 16; ++k) {
                    const Vec3 d{std::cos(float(k) * kPi / 8), std::sin(float(k) * kPi / 8), 0}, at = way[i] + Vec3{0, 0, 24};
                    TraceHit hit;
                    if (s.game->solids().trace(at, at + d * 70.0f, kContentsSolid | kContentsVehicleClip, hit)) off += d * -(1 - hit.fraction);
                }
                const Vec3 to = way[i] + off * 8.0f;
                const Vec3 up{0, 0, 24};
                const auto stopped = [&](const Vec3& from, const Vec3& till) {
                    TraceHit hit;
                    return s.game->solids().trace(from, till, kContentsSolid | kContentsVehicleClip, hit);
                };
                if (length(off) > 0.1f && stopped(to + up, to - up) && !stopped(way[i - 1] + up, to + up) && !stopped(to + up, way[i + 1] + up)) way[i] = to;
            }
        for (size_t k = 0; k < way.size() && s.game->hud().remote && before(end);) {
            if (const Entity* e = chased()) way[k] = e->origin, gained = s.time();
            if (k > furthest) furthest = k, gained = s.time();
            if (s.time() - gained > 12) break;  // rather another one
            const GameView v = s.game->view();
            const Vec3 car = v.eye + forwardFromAngles(v.yaw, 0) * 60;
            const auto to = [&](size_t i) { return length(Vec3{way[i].x - car.x, way[i].y - car.y, 0}); };
            // It may have been put back.
            if (length(car - was) > 100)
                for (size_t i = 0, till = k; i < till; ++i)
                    if (to(i) < to(k)) k = i;
            was = car;
            if (k + 1 < way.size() && to(k + 1) < to(k)) ++k;
            const Vec3 d = way[k] - car;
            // Close to corners that lie near each other, or it cuts them.
            if (length(Vec3{d.x, d.y, 0}) < (k > 0 && length(way[k] - way[k - 1]) < 50 ? 30 : 50)) {
                ++k;
                continue;
            }
            const float a = std::remainder(std::atan2(d.y, d.x) - v.yaw, 2 * kPi);
            GameInput in;
            in.throttle = std::fabs(a) > 0.6f ? 0.3f : 0.5f, in.right = clampf(-2.5f * a, -1, 1);
            if (s.time() - since > 0.5) in.throttle = 1;  // over a step
            if (length(v.eye - stood) > 30) stood = v.eye, since = s.time();
            if (s.time() - since < 1.2) {
                s.step(in);
                continue;
            }
            // Back, and round the other way.
            in.throttle = -0.5f, in.right = -in.right;
            run(0.8f, in);
            since = s.time();
        }
        const GameView v = s.game->view();
        if (!s.game->hud().remote) std::printf("%8.2f  the bomb car was shot\n", s.time());
        std::printf("%8.2f  the bomb car is at (%.0f %.0f %.0f)\n", s.time(), double(v.eye.x), double(v.eye.y), double(v.eye.z));
        press(&GameInput::fire);
        run(1, {});
    };
    int spent = 0;  // what was left in the purse after the last shop
    std::string savedFor;  // the gun that he saves up for
    // To a store of bombs: with a car from where the way on foot ends, and one lies about if there is none in the bag.
    double cleared = -1e9, lacked = -1e9;
    int sent = 0;
    EntityId missed = kNoEntity;  // the car that it did not get to
    afresh.push_back([&] { savedFor.clear(), spent = sent = 0, cleared = lacked = -1e9, missed = kNoEntity; });
    auto blowUp = [&](const Entity& store) {
        const auto cars = [&] {
            int n = 0;
            for (const char* kind : {"vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"}) n += s.campaign ? s.campaign->story().count(kind) : 0;
            return n;
        };
        if (!s.game->playerAlive()) return run(0.5f, {});
        // From the parts in the bag, at the workbench, which opens anywhere.
        if (cars() == 0 && s.campaign && s.campaign->story().count("inventory/recipes/rcbomb") > 0 && !s.game->driving() && !s.bot->nearest(true) && std::fabs(s.time() - lacked) > 30) {
            s.game->openWorkbench();
            if (Screen* const bench = s.game->screen()) {
                const auto press = [&](const char* id) { bench->page({874, 402}), s.pressOn(*bench, id); };
                press("make"), press("inventory/recipes/rcbomb"), press("do make"), s.step({}), press("close");
                run(0.3f, {});
            }
            if (cars() > 0) std::printf("%8.2f  makes a bomb car\n", s.time());
            else lacked = s.time();  // some part is missing, and he may find it on the way
        }
        if (cars() == 0) {
            const Entity* near = nullptr;
            for (const Entity& e : s.game->world().entities())
                if (e.present() && e.fields.text("inventoryDecl").rfind("vehicle/rcbombcontroller", 0) == 0 && (!near || length(e.origin - s.game->playerFeet()) < length(near->origin - s.game->playerFeet()))) near = &e;
            // One on the way; the others only once there is nothing else to do.
            if (!atGoal() && (!near || length(near->origin - s.game->playerFeet()) > 700 || missed == near->id)) return along(true);
            if (!near) return run(1, {});
            const EntityId id = near->id;
            std::printf("%8.2f  takes %s\n", s.time(), near->name.c_str());
            for (const double till = s.time() + 30; before(till) && cars() == 0 && s.game->playerAlive();) {
                const Entity* e = s.game->world().get(id);
                if (!e || !e->present()) break;
                s.step(s.bot->reach(s.game->gripOf(*e)));
            }
            missed = cars() == 0 ? id : kNoEntity;
            return;
        }
        const std::vector<Vec3> way = s.game->carWay();
        if (!atGoal() || way.empty() || s.bot->nearest(true)) return along(true);
        // Whoever steers stands there and sees nothing of what comes: first after those who are close.
        if (s.time() - cleared > 60 || s.time() < cleared) cleared = s.time();
        if (const Bandit* b = s.bot->nearest(false); b && s.time() - cleared < 25 && length(b->feet() - s.game->playerFeet()) < 2500) {
            for (const double till = s.time() + 5; before(till) && s.game->playerAlive() && (b = s.bot->nearest(false));) s.step(s.bot->toward(b->feet()));
            return;
        }
        // It starts a little before him, so from further back each time.
        for (int n = 0; n < 60; ++n) {
            GameInput in = s.bot->look(way[std::min<size_t>(3, way.size() - 1)] + Vec3{0, 0, 20});
            in.forward = n > 15 && n < 25 + 10 * (sent % 3) ? -1 : 0;
            s.step(in);
        }
        ++sent;
        // By name, as from the workbench: the key takes what was used last, and that may be the monocular.
        for (const char* kind : {"vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"})
            if (!s.game->hud().remote && s.campaign->story().count(kind) > 0) s.game->useItem(kind), run(0.3f, {});
        if (!s.game->hud().remote) return along(true);
        std::printf("%8.2f  a car on its way to %s\n", s.time(), store.name.c_str());
        steer(way, s.time() + 60, [] { return static_cast<const Entity*>(nullptr); });
        run(6, {});
    };

#ifdef __linux__
    struct Parted {};
    if (twins.every > 0 && s.campaign) s.eachStep = [&] {
        if (!twins.on() || s.steps < twins.next || s.game->leaving() || s.time() < twins.from || s.time() > twins.until || !(twins.quick ? s.game->canLeave() : s.game->calm())) return;
        twins.next = s.steps + size_t(twins.every * kTicksPerSecond);
        std::error_code ec;
        std::filesystem::create_directories(twins.dir, ec);
        const std::string own = twins.dir + "/now.sav";
        if (std::string why; !writeSaveFile(own, s.campaign->pack(*s.game), why)) return void(std::fprintf(stderr, "%s\n", why.c_str()));
        s.assets.settle();
        s.game->restThreads(), s.restSound();
        if (twins.part(s.gameDir, own, s.campaign->map(), s.deeds.text(), saveFile)) throw Parted();
    };
    if (revisit.on() && s.campaign) {
        std::error_code ec;
        std::filesystem::create_directories(revisit.dir, ec);
        s.eachStep = [&] {
            if (s.steps % (kTicksPerSecond / 2) != 0 || !revisit.on()) return;
            if (revisit.look(*s.game, saveFile)) twins.plan = {"comeback", "2", "try", "arrow", "60"}, throw Parted();
        };
    }
#endif
#ifdef __linux__
    for (bool over = false; !over;) try {
#endif
    while (at < todo.size() && !(stop && failures)) {
        if (!since.empty()) since.back().second = at;
        begun = at;
        std::string c = word();
        if (trying = c == "try"; trying) c = word();
        if (c == "arrow") since.clear(), diedBefore = s.deaths;
        if (c == "travel" || c == "visitmap") since.clear();
        if (c == "arrow" || !since.empty()) since.push_back({begun, 0});
#ifdef __linux__
        if (c == "comeback") {
            // Out and in again, as by the way he came. The level between is not loaded.
            Story& story = s.campaign->story();
            const std::string home = s.campaign->map(), spot = story.spot();
            story.goTo(isOpenCountry(home) ? "game/wasteland1/wellspring" : "game/wasteland1/wasteland1", "");
            s.campaign->leave(*s.game);
            story.goTo(home, spot);
            if (!story.goThere() || !s.begin(error, false)) return std::fprintf(stderr, "comeback: %s\n", error.c_str()), 1;
            run(number(2), {});
            revisit.compare(*s.game, "back");
            s.eachStep = [&] {
                if (s.steps % (kTicksPerSecond / 2) == 0 && s.game->story() && !s.game->leaving()) revisit.fresh(Revisit::read(*s.game), "on the way");
            };
            continue;
        }
#endif
        if (c == "wait") {
            run(number(1), {});
        } else if (c == "move") {
            GameInput in;
            in.forward = number(0), in.right = number(0);
            run(number(1), in);
        } else if (c == "sprint" || c == "crouch" || c == "aim") {
            (c == "sprint" ? s.sprint : c == "crouch" ? s.crouch : s.aim) = word() == "on";
        } else if (c == "turn" || c == "look" || c == "face") {
            float yaw, pitch;
            if (c == "face") {
                Vec3 p;
                const std::string name = word();
                if (!place(name, p)) fail("face");
                for (const auto& b : s.game->bandits())
                    if (const Entity* e = s.game->world().get(b->entity()); e && sameName(e->name, name)) p = b->chest();
                const Vec3 d = p - s.game->playerEye();
                yaw = std::atan2(d.y, d.x) - s.game->yaw(), pitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - s.game->pitch();
            } else {
                yaw = radians(number(0)) - (c == "look" ? s.game->yaw() : 0), pitch = radians(number(0)) - (c == "look" ? s.game->pitch() : 0);
            }
            GameInput in;
            const Gun& gun = s.game->gun();
            const float slow = std::max(0.01f, 1 + (gun.zoomTurn() - 1) * gun.zoom());  // as aiming makes turning
            in.yaw = std::remainder(yaw, 2 * kPi) / slow, in.pitch = pitch / slow;
            // A stick needs its time for it.
            if (s.pad) {
                const float toYaw = s.game->yaw() + yaw, toPitch = s.game->pitch() + pitch;
                for (int i = 0; i < 240 && std::fabs(std::remainder(toYaw - s.game->yaw(), 2 * kPi)) + std::fabs(toPitch - s.game->pitch()) > 0.01f; ++i) s.step(in), in.yaw = std::remainder(toYaw - s.game->yaw(), 2 * kPi) / slow, in.pitch = (toPitch - s.game->pitch()) / slow;
            }
            s.step(in);
        } else if (c == "fire") {
            for (int n = int(number(1)); n > 0; --n) press(&GameInput::fire), run(0.12f, {});
        } else if (c == "jump") {
            press(&GameInput::jump);
        } else if (c == "reload") {
            press(&GameInput::reload);
        } else if (c == "use") {
            press(&GameInput::use);
        } else if (c == "struck") {
            const float amount = number(10), from = s.game->yaw() + radians(number(0));
            const std::string how = word();
            s.game->hurtPlayer(amount, s.game->playerEye() + Vec3{std::cos(from), std::sin(from), 0} * 100, kNoEntity, how == "-" ? "" : how);
        } else if (c == "heal") {
            press(&GameInput::heal);
        } else if (c == "melee") {
            press(&GameInput::melee);
        } else if (c == "throw") {
            press(&GameInput::throwItem);
        } else if (c == "wingsticks") {
            // Looks at the target that is up, no faster than a person would, and throws.
            const double end = s.time() + double(number(30));
            while (before(end)) {
                GameInput in;
                if (!s.game->dummies.empty()) {
                    const Vec3 d = s.game->dummies[0].at - s.game->playerEye();
                    const float yaw = std::remainder(std::atan2(d.y, d.x) - s.game->yaw(), 2 * kPi), pitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - s.game->pitch();
                    in.yaw = clampf(yaw, -0.04f, 0.04f), in.pitch = clampf(pitch, -0.04f, 0.04f);
                    in.throwItem = std::fabs(yaw) + std::fabs(pitch) < 0.05f && int(s.time() * 10) % 2 == 0;
                }
                s.step(in);
            }
        } else if (c == "gadget") {
            press(&GameInput::gadget);
        } else if (c == "bombcar") {
            // Along the points, and off it goes at the last of them.
            std::vector<Vec3> way;
            Vec3 p;
            while (at < todo.size() && std::sscanf(todo[at].c_str(), "%f,%f,%f", &p.x, &p.y, &p.z) == 3) way.push_back(p), ++at;
            // Or after somebody, wherever he runs to.
            const std::string after = way.empty() ? word() : std::string();
            const auto chased = [&]() -> const Entity* { return after.empty() ? nullptr : s.game->world().find(after); };
            if (const Entity* e = chased()) way.push_back(e->origin);
            const double end = s.time() + double(number(20));
            press(&GameInput::gadget);
            run(0.3f, {});
            if (way.empty() || !s.game->hud().remote) {
                fail("bombcar: there is none to steer");
                continue;
            }
            steer(way, end, chased);
        } else if (c == "trail") {
            s.trail = double(number(1));
        } else if (c == "complaints") {
            for (const std::string& what : scriptComplaints(s.game->world())) std::printf("          script: %s\n", what.c_str());
        } else if (c == "script") {
            const std::string name = word();
            std::printf("          script: %s is %s\n", name.c_str(), scriptGlobal(s.game->world(), name).asText().c_str());
        } else if (c == "ammo") {
            press(&GameInput::nextAmmo), run(0.8f, {});
        } else if (c == "load") {
            const std::string name = word();
            if (!s.game->selectAmmo(name)) fail("load " + name);
            run(3.0f, {});
        } else if (c == "scope") {
            press(&GameInput::nextScope), run(0.4f, {});
            std::printf("%8.2f  scope: %s %d of %d, %.1f degrees high\n", s.time(), s.game->hud().scope ? "in it," : "none,", s.game->hud().scopeLevel, s.game->hud().scopeLevels, double(s.game->view().fovY) * 57.2958);
        } else if (c == "burst") {
            GameInput in;
            in.fire = true;
            run(number(1), in);
        } else if (c == "give") {
            const std::string item = word();
            if (s.game->give(item, int(number(1))) <= 0) fail("give " + item);
        } else if (c == "emptybag") {
            s.game->emptyBag();
        } else if (c == "useitem") {
            const std::string item = word();
            if (!s.game->useItem(item)) fail("useitem " + item);
        } else if (c == "enter") {
            const double end = s.time() + double(number(300));
            do {
                if (Screen* open = s.game->screen()) open->page({874, 402}), open->key(PadKey::A);
                run(0.3f, {});
            } while (s.game->screen() && !s.game->screen()->closable() && s.time() < end);
        } else if (c == "garage") {
            garageKey = word();
            if (garageKey == "-") garageKey.clear();
        } else if (c == "press") {
            // A button of the shop, table or workbench that is open; "page" lists them.
            const std::string id = word();
            if (Screen* screen = s.game->screen()) screen->page({874, 402}), s.pressOn(*screen, id);
            else fail("press " + id + ": nothing is open");
            if (id == "page" && s.game->screen())
                for (const Widget& w : s.game->screen()->page({874, 402}).widgets) std::printf("          %-10s %4.0f %4.0f  %s\n", w.id.c_str(), double(w.at.x), double(w.at.y), w.text.c_str());
        } else if (c == "close") {
            if (Screen* screen = s.game->screen()) screen->page({874, 402}), s.pressOn(*screen, "close");
            run(0.3f, {});
        } else if (c == "play") {
            // At the table that is open, by what is to be seen and by its buttons: "play [ROUNDS [THUMB]]", the thumb being off
            // by so many milliseconds. It goes on for all there is to win, with the least bet.
            const int games = int(number(1));
            const float off = number(40) / 1000;
            std::normal_distribution<float> shaky(0, off);
            int began = 0, moves = 0;
            const double end = s.time() + 3000;
            const int had = s.game->inventory().count("inventory/currency/currency_unit");
            std::string title, last;
            std::vector<int> tune;
            int seen = -1;
            size_t played = 0;
            double due = -1, before2 = -1, ready = 0;
            float knifeWas = 0;
            std::map<std::string, int> ends;
            while (before(end) && s.game->playerAlive() && s.game->screen()) {
                Screen& table = *s.game->screen();
                const Page p = table.page({874, 402});
                const auto find = [&](const std::string& id) {
                    for (const Widget& w : p.widgets)
                        if (w.id == id) return &w;
                    return static_cast<const Widget*>(nullptr);
                };
                const auto on = [&](const std::string& id) { return find(id) && find(id)->enabled; };
                const Widget* say = find("say");
                if (say && say->text != last && !on("roll") && !on("stab")) last = say->text, ++ends[last];
                std::string push;
                // The cards.
                if (on("choose")) push = "choose";
                else if (on("deal")) {
                    const Widget* n = find("cards");
                    if (began >= games) break;
                    if (last != "filled") last = "filled", push = "fill";
                    else last = n ? n->text : "", push = "deal", ++began, std::printf("%8.2f  %s, %s\n", s.time(), find("odds") ? find("odds")->text.c_str() : "", last.c_str());
                } else if (find("deal")) {
                    break;  // no money left, or no cards
                } else if (on("again")) {
                    push = "again";
                    for (const Widget& w : p.widgets)
                        if (w.kind == Widget::Kind::Text && w.text.find("ou ") == 1) ++ends[w.text];
                } else if (find("mine 0 place") || find("mine 0") || find("mine 1") || find("mine 2") || find("mine 3")) {
                    // Whoever does the most harm for each blow that he still takes; whoever cannot attack heals the best of his
                    // own; else he takes cover.
                    int most = 0, blow = 1;
                    const auto figure = [&](const std::string& id, const char* what) { return find(id + what) ? std::atoi(find(id + what)->text.c_str()) : 0; };
                    for (int i = 0; i < 10; ++i)
                        if (const std::string id = "mine " + std::to_string(i); find(id) && find(id)->chosen) blow = std::max(1, figure(id, " damage"));
                    for (const char* side : {"theirs ", "mine "})
                        for (int i = 0; i < 10 && (side[0] == 't' || most == 0); ++i)
                            if (const std::string id = side + std::to_string(i); on(id) && find(id)->tone == Widget::Tone::Accent)
                                if (const int w = (1 + figure(id, " damage")) * 100 / std::max(1, (figure(id, " health") + blow - 1) / blow) + 1; w > most) most = w, push = id;
                    if (push.empty() && on("cover")) push = "cover";
                    if (push.empty() && on("hurry")) push = "hurry";
                } else if (on("roll")) push = "roll";
                else if (on("ride")) push = "ride", tune.clear(), played = 0;
                else if (const Widget* knife = find("knife")) {
                    const float x = knife->at.x + knife->at.w / 2, speed = (x - knifeWas) / (1.0f / kTicksPerSecond);
                    float to = 0;
                    for (int i = 0; i < 6; ++i)
                        if (const Widget* w = find("space " + std::to_string(i)); w && w->tone == Widget::Tone::Accent) to = w->at.x + w->at.w / 2;
                    knifeWas = x;
                    if (on("stab")) {
                        const float in = speed != 0 ? (to - x) / speed : -1;
                        if (due < 0 && in > 0 && in < 0.15f && s.time() > ready) due = s.time() + double(in + shaky(strolls));
                        if (due >= 0 && s.time() >= due) push = "stab", due = -1, ready = s.time() + 0.25;
                    }
                } else if (find("note 0")) {
                    int lit = -1;
                    for (int i = 0; i < 4; ++i)
                        if (const Widget* w = find("note " + std::to_string(i)); w && w->tone == Widget::Tone::Accent) lit = i;
                    const bool mine = on("note 0") && on("note 1");
                    if (!mine && !on("begin")) {
                        if (lit >= 0 && lit != seen) tune.push_back(lit);
                    } else if (mine && played < tune.size() && s.time() > before2 + 0.35) push = "note " + std::to_string(tune[played++]), before2 = s.time();
                    seen = mine ? -1 : lit;
                }
                if (push.empty() && on("begin")) {
                    if (began >= games) break;
                    push = "begin", ++began, tune.clear(), played = 0;
                } else if (push.empty() && find("begin")) break;  // no money left
                if (!push.empty()) s.pressOn(table, push), ++moves;
                s.step({});
            }
            std::printf("%8.2f  played %d times with %d moves, money %d to %d\n", s.time(), began, moves, had, s.game->inventory().count("inventory/currency/currency_unit"));
            for (const auto& [what, n] : ends) std::printf("          %3d x %s\n", n, what.c_str());
        } else if (c == "trade") {
            // By the buttons, as a person: one of everything, and then all that can be sold.
            Screen* const shop = s.game->screen();
            if (!shop) {
                fail("trade: no shop is open");
                continue;
            }
            const auto page = [&] { return shop->page({874, 402}); };
            const auto isOn = [&](const char* id) {
                const Page p = page();
                return std::any_of(p.widgets.begin(), p.widgets.end(), [&](const Widget& w) { return w.id == id && w.enabled; });
            };
            const auto rows = [&](const char* tab) {
                page(), s.pressOn(*shop, tab);
                std::vector<Widget> out;
                for (Widget& w : page().widgets)
                    if (w.kind == Widget::Kind::Row) out.push_back(std::move(w));
                return out;
            };
            const auto have = [&](const std::string& item) { return s.game->inventory().count(item); };
            // Paid in both kinds of money; a lot of the one is not the other.
            const auto funds = [&] { return std::pair(have(kDollars), have(kCertificates)); };
            std::map<std::string, double> cost;  // of one
            for (const Widget& row : rows("buy")) {
                const auto before = funds();
                const int had = have(row.id);
                page(), s.pressOn(*shop, row.id);
                const bool can = isOn("do buy");
                if (can) page(), s.pressOn(*shop, "do buy");
                const auto now = funds();
                const int got = have(row.id) - had, dollars = before.first - now.first, certificates = before.second - now.second;
                std::printf("  buys %-60s %4d for %d and %d, %s%s\n", row.id.c_str(), got, dollars, certificates, row.side.c_str(), can ? "" : " (off)");
                if (row.text.empty() || row.picture.empty()) fail("trade " + row.id + ": no name or picture");
                if (can && (got <= 0 || (row.side == "free" ? dollars || certificates : (dollars > 0) == (certificates > 0)))) fail("trade " + row.id + ": bought for nothing, or got nothing");
                if (can && got > 0 && certificates == 0) cost[row.id] = double(dollars) / got;
            }
            for (const Widget& row : rows("sell")) {
                const auto before = funds();
                const int had = have(row.id);
                page(), s.pressOn(*shop, row.id), page(), s.pressOn(*shop, "do sell");
                const int gone = had - have(row.id), dollars = funds().first - before.first;
                std::printf("  sells %-59s %4d for %d\n", row.id.c_str(), gone, dollars);
                if (gone <= 0 || dollars <= 0) fail("trade " + row.id + ": nothing for it, or it is still there");
                if (const auto it = cost.find(row.id); it != cost.end() && dollars > it->second * gone + 0.01) fail("trade " + row.id + ": sells for more than it costs");
            }
        } else if (c == "outfit" || c == "shops") {
            if (c == "shops" && !s.person) continue;  // the short way through the first hour stays as it is
            const auto have = [&](const std::string& item) { return s.game->inventory().count(item); };
            if (have("inventory/recipes/bandages") > 0 && !s.game->screen()) {
                s.game->openWorkbench();
                if (Screen* const bench = s.game->screen()) {
                    const int had = have(kBandages);
                    const auto press = [&](const char* id) { bench->page({874, 402}), s.pressOn(*bench, id); };
                    press("make"), press("inventory/recipes/bandages");
                    for (int n = 0, last = -1; n < 20 && have(kBandages) < 10 && have(kBandages) != last; ++n) last = have(kBandages), press("do make");
                    s.step({}), press("close");
                    std::printf("%8.2f  makes %d bandages\n", s.time(), have(kBandages) - had);
                }
                run(0.3f, {});
            }
            if (s.person && have("inventory/recipes/emp_grenade") > 0 && have("throwable/grenade/emp") < 6 && !s.game->screen()) {
                s.game->openWorkbench();
                if (Screen* const bench = s.game->screen()) {
                    const int had = have("throwable/grenade/emp");
                    for (const char* id : {"make", "inventory/recipes/emp_grenade", "do make", "do make"}) bench->page({874, 402}), s.pressOn(*bench, id);
                    s.step({}), s.pressOn(*bench, "close");
                    if (have("throwable/grenade/emp") > had) std::printf("%8.2f  makes %d EMP grenades\n", s.time(), have("throwable/grenade/emp") - had);
                }
                run(0.3f, {});
            }
            // Not again with an empty purse.
            const int money = have(kDollars);
            // Out in the open the merchants are far away, and one gets lost on the way to them on foot.
            if (money < spent + 60 || !s.game->assets().roads.empty()) continue;
            std::vector<std::string> more;
            for (const Entity& e : s.game->world().entities()) {
                const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
                if (!e.present() || e.className != "idAI2" || talks.empty()) continue;
                if (const Merchant m = readMerchant(e.fields); m.empty() || m.vehicles) continue;
                for (const char* w : {"try", "visit", "", "120", "try", "talk", "60", "stockup", "close"}) more.push_back(*w ? w : talks);
            }
            if (!more.empty()) spent = money;
            todo.insert(todo.begin() + std::ptrdiff_t(at), more.begin(), more.end());
        } else if (c == "stockup") {
            if (s.ledger) s.account();
            Screen* const shop = s.game->screen();
            if (!shop) {
                std::printf("  stockup: no shop is open\n");
                continue;
            }
            const auto have = [&](const std::string& item) { return s.game->inventory().count(item); };
            const auto rows = [&](const char* tab) {
                shop->page({874, 402}), s.pressOn(*shop, tab);
                std::vector<std::string> out;
                for (const Widget& w : shop->page({874, 402}).widgets)
                    if (w.kind == Widget::Kind::Row) out.push_back(w.id);
                return out;
            };
            const auto act = [&](const char* tab, const std::string& item, const char* what) {
                shop->page({874, 402}), s.pressOn(*shop, tab), shop->page({874, 402}), s.pressOn(*shop, item), shop->page({874, 402}), s.pressOn(*shop, what);
            };
            // Things that are of no other use, and that nobody waits for.
            const int before = have(kDollars);
            const auto wanted = [&](const std::string& item) {
                for (const auto& [job, state] : s.game->world().jobs().states())
                    if (const Field* d = state == JobState::Accepted ? s.assets.decls->find("job", job) : nullptr)
                        for (const Field* f : d->list("edit.completion"))
                            if (sameName(f->text("inventoryDecl"), item)) return true;
                return false;
            };
            for (const std::string& item : rows("sell"))
                for (int n = wanted(item) ? 0 : have(item), last = n + 1; item.compare(0, 19, "inventory/sellable/") == 0 && n > 0 && n < last; n = have(item)) last = n, act("sell", item, "do sell");
            std::printf("  stockup: sold for %d, money %d\n", have(kDollars) - before, have(kDollars));
            // The gun that most of the rounds in the bag are for, or any that fires by itself if there is none yet.
            const std::vector<std::string> goods = rows("buy");
            const auto gunOf = [&](const std::string& item, WeaponDef& d) { return item.compare(0, 7, "weapon/") == 0 && readWeapon(*s.assets.decls, item, d) && !d.melee; };
            const auto price = [&](const std::string& item, Goods& g) { return readGoods(*s.assets.decls, item, g) && g.price > 0 && g.price <= have(kDollars); };
            const auto owned = [&](const std::string& item) {
                const std::vector<Inventory::Weapon> all = s.game->inventory().weapons();
                return std::any_of(all.begin(), all.end(), [&](const Inventory::Weapon& w) { return sameName(w.name, item); });
            };
            const auto rounds = [&](const WeaponDef& d) { return roundsFor(d, have); };
            const auto automatic = [&] {
                for (const Inventory::Weapon& w : s.game->inventory().weapons())
                    if (WeaponDef d; readWeapon(*s.assets.decls, w.name, d) && !d.melee && d.hitscan && d.interval < 0.2f) return true;
                return false;
            };
            constexpr int kPlenty = 300;  // rounds
            std::string best;
            int most = automatic() ? 60 : -1;
            for (const std::string& item : goods)
                if (WeaponDef d; gunOf(item, d) && !owned(item))
                    if (Goods g; price(item, g) && g.price + (rounds(d) >= kPlenty ? 0 : 60) <= have(kDollars) && rounds(d) > most) most = rounds(d), best = item;
            if (!best.empty()) act("buy", best, "do buy"), std::printf("  stockup: buys %s, %d rounds were there, money %d\n", best.c_str(), most, have(kDollars));
            // A person who has hundreds of rounds for a gun that is on sale in this town saves up for it, and buys nothing but bandages before.
            const auto savesFor = [&](const std::string& item) {
                WeaponDef d;
                Goods g;
                return gunOf(item, d) && !owned(item) && rounds(d) >= kPlenty && readGoods(*s.assets.decls, item, g) && g.price > 0;
            };
            if (const auto gun = std::find_if(goods.begin(), goods.end(), savesFor); s.person && gun != goods.end()) savedFor = *gun;
            if (!savedFor.empty() && owned(savedFor)) savedFor.clear();
            const bool saves = !savedFor.empty();
            // Then a little of everything, in turn, till a few coins are left.
            int keep = 40, times = 1;
            const auto fill = [&](const std::string& item, int upTo) {
                Goods g;
                if (std::find(goods.begin(), goods.end(), item) == goods.end() || have(item) >= upTo || !price(item, g) || have(kDollars) - g.price < keep) return false;
                const int had = have(item);
                act("buy", item, "do buy");
                return have(item) > had;
            };
            while (saves && fill(kBandages, 5)) {}
            if (saves) std::printf("  stockup: saves up for a gun\n");
            for (bool more = true; !saves && (more || times == 1);) {
                if (!more) keep = 300, times = 3;  // rich enough for more of the same
                more = fill(kBandages, 10);
                for (const char* w : {"throwable/wingstick", "throwable/grenade/highexplosive"}) more |= fill(w, times * 5);
                for (const Inventory::Weapon& w : s.game->inventory().weapons())
                    if (WeaponDef d; readWeapon(*s.assets.decls, w.name, d) && !d.melee && !d.loads.empty()) more |= fill(d.loads.front().ammo, times * (d.interval < 0.2f ? 240 : d.hitscan && d.pellets == 1 && d.damage > 60 ? 20 : 60));
            }
            spent = have(kDollars);
            if (s.ledger) s.account();
            std::printf("  stockup: money %d, bandages %d\n", spent, have(kBandages));
        } else if (c == "bench") {
            // Everything that there is a schematic for, once, at the workbench.
            s.game->openWorkbench();
            Screen* const bench = s.game->screen();
            if (!bench) {
                fail("bench: it does not open");
                continue;
            }
            const auto page = [&] { return bench->page({874, 402}); };
            page(), s.pressOn(*bench, "make");
            if (at < todo.size() && todo[at].find("/recipes/") != std::string::npos) {
                const std::string what = word();
                Recipe r;
                int left = int(number(1));
                if (!readRecipe(*s.assets.decls, what, r)) left = 0;
                const int had = s.game->inventory().count(r.makes);
                for (; left > 0; --left) {
                    const int now = s.game->inventory().count(r.makes);
                    page(), s.pressOn(*bench, what), page(), s.pressOn(*bench, "do make");
                    s.step({});  // what was made is counted a moment later
                    if (s.game->inventory().count(r.makes) <= now) break;
                }
                std::printf("  made %d %s, %d times too few\n", s.game->inventory().count(r.makes) - had, r.makes.c_str(), left);
                if (left > 0 || r.makes.empty()) fail("bench " + what);
                continue;
            }
            const Page all = page();
            for (const Widget& row : all.widgets) {
                if (row.kind != Widget::Kind::Row) continue;
                Recipe r;
                if (!readRecipe(*s.assets.decls, row.id, r)) continue;
                const int had = s.game->inventory().count(r.makes);
                page(), s.pressOn(*bench, row.id), page(), s.pressOn(*bench, "do make");
                s.step({});
                const int got = s.game->inventory().count(r.makes) - had;
                std::printf("  makes %-50s %3d of \"%s\", %s\n", r.makes.c_str(), got, row.text.c_str(), row.side.c_str());
                if (row.text.empty() || row.picture.empty()) fail("bench " + row.id + ": no name or picture");
                if (got <= 0) fail("bench " + row.id + ": made nothing");
            }
        } else if (c == "page") {
            if (Screen* screen = s.game->screen()) {
                for (const Widget& w : screen->page({874, 402}).widgets)
                    if (!w.text.empty() || !w.id.empty()) std::printf("  [%s] %s %s %s%s\n", w.id.c_str(), w.text.c_str(), w.detail.c_str(), w.side.c_str(), w.enabled ? "" : " (off)");
            } else {
                std::printf("  nothing is open\n");
            }
        } else if (c == "reach") {
            Screen* screen = s.game->screen();
            if (!screen) fail("reach: nothing is open");
            // The small phone, the large one and the tablet.
            for (const ScreenSize& size : {ScreenSize{667, 375, 0, 0, 0, 0}, ScreenSize{932, 430, 59, 0, 59, 21}, ScreenSize{1180, 820, 0, 24, 0, 20}})
                for (const std::string& id : screen ? outOfReach(*screen, size) : std::vector<std::string>{}) fail("reach " + id);
        } else if (c == "weapon") {
            const std::string name = word();
            if (name == "next") press(&GameInput::nextWeapon);
            else if (!s.game->selectWeapon(name)) fail("weapon " + name);
            run(1.3f, {});
        } else if (c == "throwable") {
            const std::string name = word();
            for (int i = 0; i < 9 && s.game->inventory().throwable() != name; ++i) press(&GameInput::nextThrowable);
            if (s.game->inventory().throwable() != name) fail("throwable " + name);
        } else if (c == "near") {
            const std::string name = word();
            const float distance = number(150);
            const Entity* e = s.game->world().find(name);
            if (!e) {
                fail("near " + name);
                continue;
            }
            // In front of it, or as close to that as it can be seen from.
            const Vec3 middle = e->origin + Vec3{0, 0, 60};
            for (int i = 0; i < 48; ++i) {
                const float turn = radians(15.0f) * float((i % 24 + 1) / 2) * (i % 2 ? 1.0f : -1.0f), away = i < 24 ? distance : distance * 0.6f;
                const Vec3 front = Axis::fromAngles(0, turn * 180 / kPi, 0).toWorld(e->axis.x);
                Vec3 at = e->origin + front * away, top = middle;
                TraceHit up, down;
                if (s.game->solids().trace(top, top + Vec3{0, 0, 400}, kShotContents, up)) top = up.position - Vec3{0, 0, 10};
                else top.z += 400;
                top.x = at.x, top.y = at.y;
                if (s.game->solids().trace(top, top - Vec3{0, 0, 2000}, kShotContents, down)) at = down.position + Vec3{0, 0, 4};
                if (i < 47 && !s.game->solids().sees(at + Vec3{0, 0, 72}, middle)) continue;
                s.game->placePlayer(at, std::atan2(-front.y, -front.x));
                break;
            }
        } else if (c == "bring") {
            // Somebody to where the player is, at some distance on the same floor.
            const std::string name = word();
            const float distance = number(400);
            const Entity* e = s.game->world().find(name);
            const Vec3 from = s.game->playerFeet();
            Vec3 best;
            float far = 0;
            for (int i = 0; e && i < 16; ++i) {
                const float a = s.game->yaw() + float(i % 2 ? i + 1 : -i) / 2 * kPi / 8;
                const Vec3 to = s.game->assets().nav.walkStraight(from, from + Vec3{std::cos(a), std::sin(a), 0} * distance).end;
                if (const float d = length(to - from); d > far + 20) far = d, best = to;
            }
            if (far < 100) {
                fail("bring " + name);
                continue;
            }
            const EntityId id = e->id;
            const float yaw = std::atan2(from.y - best.y, from.x - best.x);
            s.game->world().setTransform(id, best + Vec3{0, 0, 6}, Axis::fromAngles(0, yaw * 180 / kPi, 0));
            if (Entity* self = s.game->world().get(id)) self->bindParent = kNoEntity;
            s.game->world().setHidden(id, true), s.game->world().setHidden(id, false);
            run(0.1f, {});
            s.game->placePlayer(from + Vec3{0, 0, 4}, yaw + kPi);
            if (Bandit* b = s.game->banditAt(id)) b->hear(*s.game, from);
            std::printf("%8.2f  met from %.0f\n", s.time(), double(far));
        } else if (c == "meet") {
            // On its own floor, with a free way between, wherever that is.
            const std::string name = word();
            const float distance = number(400);
            const Entity* e = s.game->world().find(name);
            const NavMesh& nav = s.game->assets().nav;
            Vec3 best;
            float far = 0;
            // Some ledges have a floor for enemies only.
            const auto holds = [&](Vec3 p) {
                TraceHit h;
                return s.game->solids().trace(p + Vec3{0, 0, 40}, p - Vec3{0, 0, 40}, kContentsSolid | kContentsPlayerClip, h);
            };
            for (int i = 0; e && i < 16; ++i) {
                const float a = std::atan2(e->axis.x.y, e->axis.x.x) + float(i % 2 ? i + 1 : -i) / 2 * kPi / 8;
                const Vec3 to = nav.walkStraight(e->origin, e->origin + Vec3{std::cos(a), std::sin(a), 0} * distance).end;
                if (const float d = length(to - e->origin); d > far + 20 && holds(to)) far = d, best = to;
            }
            // It stands on a ledge of its own: from wherever one sees it, at about that distance.
            for (int i = 0; e && far < 100 && i < 400; ++i) {
                const float a = float(i) * 2.4f, d = distance * (1 + 0.1f * float(i / 16));
                for (const float up : {0.0f, -150.0f, -350.0f, 150.0f, -550.0f})
                    if (const auto at = nav.nearest(e->origin + Vec3{std::cos(a) * d, std::sin(a) * d, up}); at && far < 100 && holds(at.position) && s.game->solids().sees(at.position + Vec3{0, 0, 80}, e->origin + Vec3{0, 0, 70}))
                        best = at.position, far = length(best - e->origin);
            }
            if (far < 100) {
                fail("meet " + name);
                continue;
            }
            s.game->placePlayer(best + Vec3{0, 0, 6}, std::atan2(e->origin.y - best.y, e->origin.x - best.x));
            if (Bandit* b = s.game->banditAt(e->id)) b->hear(*s.game, best);
            std::printf("%8.2f  met from %.0f\n", s.time(), double(far));
        } else if (c == "trigger") {
            const std::string name = word();
            if (!s.game->world().find(name)) fail("trigger " + name + ": not there");
            s.game->world().activateByName(name, s.game->world().player());
        } else if (c == "tear") {
            const std::string name = word(), part = word();
            const Entity* e = s.game->world().find(name);
            Bandit* b = e ? s.game->banditAt(e->id) : nullptr;
            const HitBox* where = nullptr;
            if (b && b->model())
                for (const HitBox& h : b->model()->hitBoxes)
                    if (h.damageGroup == part) where = &h;
            if (!b || (!where && part != "all")) fail("tear " + name);
            else s.game->strikeBody(*b, where, 1000, b->chest(), normalize(b->chest() - s.game->playerEye()), s.game->world().player(), where ? kHarmHealth | kHarmDismembers | kHarmBeheads : kHarmHealth | kHarmGibs), s.step({});
        } else if (c == "hurt") {
            const std::string name = word();
            const Entity* const e = s.game->world().find(name);
            const float amount = number(0);
            if (!e || !e->actor) fail("hurt " + name + ": not there");
            else s.game->world().damage(e->id, amount, kNoEntity);
        } else if (c == "place") {
            const float x = number(0), y = number(0), z = number(0);
            s.game->placePlayer({x, y, z}, radians(number(0)));
        } else if (c == "go" || c == "run" || c == "touch") {
            const std::string name = word();
            const float limit = number(120);
            Vec3 p;
            if (!place(name, p)) {
                fail(c + " " + name + ": no such place");
                continue;
            }
            double end = s.time() + double(limit);
            auto there = [&] {
                if (c != "touch") return s.bot->arrived(p);
                for (const Entity& e : s.game->world().entities())
                    if (sameName(e.name, name) && e.clip) {
                        const Vec3 f = s.game->playerFeet();
                        return !e.present() || e.clip->touches(e.origin, e.axis, {f - Vec3{16, 16, 0}, f + Vec3{16, 16, 88}});
                    }
                return s.bot->arrived(p);
            };
            for (int lives = 9; !there() && before(end);) s.step(s.bot->toward(p, c != "run")), again(end, limit, lives);
            s.step({});
            if (!there()) fail(c + " " + name + (s.bot->noWay() ? ": no way there" : ": did not arrive")), s.state();
        } else if (c == "stroll") {
            const double end = s.time() + double(number(60));
            const auto dice = [&](int n) { return int(strolls() % uint32_t(n)); };
            while (before(end)) {
                if (!s.game->playerAlive() || s.game->phase() != Game::Phase::Playing) {
                    run(0.5f, {});
                    continue;
                }
                GameInput in;
                const Vec3 from = s.game->playerFeet();
                if (s.game->driving() && dice(3) == 0) {
                    press(&GameInput::use), run(0.5f, {});
                } else if (s.game->driving() || dice(3) == 0) {
                    // Off without looking where that ends.
                    in.forward = 1, in.right = s.game->driving() ? 0.5f * float(dice(3) - 1) : 0;
                    GameInput turn;
                    turn.yaw = radians(float(dice(360))), s.step(turn);
                    const bool leaps = !s.game->driving() && dice(2) == 0;
                    for (int n = 0, all = (2 + dice(5)) * kTicksPerSecond; n < all && before(end) && s.game->playerAlive(); ++n) in.jump = leaps && n % 50 == 0, s.step(in);
                } else {
                    // Where a thing of the level is, there one mostly gets.
                    std::vector<Vec3> places;
                    for (const Entity& e : s.game->world().entities())
                        if (const float d = length(e.origin - from); e.present() && d > 300 && d < 4000) places.push_back(e.origin);
                    if (places.empty()) {
                        run(1, {});
                        continue;
                    }
                    const Vec3 to = places[size_t(dice(int(places.size())))];
                    int lost = 0;
                    for (const double until = std::min(end, s.time() + 25); before(until) && !s.bot->arrived(to, 80) && s.game->playerAlive() && lost < 60;) s.step(s.bot->toward(to)), lost = s.bot->noWay() ? lost + 1 : 0;
                }
            }
            const Vec3 p = s.game->playerFeet();
            std::printf("%8.2f  strolled to (%.0f %.0f %.0f)\n", s.time(), double(p.x), double(p.y), double(p.z));
        } else if (c == "wander") {
            const int count = int(number(1));
            const double limit = double(number(300));
            const auto dice = [&](int n) { return int(strolls() % uint32_t(n)); };
            const auto playing = [&] { return s.game->playerAlive() && !s.game->leaving() && !s.game->screen(); };
            const Vec3 begin = s.game->playerFeet();
            float walked = 0;
            const bool open = !s.assets.roads.empty() || s.assets.nav.empty();
            // On foot by the ways of the level; false if there is none.
            const auto walks = [&](Vec3 to, double seconds) {
                for (const double till = s.time() + seconds; before(till) && playing() && !s.bot->arrived(to, 60);) {
                    const Vec3 was = s.game->playerFeet();
                    s.step(open ? s.bot->straight(to) : s.bot->toward(to));
                    walked += length(s.game->playerFeet() - was);
                }
                return s.bot->arrived(to, 60);
            };
            for (int n = 0; n < count && playing(); ++n) {
                const Vec3 from = s.game->playerFeet();
                Vec3 to = from;
                bool there = false;
                if (open) {
                    // Mostly the vehicle is near, and he goes for a drive.
                    if (!s.game->driving() && s.game->car() && dice(3) && length(s.game->car()->vehicle.position() - from) < 1200) {
                        const Vec3 car = s.game->car()->vehicle.position();
                        for (const double till = s.time() + 15; before(till) && playing() && !s.bot->arrived(car, 130);) s.step(s.bot->straight(car));
                        press(&GameInput::use), run(1.5f, {});
                    }
                    if (s.game->driving())
                        if (const std::vector<Vec3> spots = roadsNear(from, 1500, 12000); !spots.empty()) {
                            const Vec3 by = spots[size_t(dice(int(spots.size())))];
                            driveTo(by, s.time() + 90, 15);
                            std::printf("%8.2f  drove towards (%.0f %.0f %.0f)\n", s.time(), double(by.x), double(by.y), double(by.z));
                            if (dice(2) && playing()) press(&GameInput::use), run(1.5f, {});
                        }
                    if (!s.game->driving() && playing()) {
                        const auto trace = [&](Vec3 a, Vec3 b, TraceHit& hit) { return s.game->solids().trace(a, b, kContentsSolid | kContentsPlayerClip, hit); };
                        for (int tries = 0; tries < 60 && !there; ++tries) {
                            const float turn = radians(float(dice(360))), far = float(300 + dice(1500));
                            to = s.game->playerFeet() + Vec3{std::cos(turn), std::sin(turn), 0} * far;
                            there = walksTo(trace, s.game->playerFeet(), to);
                        }
                        there = there && walks(to, 40);
                    }
                } else {
                    // Any place of the floor to which there is a way now, with every door as it is.
                    const std::vector<Aabb> boxes = s.game->solids().obstacles(Mover::Player);
                    NavOptions now;
                    now.maxDrop = 200, now.obstacles = boxes.data(), now.obstacleCount = boxes.size();
                    NavScratch scratch;
                    NavPath path;
                    const NavHit floor = s.assets.nav.nearest(from, 120);
                    const std::vector<bool> reach = floor ? s.assets.nav.reach(floor.area, now) : std::vector<bool>();
                    bool found = false;
                    for (int tries = 0; tries < 200 && !found && !reach.empty(); ++tries) {
                        const uint32_t area = uint32_t(dice(int(reach.size())));
                        if (!area || !reach[area] || !s.assets.nav.cornerCount(area)) continue;
                        to = {};
                        for (size_t i = 0; i < s.assets.nav.cornerCount(area); ++i) to = to + s.assets.nav.corner(area, i) * (1 / float(s.assets.nav.cornerCount(area)));
                        found = length(to - from) > 250 && s.assets.nav.findPath(from, to, now, scratch, path) && path.complete && path.length() < 8000;
                    }
                    if (!found) std::printf("%8.2f  nowhere to wander to\n", s.time());
                    else there = walks(to, 20 + double(path.length()) / 100);
                }
                const Vec3 p = s.game->playerFeet();
                std::printf("%8.2f  wandered to (%.0f %.0f %.0f)%s, stands at (%.0f %.0f %.0f)\n", s.time(), double(to.x), double(to.y), double(to.z), there ? "" : ", not there", double(p.x), double(p.y), double(p.z));
                run(float(2 + dice(9)), {});
            }
            if (dice(3) == 0 && playing()) {
                const bool back = s.game->driving() ? (driveTo(begin, s.time() + 90, 15), true) : walks(begin, 60);
                std::printf("%8.2f  %s where it began\n", s.time(), back ? "back" : "not back");
            }
            std::printf("%8.2f  WANDERED %.0f m\n", s.time(), double(walked) / 39.37), s.state();
            s.wandered = s.steps, s.wanderedLimit = limit;
        } else if (c == "afoot") {
            const float limit = number(300);
            const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
            if (!o.hasPlace) {
                fail("afoot: nowhere to go");
                continue;
            }
            for (int n = 0; n < 20 && s.game->driving(); ++n) press(&GameInput::use), run(0.3f, {});
            const float all = length(o.place - s.game->playerFeet());
            float least = all;
            double end = s.time() + double(limit), nearer = s.time();
            // In the open country along the road, where nobody has laid out ways for walkers.
            std::vector<RoadPoint> road;
            size_t next = 0;
            double planned = -99;
            while (before(end) && !s.bot->arrived(o.place) && s.time() - nearer < 25) {
                const Vec3 feet = s.game->playerFeet();
                if (s.bot->noWay() && s.time() - planned > 20) road = s.assets.roads.route(feet, o.place, RoadNetwork::Use::Drive), next = 0, planned = s.time();
                while (next < road.size() && length(Vec3{road[next].position.x - feet.x, road[next].position.y - feet.y, 0}) < 100) ++next, nearer = s.time();
                s.step(next < road.size() && !s.bot->nearest(true) ? s.bot->straight(road[next].position) : s.bot->toward(o.place));
                if (s.bot->busy() || s.bot->nearest(true) || !s.game->playerAlive()) nearer += 0.8 / kTicksPerSecond;
                if (const float d = length(o.place - s.game->playerFeet()); d < least - 50) least = d, nearer = s.time();
            }
            std::printf("%8.2f  afoot: %.0f of %.0f m left\n", s.time(), double(length(o.place - s.game->playerFeet())) / 39.37, double(all) / 39.37);
        } else if (c == "hunt") {
            const float limit = number(120);
            double end = s.time() + double(limit);
            Bandit* b;
            double reachable = s.time();
            int lives = 9;
            while ((b = s.bot->nearest(false)) && before(end) && s.time() - reachable < 6) {
                const double was = s.time();
                s.step(s.bot->toward(b->feet()));
                if (s.time() <= was) {
                    // Something has stopped the game, and nobody here goes on with it.
                    fail(std::string("hunt: the game waits") + (s.game->screen() ? ", a screen is open" : ""));
                    s.state();
                    break;
                }
                again(end, limit, lives);
                if (!s.bot->noWay()) reachable = s.time();
            }
            if (s.thrifty) gather(700, 40);
            if (s.bot->nearest(false)) std::printf("%8.2f  hunt: someone is left\n", s.time());
        } else if (c == "gather") {
            const float within = number(700);
            gather(within, number(40));
        } else if (c == "shoot") {
            const std::string name = word();
            Vec3 p;
            const bool known = place(name, p);
            // The middle of what minds a hit.
            if (const Entity* e = s.game->world().find(name); known && e && e->target) p = e->target->bounds(e->origin, e->axis).center();
            s.waitingFor = word();
            int rounds = int(number(60));
            if (!known) rounds = 0;
            Vec3 stand = s.game->playerFeet();
            if (Vec3 at = p, from; known && !s.game->solids().sees(s.game->playerEye(), p) && s.bot->sightOf(at, from)) stand = from, std::printf("          %s is seen from %.0f %.0f %.0f\n", name.c_str(), double(from.x), double(from.y), double(from.z));
            const double end = s.time() + 60;
            for (float pause = 0; rounds > 0 && !s.waitingFor.empty() && (s.thrifty || s.game->playerAlive()) && !s.game->screen() && !s.game->leaving() && s.time() < end; pause -= 1.0f / kTicksPerSecond) {
                // First whoever shoots, and after dying the way back.
                if (s.thrifty && (!s.game->playerAlive() || s.bot->flees() || s.bot->nearest(true) || !s.bot->arrived(stand, 45))) {
                    s.step(s.bot->toward(stand));
                    continue;
                }
                GameInput in = s.bot->look(p);
                const HudState hud = s.game->hud();
                in.aim = true;
                if (!s.bot->rearm(in)) break;
                in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
                if (pause <= 0 && hud.clip > 0 && !hud.reloading && std::fabs(in.yaw) < 0.005f && std::fabs(in.pitch) < 0.005f) in.fire = true, pause = 0.4f, --rounds;
                s.step(in);
            }
            if (!s.waitingFor.empty()) fail("shoot " + name), s.state();
            s.waitingFor.clear();
        } else if (c == "round") {
            // Until a screen stops the game, dead or alive.
            const double end = s.time() + double(number(180));
            while (!s.game->screen() && s.time() < end && !s.game->leaving()) {
                const Bandit* b = s.bot->nearest(false);
                s.step(b ? s.bot->toward(b->feet()) : s.bot->stay());
            }
            if (!s.game->screen()) fail("round: not over");
        } else if (c == "hears") {
            s.hears();
        } else if (c == "listen") {
            s.listen();
        } else if (c == "foe") {
            const double end = s.time() + double(number(60));
            for (HudState h = s.game->hud(); !h.foe.empty() && s.time() < end; h = s.game->hud()) s.step(s.bot->foe(h));
        } else if (c == "break") {
            const std::string name = word();
            const double end = s.time() + double(number(40));
            const auto there = [&] { const Entity* e = s.game->world().find(name); return e && e->present(); };
            Vec3 at, from;
            if (!place(name, at) || !there() || !s.bot->sightOf(at, from)) {
                fail("break " + name + ": it is not to be seen from anywhere");
                continue;
            }
            std::printf("%8.2f  %s is seen from %.0f %.0f %.0f\n", s.time(), name.c_str(), double(from.x), double(from.y), double(from.z));
            while (there() && s.time() < end) s.step(s.bot->shootAt(at, from));
            if (there()) fail("break " + name), s.state();
        } else if (c == "hold") {
            const double end = s.time() + double(number(5));
            while (before(end)) s.step(s.bot->stay());
        } else if (c == "snipe") {
            const double end = s.time() + double(number(30));
            const std::string far = "weapon/rifle", close = "weapon/regimeshotgun";
            const JobTrip* trip = s.campaign ? s.campaign->story().trip() : nullptr;
            const std::string job = trip ? trip->job : "";
            double busy = 0;
            bool pressed = false, first = true;
            s.atStand = true;
            while (before(end) && !(trip && s.game->story()->jobs().state(job) != JobState::Accepted)) {
                // Whoever has come up to the stand is a matter for another weapon.
                const Bandit* b = s.bot->nearest(true);
                const bool near = b && length(b->feet() - s.game->playerFeet()) < 500 && s.game->inventory().count(close);
                // He may have come with another in his hands.
                if ((near != pressed || first) && s.time() > busy) first = false, pressed = near, busy = s.time() + 2, s.game->selectWeapon(near ? close : far);
                s.step(pressed ? s.bot->stay() : s.bot->fromStand());
            }
            s.atStand = false;
        } else if (c == "shot") {
            s.shot(word());
        } else if (c == "flicker") {
            const std::string name = word();
            s.flicker(name, double(number(10)));
        } else if (c == "sweep") {
            const std::string name = word();
            const float every = number(400);
            const int first = int(number(0)), count = int(number(100000));
            sweep(s, name, every, first, count);
        } else if (c == "arrows") {
            arrows(s, std::max(100.0f, number(400)));
        } else if (c == "madeout") {
            const std::string name = word(), places = word();
            const auto said = [&](const char* what) { return at < todo.size() && todo[at] == what ? ++at, true : false; };
            const bool foes = said("foes"), all = said("all");
            MadeOut check(*s.game, [&](const GameView& v, ViewMode m) { return s.look(v, m); });
            if (all) {
                check.everything();
                for (int i = 0; i < 40; ++i) s.step({});
            }
            check.run(name, places, s.out, foes);
        } else if (c == "shotof") {
            const std::string who = word(), name = word();
            const float angle = radians(number(30)), distance = number(170);
            const Entity* e = s.game->world().find(who);
            if (!e) {
                fail("shotof " + who);
                continue;
            }
            GameView v;
            const float yaw = std::atan2(e->axis.x.y, e->axis.x.x) + angle;
            v.eye = e->origin + Vec3{std::cos(yaw) * distance, std::sin(yaw) * distance, 75};
            v.yaw = yaw + kPi, v.pitch = -0.12f;
            s.shot(name, &v);
        } else if (c == "ark" || c == "loop" || c == "story" || c == "town" || c == "hideout") {
            std::vector<std::string> more;
            const auto add = [&](const auto& list) { more.insert(more.end(), std::begin(list), std::end(list)); };
            if (c != "hideout") {
                if (!s.campaign) {
                    fail(c + ": only in the campaign");
                    continue;
                }
                if (c == "ark") add(kArk), fromArk = true;
                else if (c == "loop") more.assign(std::begin(kLoop) + (fromArk ? 5 : 0), std::end(kLoop));  // who brought the player there also has the job
                else if (c == "story") add(kStory);
                else add(kTown);
            } else {
                add(kHideout);
                for (const char* t : kHideoutFights)
                    for (const char* w : {"touch", "", "80", "hunt", "60"}) more.push_back(*w ? w : std::string("game_triggers_trigger_") + t);
                add(kHideoutEnd);
            }
            todo.insert(todo.begin() + std::ptrdiff_t(at), more.begin(), more.end());
        } else if (c == "answer") {
            if (!s.game->people() || !s.game->people()->offer()) fail("answer: nobody asks");
            // "story": yes to the main story only.
            const std::string how = word();
            const auto* const asks = s.game->people() ? s.game->people()->offer() : nullptr;
            const Field* const job = asks && how == "story" ? s.game->assets().decls->find("job", asks->job) : nullptr;
            press(how == "yes" || (job && job->text("edit.jobType") == "JOBTYPE_REQUIRED") ? &GameInput::accept : &GameInput::decline);
        } else if (c == "agree") {
            if (s.game->people() && s.game->people()->offer()) press(&GameInput::accept);
        } else if (c == "talk") {
            fends(20);
            const double end = s.time() + double(number(60));
            People* people = s.game->people();
            // Turn to whoever the arrow led to; with something between them, a few more steps along it.
            run(0.5f, {});
            for (int n = 0; n < 240 && people && people->usable() == kNoEntity && !people->offer() && people->subtitle().text.empty() && s.game->hud().way && !s.game->driving(); ++n) along(false);
            if (people && people->usable() == kNoEntity && !people->offer() && people->subtitle().text.empty()) {
                EntityId who = kNoEntity;
                float best = 500;
                for (const Entity& e : s.game->world().entities())
                    if (Person* p = e.present() ? people->find(e.id) : nullptr)
                        if (const float d = length(p->head() - s.game->playerEye()); d < best) best = d, who = e.id;
                for (int n = 0; who != kNoEntity && n < 300 && people->usable() == kNoEntity && people->find(who); ++n) s.step(best > 260 ? s.bot->look(people->find(who)->head()) : s.bot->meet(people->find(who)->head()));
            }
            // Who greets from the side has to be faced as well.
            if (people && people->usable() == kNoEntity && !people->offer()) {
                Person* who = nullptr;
                float best = 260;
                for (const Entity& e : s.game->world().entities())
                    if (Person* p = e.present() ? people->find(e.id) : nullptr)
                        if (const float d = length(p->head() - s.game->playerEye()); d < best) best = d, who = p;
                for (int n = 0; who && n < 60 && people->usable() == kNoEntity; ++n) s.step(s.bot->look(who->head()));
            }
            // And look at him, not past him.
            for (int n = 0; n < 40 && people && people->usable() != kNoEntity && people->find(people->usable()); ++n) s.step(s.bot->look(people->find(people->usable())->head()));
            // The first thing said may only be a greeting.
            int quiet = 0;
            bool spoke = false;
            while (people && !people->offer() && !s.game->screen() && before(end) && quiet < (spoke ? 3 : 6)) {
                // Of whoever stands there only he himself counts: a loudspeaker has its words shown as well.
                const Person* const who = people->find(people->usable());
                const bool talking = who ? who->talking() : !people->subtitle().text.empty();
                spoke |= talking, quiet = talking ? 0 : quiet + 1;
                if (!talking) fends(10);
                if (quiet == 2 || quiet == 5) press(&GameInput::use);
                run(0.55f, {});
            }
            if (!spoke && !s.game->screen() && !(people && people->offer())) fail("talk: nobody says anything"), s.state();
        } else if (c == "visit") {
            const std::string talks = word();
            const double end = s.time() + double(number(60));
            EntityId who = kNoEntity;
            for (const Entity& e : s.game->world().entities())
                if (e.present() && sameName(e.fields.text("aiEditable.interactions.playerInteraction"), talks)) who = e.id;
            People* people = s.game->people();
            // Who has nothing to say cannot be talked to, however one stands.
            const auto silent = [&] {
                const Field* d = s.assets.decls->find("aiplayerinteraction", talks);
                Story* const story = s.game->story();
                if (!d || !story) return true;
                Interactions all = readInteractions(*d);
                for (Interaction& i : all.list) i.name = lowerName(talks) + "#" + i.name;  // as People keeps what was heard
                return chooseTalk(all, s.game->world().jobs(), story->query(), story->heard()).what == TalkChoice::What::Nothing;
            };
            // Up to him, and where he does not answer, for he may have a wall at his back, around him.
            double since = -1, begun = s.time();
            float turn = 0;
            bool byPath = false;
            while (who != kNoEntity && people && people->usable() != who && before(end)) {
                const Vec3 head = people->find(who)->head(), d = head - s.game->playerEye();
                const double now = s.time();
                if (since < 0 && length(Vec3{d.x, d.y, 0}) > 95 && now - begun < 40) {
                    s.step(s.bot->meet(head));
                    // Up on a tower, say: by the paths of an open level.
                    if (!s.bot->noWay() || byPath) continue;
                    byPath = true;
                    std::vector<RoadPoint> way = s.assets.roads.route(s.game->playerFeet(), head - Vec3{0, 0, 70}, RoadNetwork::Use::Walk);
                    float whole = way.empty() ? 1e9f : length(way.front().position - s.game->playerFeet()) + length(way.back().position - head);
                    for (size_t i = 1; i < way.size(); ++i) whole += length(way[i].position - way[i - 1].position);
                    if (whole > 2500 + 2 * length(d)) way.clear();
                    for (const RoadPoint& r : way) {
                        const auto far = [&] { return length(Vec3{r.position.x - s.game->playerFeet().x, r.position.y - s.game->playerFeet().y, 0}); };
                        while (far() > 40 && before(end) && people->usable() != who) s.step(s.bot->straight(r.position));
                    }
                    continue;
                }
                if (since < 0) since = now;
                if (now - since > 5) since = now, turn += kPi / 4;
                const Vec3 beside = head + Vec3{110 * std::cos(turn), 110 * std::sin(turn), -70};
                s.step(now - since < 3.5 && !s.bot->arrived(beside, 25) ? s.bot->toward(beside, false) : s.bot->look(head));
            }
            if (who != kNoEntity && people && people->usable() != who && silent()) {
                std::printf("  %s has nothing (more) to say now\n", talks.c_str());
                continue;
            }
            // He may have been in view only while walking past.
            for (int n = 0; n < 60 && who != kNoEntity && people && people->find(who); ++n) s.step(s.bot->look(people->find(who)->head()));
            if (who == kNoEntity || !people || people->usable() != who) fail("visit " + talks), s.state();
        } else if (c == "foot") {
            // Finds a way with the player's own movement, walks it, and takes what lies there.
            const std::string name = word();
            const size_t most = size_t(number(100)) * 1000;
            const bool fine = number(0) > 0;
            Vec3 p;
            if (!place(name, p)) {
                fail("foot " + name + ": no such place");
                continue;
            }
            if (const Entity* e = s.game->world().find(name); (!e || !e->present()) && name.find(',') == std::string::npos) {
                fail("foot " + name + ": it is not there");
                continue;
            }
            const LevelSolids::Query solid(s.game->solids(), Mover::Player, s.game->world().player());
            OnFoot::Rules r;
            r.tuning.capsule.radius = 16, r.tuning.capsule.height = r.standHeight = 88, r.crouchHeight = 50;
            r.tuning.stepHeight = 20, r.tuning.gravity = 1066, r.tuning.walkSpeed = 200;
            if (fine) r.ways = 24, r.ticks = 5, r.cell = 8;
            OnFoot search(r, solid);
            // The game may differ from the plan, by somebody in the way for one: then a new one from where he is.
            bool found = false, there = false;
            for (int plans = 0; plans < 12 && !there; ++plans) {
                found = search.find(s.game->playerFeet(), p, [&](Vec3 feet) { return std::hypot(feet.x - p.x, feet.y - p.y) < 60 && p.z > feet.z - 40 && p.z < feet.z + 150; }, most);
                const Vec3 end = search.nearest();
                std::printf("%8.2f  foot %s: %s after %zu places, nearest (%.0f %.0f %.0f), %.0f from it\n", s.time(), name.c_str(), found ? "A WAY" : "none", search.places(), double(end.x), double(end.y), double(end.z), double(length(end - p)));
                std::fflush(stdout);
                if (!found) break;
                there = true;
                // Whoever stops on the way to build something is no longer where the plan has him.
                const bool was = std::exchange(s.within, true);
                for (const OnFoot::Step& step : search.way()) {
                    for (int n = 0; n < step.ticks; ++n) {
                        GameInput in;
                        in.yaw = std::remainder(step.yaw - s.game->yaw(), 2 * kPi), in.forward = 1;
                        in.jump = step.jump && n == 0, in.sprint = step.sprint, in.crouch = step.crouch;
                        s.step(in);
                    }
                    if (length(s.game->playerFeet() - step.end) > 24) {
                        there = false, run(0.6f, {});
                        break;
                    }
                }
                s.within = was;
            }
            if (!found) {
                fail("foot " + name);
                continue;
            }
            const auto lies = [&] {
                const Entity* e = s.game->world().find(name);
                return e && e->present();
            };
            for (int n = 0; n < 90 && lies(); ++n) {
                GameInput in = s.bot->look(p);
                in.use = n > 50 && n % 10 < 3;
                s.step(in);
            }
            const Vec3 feet = s.game->playerFeet();
            std::printf("%8.2f  foot %s: at (%.0f %.0f %.0f), %s\n", s.time(), name.c_str(), double(feet.x), double(feet.y), double(feet.z), lies() ? "it is still there" : "taken");
        } else if (c == "leaps") {
            const size_t most = size_t(number(200)) * 1000;
            const float wide = float(number(700));
            const LevelSolids::Query solid(s.game->solids(), Mover::Player, s.game->world().player(), true, false);
            OnFoot::Rules r;
            r.tuning.capsule.radius = 16, r.tuning.capsule.height = r.standHeight = 88, r.crouchHeight = 50;
            r.tuning.stepHeight = 20, r.tuning.gravity = 1066, r.tuning.walkSpeed = 200, r.cell = 30;
            Leaps leaps(r, solid, [&](Vec3 a, Vec3 b) {
                TraceHit hit;
                return s.game->solids().trace(a, b, kContentsSolid | kContentsPlayerClip, hit);
            });
            leaps.seed(s.game->playerFeet());
            const NavMesh& nav = s.assets.nav;
            // Only where he gets to on foot from here, once all doors are open. Some of the floor is for bandits alone.
            NavOptions o;
            o.maxDrop = 320, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
            std::vector<Vec3> stood{s.game->playerFeet()};
            if (at < todo.size() && todo[at].find(".txt") != std::string::npos) {
                std::ifstream in(word());
                for (Vec3 p; in >> p.x >> p.y >> p.z;) stood.push_back(p);
            }
            // The paths of the characters may lead through what stops the player: then only from where he has stood.
            const bool own = at < todo.size() && todo[at] == "own";
            if (own) ++at;
            for (size_t i = 1; own && i < stood.size(); ++i) leaps.seed(stood[i]);
            std::vector<bool> reached(nav.areaCount(), false);
            for (const Vec3 p : stood) {
                const NavHit here = nav.nearest(p);
                if (!here || reached[here.area]) continue;
                const std::vector<bool> more = nav.reach(here.area, o);
                for (size_t i = 0; i < more.size() && i < reached.size(); ++i) reached[i] = reached[i] || more[i];
            }
            for (uint32_t a = 1; !own && a < nav.areaCount(); ++a) {
                if (!reached[a]) continue;
                Vec3 middle{};
                for (size_t i = 0; i < nav.cornerCount(a); ++i) middle += nav.corner(a, i) * (1 / float(nav.cornerCount(a)));
                if (nav.cornerCount(a)) leaps.seed(middle + Vec3{0, 0, 4});
            }
            const size_t seeds = leaps.places();
            const bool all = leaps.search(most);
            const auto how = [](const OnFoot::Step& b) { return std::string(b.jump ? b.sprint ? "sprint and jump" : "jump" : b.crouch ? "crouch" : "walk") + " " + std::to_string(int(std::lround(b.yaw * 180 / kPi))); };
            std::printf("  leaps %s: %zu places from %zu, %s, %zu through something\n", s.game->world().map().c_str(), leaps.places(), seeds, all ? "all" : "NOT ALL", leaps.through().size());
            std::set<std::array<int, 3>> told;
            for (const Leaps::Through& t : leaps.through())
                if (told.insert({int(std::floor(t.after.x / 60)), int(std::floor(t.after.y / 60)), int(std::floor(t.after.z / 60))}).second)
                    std::printf("  through: from (%.0f %.0f %.0f) %s, at (%.1f %.1f %.1f) to (%.1f %.1f %.1f), stands at (%.0f %.0f %.0f)\n", double(t.from.x), double(t.from.y), double(t.from.z), how(t.by).c_str(), double(t.before.x), double(t.before.y), double(t.before.z),
                                double(t.after.x), double(t.after.y), double(t.after.z), double(t.end.x), double(t.end.y), double(t.end.z));
            for (const Leaps::Trap& t : leaps.traps(wide, own ? seeds : 0)) {
                std::printf("  trap: (%.0f %.0f %.0f) to (%.0f %.0f %.0f), %zu places, %zu ways in, from (%.0f %.0f %.0f) %s to (%.0f %.0f %.0f)", double(t.box.min.x), double(t.box.min.y), double(t.box.min.z), double(t.box.max.x), double(t.box.max.y), double(t.box.max.z), t.places, t.ways, double(t.from.x),
                            double(t.from.y), double(t.from.z), how(t.by).c_str(), double(t.end.x), double(t.end.y), double(t.end.z));
                std::printf(" | way (%.0f %.0f %.0f)", double(t.begins.x), double(t.begins.y), double(t.begins.z));
                for (const OnFoot::Step& w : t.way) std::printf(", %s to (%.0f %.0f %.0f)", how(w).c_str(), double(w.end.x), double(w.end.y), double(w.end.z));
                int near = 0;
                for (const Entity& e : s.game->world().entities()) {
                    const Vec3 o = e.origin;
                    if (!e.present() || o.x < t.box.min.x - 110 || o.x > t.box.max.x + 110 || o.y < t.box.min.y - 110 || o.y > t.box.max.y + 110 || o.z < t.box.min.z - 60 || o.z > t.box.max.z + 130) continue;
                    if (e.className.find("Static") != std::string::npos || e.className.find("Light") != std::string::npos || e.className.find("light") != std::string::npos || e.className.find("Emitter") != std::string::npos) continue;
                    if (near++ < 6) std::printf("%s%s", near == 1 ? " | " : ", ", e.name.c_str());
                }
                std::printf("\n");
            }
            std::fflush(stdout);
        } else if (c == "escape") {
            Vec3 from, lo, hi;
            for (int i = 0; i < 3; ++i) from[i] = number(0);
            const std::string how = word();
            const float yaw = radians(number(0));
            for (int i = 0; i < 3; ++i) lo[i] = number(0);
            for (int i = 0; i < 3; ++i) hi[i] = number(0);
            const double most = double(number(60));
            const auto inside = [&] {
                const Vec3 p = s.game->playerFeet();
                return p.x > lo.x - 40 && p.x < hi.x + 40 && p.y > lo.y - 40 && p.y < hi.y + 40 && p.z > lo.z - 30 && p.z < hi.z + 60;
            };
            std::mt19937 roll(7);
            bool in = false;
            // Nobody jumps exactly like that: some tries, each a little different.
            for (int n = 0; n < 12 && !in; ++n) {
                s.game->placePlayer(from, yaw), run(0.1f, {});
                const float off = n ? (float(roll() % 200) / 100 - 1) * 0.12f : 0;
                bool lands = how == "there";
                for (int k = 0; k < 150; ++k) {
                    const float height = s.game->playerFeet().z;
                    GameInput go;
                    go.yaw = std::remainder(yaw + off - s.game->yaw(), 2 * kPi), go.forward = lands ? 0.0f : 1.0f;
                    go.jump = how != "walk" && how != "crouch" && k == 0, go.sprint = how == "sprint", go.crouch = how == "crouch";
                    s.step(go);
                    lands |= k > 12 && std::fabs(s.game->playerFeet().z - height) < 0.3f;
                }
                in = inside();
            }
            const Vec3 at = s.game->playerFeet();
            const double began = s.time();
            GameInput now;
            float turn = 0;
            for (int k = 0; in && inside() && s.time() < began + most; ++k) {
                if (k % 45 == 0) turn = float(roll() % 628) / 100, now.sprint = roll() % 2, now.crouch = roll() % 4 == 0;
                now.yaw = std::remainder(turn - s.game->yaw(), 2 * kPi), now.forward = 1, now.jump = k % 20 == 0;
                s.step(now);
            }
            const Vec3 end = s.game->playerFeet();
            std::printf("  escape (%.0f %.0f %.0f): %s, from (%.0f %.0f %.0f) to (%.0f %.0f %.0f) after %.1f s\n", double(lo.x), double(lo.y), double(lo.z), !in ? "does not get in" : inside() ? "CAUGHT" : "out", double(at.x), double(at.y), double(at.z), double(end.x), double(end.y), double(end.z), s.time() - began);
            std::fflush(stdout);
        } else if (c == "take") {
            const std::string name = word();
            const auto there = [&] {
                const Entity* e = s.game->world().find(name);
                return e && e->present();
            };
            Vec3 p;
            if (!there() || !place(name, p)) {
                fail("take " + name + ": it is not there");
                continue;
            }
            const double end = s.time() + 15;
            while (there() && before(end)) s.step(s.bot->reach(p));
            run(0.1f, {});
            if (there()) fail("take " + name), s.state();
        } else if (c == "pull") {
            const std::string name = word();
            const auto offers = [&] {
                const Entity* e = s.game->world().find(name);
                return e && e->present() && s.game->world().promptOf(*e);
            };
            Vec3 p;
            if (!offers() || !place(name, p)) {
                fail("pull " + name + ": it is not for using");
                continue;
            }
            const double end = s.time() + 15;
            GameInput press;
            while (offers() && before(end)) {
                // Where the button does it already he need not go nearer, and something may stand there.
                press.use = int(s.time() * 5) % 2 == 0;
                if (s.game->useTarget() == s.game->world().find(name)->id) s.step(press);
                else s.step(length(Vec3{p.x - s.game->playerFeet().x, p.y - s.game->playerFeet().y, 0}) > 80 ? s.bot->straight(p) : s.bot->reach(p));
            }
            if (offers()) fail("pull " + name), s.state();
        } else if (c == "board" || c == "leave") {
            const bool in = c == "board";
            if (in && s.game->car() && !s.game->driving() && !s.assets.roads.empty()) {
                // It may stand some way off.
                const Vec3 car = s.game->car()->vehicle.position();
                const auto far = [&](Vec3 q) { return length(Vec3{q.x - s.game->playerFeet().x, q.y - s.game->playerFeet().y, 0}); };
                if (const double late = s.time() + 60 + far(car) / 100; far(car) > 250 && far(car) < 25000) {
                    std::vector<RoadPoint> way = s.assets.roads.route(s.game->playerFeet(), car, RoadNetwork::Use::Walk);
                    way.push_back({car, 200});
                    double closer = s.time();  // when he last was, to the next place on it
                    for (const RoadPoint& r : way) {
                        float least = 1e9f;
                        while (far(r.position) > 60 && far(car) > 150 && before(late) && s.game->playerAlive() && s.time() < closer + 6) {
                            if (far(r.position) < least - 20) least = far(r.position), closer = s.time();
                            s.step(s.bot->straight(r.position));
                        }
                        if (s.time() < closer + 6) closer = s.time();
                    }
                    // Straight on there was something in the way: round it then.
                    while (far(car) > 150 && s.time() < late + 60 && s.game->playerAlive()) s.step(s.bot->toward(car, false));
                }
            }
            const double end = s.time() + 10;
            // Next to a door the same button would open that.
            if (in && !s.game->driving()) s.step({});
            const auto other = [&] {
                const std::string does = s.game->hud().prompt;
                return !does.empty() && does.compare(0, 5, "Drive") != 0;
            };
            while (in && s.game->car() && !s.game->driving() && other() && before(end - 3)) s.step(s.bot->straight(s.game->car()->vehicle.position()));
            while (s.game->driving() != in && s.game->car() && before(end)) {
                press(&GameInput::use);
                if (in) run(0.2f, s.game->driving() ? GameInput() : s.bot->toward(s.game->car()->vehicle.position()));
                else run(0.3f, {});
            }
            if (s.game->driving() != in) fail(c), s.state();
        } else if (c == "tip") {
            Vehicle& v = s.game->car()->vehicle;
            v.put({axisAngle({1, 0, 0}, kPi * 0.95f), v.position() + Vec3{0, 0, 90}});
            run(3, {});
            if (v.up().z > 0.3f) fail("tip");
        } else if (c == "park" && s.game->car()) {
            Vec3 p;
            p.x = number(0), p.y = number(0), p.z = number(0);
            const float yaw = radians(number(0));
            Vehicle& v = s.game->car()->vehicle;
            if (TraceHit ground; s.game->solids().trace(p, p - Vec3{0, 0, 4000}, kContentsSolid, ground)) p.z = ground.position.z + 10;
            if (!v.place(p, yaw)) v.put({axisAngle({0, 0, 1}, yaw), p + Vec3{0, 0, 40}});
        } else if (c == "ladders") {
            for (const Ladder& l : s.game->solids().ladders()) std::printf("          ladder from (%.0f %.0f %.0f) up to %.0f, off at (%.0f %.0f %.0f)%s\n", double(l.foot.x), double(l.foot.y), double(l.foot.z), double(l.box.max.z), double(l.landing.x), double(l.landing.y), double(l.landing.z), l.floorAbove ? "" : ", no floor above");
        } else if (c == "floor") {
            // The floor nearest to a place that the level knows ways on, and whether there is one from here.
            Vec3 p;
            const std::string name = word();
            place(name, p);
            const NavHit hit = s.assets.nav.nearest(p, 400);
            NavOptions o;
            NavScratch scratch;
            NavPath way;
            o.snapDistance = 110;
            const bool all = hit && s.assets.nav.findPath(s.game->playerFeet(), hit.position, o, scratch, way) && way.complete;
            std::printf("          floor near %s: %s(%.0f %.0f %.0f), %.0f away, %s, %.0f long\n", name.c_str(), hit ? "" : "none ", double(hit.position.x), double(hit.position.y), double(hit.position.z), double(hit.distance), all ? "a way" : "no way", double(way.length()));
        } else if (c == "lifts") {
            // Whether there is an arrow wherever somebody stands on a lift.
            std::set<EntityId> seen;
            const auto passages = s.game->world().passages();
            for (const auto& p : passages)
                for (const Vec3 end : {p.a, p.b}) {
                    TraceHit hit;
                    EntityId id = kNoEntity;
                    if (!s.game->solids().trace(end + Vec3{0, 0, 90}, end - Vec3{0, 0, 90}, kContentsSolid | kContentsPlayerClip, hit, &id) || !s.game->world().get(id) || !seen.insert(id).second) continue;
                    const std::string lift = s.game->world().get(id)->name;
                    const Aabb deck = s.game->solids().boxOf(id);
                    int points = 0, none = 0;
                    std::string where;
                    for (int x = 1; x < 6; ++x)
                        for (int y = 1; y < 6; ++y) {
                            const Vec3 size = deck.max - deck.min, at{deck.min.x + size.x * float(x) / 6, deck.min.y + size.y * float(y) / 6, hit.position.z};
                            TraceHit floor;
                            EntityId on = kNoEntity;
                            Vec3 free;
                            if (!s.game->solids().trace(at + Vec3{0, 0, 70}, at - Vec3{0, 0, 70}, kContentsSolid | kContentsPlayerClip, floor, &on) || on != id || floor.normal.z < 0.7f) continue;
                            if (!s.game->solids().freePlace(Mover::Player, {16, 72}, floor.position + Vec3{0, 0, 1}, s.game->world().player(), free) || length(free - floor.position) > 40) continue;
                            s.game->placePlayer(free, 0);
                            run(1.2f, {});
                            for (int i = 0; i < 12 && !s.game->hud().way; ++i) run(0.5f, {});  // it may be looked for still
                            const Entity* const still = s.game->world().get(id);
                            if (!still || lengthSq(s.game->solids().boxOf(id).min - deck.min) > 100 || s.game->hud().objective.empty()) continue;
                            ++points;
                            if (!s.game->hud().way) ++none, where += " (" + std::to_string(int(free.x)) + " " + std::to_string(int(free.y)) + " " + std::to_string(int(free.z)) + ")";
                        }
                    std::printf("lift %s of %s: %d points, %d without an arrow%s\n", lift.c_str(), s.game->world().map().c_str(), points, none, where.c_str());
                }
        } else if (c == "around") {
            // What stands around him, at four heights and to sixteen sides, as far as 150 units.
            const Vec3 feet = s.game->playerFeet();
            for (const float up : {10.0f, 32.0f, 60.0f, 72.0f})
                for (int i = 0; i < 16; ++i) {
                    const float a = float(i) * kPi / 8;
                    const Vec3 from = feet + Vec3{0, 0, up};
                    TraceHit hit;
                    EntityId what = kNoEntity;
                    if (!s.game->solids().trace(from, from + Vec3{std::cos(a), std::sin(a), 0} * 150, kContentsSolid | kContentsPlayerClip, hit, &what)) continue;
                    const Entity* const e = s.game->world().get(what);
                    std::printf("          %3.0f up, %4.0f degrees: %3.0f to %s, faces (%.1f %.1f %.1f)\n", double(up), double(i) * 22.5, double(length(hit.position - from)), e ? e->name.c_str() : "the level", double(hit.normal.x), double(hit.normal.y), double(hit.normal.z));
                }
        } else if (c == "relief") {
            // The ground around a place, relative to it, in tens of units; north is up.
            const std::string name = word();
            const float every = number(200);
            Vec3 p;
            if (!place(name, p)) {
                fail("relief " + name + ": no such place");
                continue;
            }
            for (int y = 10; y >= -10; --y, std::printf("\n"))
                for (int x = -10; x <= 10; ++x) {
                    TraceHit ground;
                    const Vec3 at = p + Vec3{float(x) * every, float(y) * every, 0};
                    if (!s.game->solids().trace(at + Vec3{0, 0, 400}, at - Vec3{0, 0, 3000}, kContentsSolid, ground)) {
                        std::printf("    .");
                        continue;
                    }
                    // A star: something is there that holds vehicles, a cross: him, both: #.
                    TraceHit wall;
                    bool held = false, him = false;
                    for (const Vec3 d : {Vec3{every, 0, 0}, {0, every, 0}, {0, 0, 400}}) {
                        const Vec3 from = ground.position + Vec3{0, 0, 50};
                        held |= s.game->solids().trace(from, from + d, kContentsVehicleClip, wall) || s.game->solids().trace(from + d, from, kContentsVehicleClip, wall);
                        him |= s.game->solids().trace(from, from + d, kContentsPlayerClip, wall) || s.game->solids().trace(from + d, from, kContentsPlayerClip, wall);
                    }
                    std::printf("%4.0f%c", double((ground.position.z - p.z) / 10), held && him ? '#' : held ? '*' : him ? '+' : ' ');
                }
        } else if (c == "roadside") {
            // Places about the roads that somebody on foot gets to from there, for looking where the arrow leads from each.
            const int count = int(number(100));
            std::mt19937 dice(uint32_t(number(1)));
            const float far = number(1500);
            std::vector<std::pair<Vec3, Vec3>> parts;
            std::vector<double> lengths;
            for (const RoadNetwork::Road& r : s.assets.roads.roads())
                for (size_t i = 0; i + 1 < r.points.size(); ++i) parts.push_back({r.points[i].position, r.points[i + 1].position}), lengths.push_back(double(length(r.points[i + 1].position - r.points[i].position)));
            if (parts.empty()) {
                fail("roadside: no roads here");
                continue;
            }
            const auto trace = [&](Vec3 a, Vec3 b, TraceHit& hit) { return s.game->solids().trace(a, b, kContentsSolid | kContentsPlayerClip, hit); };
            std::discrete_distribution<size_t> part(lengths.begin(), lengths.end());
            std::uniform_real_distribution<float> any(0, 1);
            for (int n = 0, tries = 0; n < count && tries < 200 * count; ++tries) {
                const auto& [a, b] = parts[part(dice)];
                Vec3 from = a + (b - a) * any(dice);
                const float turn = any(dice) * 2 * kPi, off = std::sqrt(any(dice)) * far;
                TraceHit hit;
                if (!trace(from + Vec3{0, 0, 80}, from - Vec3{0, 0, 200}, hit)) continue;
                from.z = hit.position.z;
                if (Vec3 to = from + Vec3{std::cos(turn), std::sin(turn), 0} * off; walksTo(trace, from, to)) std::printf("roadside %.0f %.0f %.0f\n", double(to.x), double(to.y), double(to.z)), ++n;
            }
        } else if (c == "trek") {
            // Over open ground as near to it as a vehicle gets, and out.
            const std::string name = word();
            Vec3 goal;
            std::vector<Vec3> spots;
            if (!s.game->driving() || !place(name, goal) || (spots = roadsNear(goal, 0, 9000)).empty()) {
                fail("trek " + name);
                continue;
            }
            std::vector<size_t> onto(spots.size());
            std::iota(onto.begin(), onto.end(), size_t(0));
            spreads(spots, onto, goal, 9000);
            const auto far = [&](const Vec3& q) { return std::hypot(q.x - goal.x, q.y - goal.y) + 2 * std::fabs(q.z - goal.z); };
            size_t best = 0;
            for (size_t i = 1; i < spots.size(); ++i)
                if (far(spots[i]) < far(spots[best])) best = i;
            const std::vector<Vec3> way = wayTo(spots, onto, best);
            for (const Vec3& q : way) std::printf("          by %.0f,%.0f,%.0f\n", double(q.x), double(q.y), double(q.z));
            drives(way);
            const Vec3 now = s.game->driving() ? s.game->car()->vehicle.position() : s.game->playerFeet();
            std::printf("%8.2f  trek %s: %zu places, nearest (%.0f %.0f %.0f), stands at (%.0f %.0f %.0f)\n", s.time(), name.c_str(), spots.size(), double(spots[best].x), double(spots[best].y), double(spots[best].z), double(now.x), double(now.y), double(now.z));
        } else if (c == "vault") {
            // The same as leap, but driven all the way: to the place of the run-up, round to where it is to go, and off once
            // there is all of the boost; then back again until it was hit.
            // The run-up may be a way, with > between its places: by road to the first, then straight from one to the next.
            const std::string name = word();
            std::vector<std::string> places = {""};
            for (const char ch : word()) {
                if (ch == '>') places.emplace_back();
                else places.back() += ch;
            }
            const std::string over = word();
            const float fast = number(1e9f);
            const int tries = int(number(8));
            const Entity* const e = s.game->world().find(name);
            Vec3 start, by;
            std::vector<Vec3> stops(places.size());
            bool known = true;
            for (size_t i = 0; i < places.size(); ++i) known = known && place(places[i], stops[i]);
            start = stops.back();
            if (!e || !known || (over != "-" && !place(over, by)) || !s.game->driving()) {
                fail("vault " + name);
                continue;
            }
            const EntityId id = e->id;
            const Vec3 goal = e->origin;
            const std::vector<std::string> targets = e->targets;
            const auto passed = [&] {
                int n = 0;
                if (s.game->deeds()) for (const std::string& target : targets) n += s.game->deeds()->count("at/" + s.assets.map + "/" + target);
                return n;
            };
            const int already = passed();
            const auto hit = [&] {
                const Entity* const now = s.game->world().get(id);
                return !now || !now->present() || passed() > already;
            };
            bool done = hit();
            float speed = fast;
            for (int n = 0; n < tries && !done && s.game->driving(); ++n) {
                // From behind, every other time, so as to roll onto it already facing the right way.
                const Vec3 first = over == "-" ? goal : by, way = normalize(Vec3{first.x - start.x, first.y - start.y, 0}, {1, 0, 0});
                Vec3 behind = start - way * 450;
                TraceHit ground;
                const bool lines = stops.size() == 1 && n % 2 == 1 && s.game->solids().trace(behind + Vec3{0, 0, 200}, behind - Vec3{0, 0, 300}, kContentsSolid, ground) && !s.game->solids().trace(ground.position + Vec3{0, 0, 60}, start + Vec3{0, 0, 60}, kContentsSolid | kContentsVehicleClip, ground);
                drives(lines ? std::vector<Vec3>{behind} : stops);
                if (!s.game->driving()) break;
                Vehicle& v = s.game->car()->vehicle;
                Vec3 stood = v.position();
                // To and fro with the wheel over, as in a narrow street.
                const Vec3 next = lines ? start : first;
                const float yaw = std::atan2(next.y - stood.y, next.x - stood.x);
                const auto off = [&] { return std::remainder(yaw - v.yaw(), 2 * kPi); };
                bool ahead = std::fabs(off()) < 1.5f;
                double turned = s.time(), stopped = 0;
                for (const double end = s.time() + 40; s.time() < end && s.game->driving() && std::fabs(off()) > 0.08f;) {
                    GameInput in;
                    const bool swap = s.time() - turned > 1.6 || (std::fabs(v.speed()) < 15 ? s.time() - stopped > 0.6 : (stopped = s.time(), false));
                    if (swap) ahead = !ahead, turned = stopped = s.time();
                    in.throttle = ahead ? (v.speed() < 250 ? 0.7f : 0) : (v.speed() > -200 ? -0.7f : 0);
                    in.right = clampf((ahead ? -3 : 3) * off(), -1, 1);
                    s.step(in);
                }
                if (lines) {
                    for (int k = 0; k < 60 * 8 && s.game->driving() && dot(start - v.position(), way) > 30; ++k) s.step(towards(v, start, true, 220));
                    stood = v.position();
                }
                for (int k = 0; k < 60 * 40 && s.game->driving() && (std::fabs(v.speed()) > 20 || v.boostLeft() < 0.99f); ++k) {
                    GameInput in;
                    in.throttle = v.speed() > 20 ? -0.6f : v.speed() < -20 ? 0.6f : 0, in.handbrake = std::fabs(v.speed()) < 60;
                    s.step(in);
                }
                const Vec3 began = v.position();
                const float turnedTo = v.yaw();
                float near = 1e9f, above = 0, fastest = 0;
                bool turns = over != "-";
                for (int k = 0; k < 60 * 18 && s.game->driving() && !done; ++k) {
                    const Vec3 to = goal - v.position();
                    fastest = std::max(fastest, v.speed());
                    if (length(to) < near) near = length(to), above = -to.z;
                    if (turns && std::hypot(by.x - v.position().x, by.y - v.position().y) < 250) turns = false;
                    if (k > 90 && ((!turns && dot(to, v.forward()) < -200) || v.speed() < 40)) break;
                    const GameInput in = towards(v, turns ? by : goal, turns, speed);
                    s.step(in);
                    done = hit();
                }
                const bool thrown = !s.game->driving() && s.game->playerAlive();
                flies(goal, near, above, [&] { return done = done || hit(); });
                if (thrown) remount();
                std::printf("%8.2f  vault %s %s: from (%.0f %.0f %.0f), %.0f off, heading %.0f, %.0f fast, passed %.0f away, %.0f above%s\n", s.time(), name.c_str(), done ? "HIT" : "missed", double(began.x), double(began.y), double(began.z), double(length(stood - start)),
                            double(turnedTo * 180 / kPi), double(fastest), double(near), double(above), thrown ? ", thrown off" : "");
                if (!done && fast < 1e8f) speed = fast * (1 + 0.06f * float((n + 2) / 2) * (n % 2 ? -1 : 1));
            }
            if (!done) fail("vault " + name);
            for (int k = 0; k < 60 * 6 && s.game->driving(); ++k) {
                GameInput in;
                in.throttle = s.game->car()->vehicle.speed() > 40 ? -0.6f : 0;
                s.step(in);
            }
        } else if (c == "takeoff" && s.game->car()) {
            // Along a line that "reaches" has found, from standing and at full power all the way: nothing is slower than that
            // line, so nothing may brake, and once past its last place the wheel is let go.
            const std::string name = word();
            std::vector<Vec3> line;
            bool known = true;
            for (std::stringstream all(word()); all.good() && known;) {
                std::string one;
                std::getline(all, one, '>');
                known = place(one, line.emplace_back());
            }
            const int tries = int(number(8));
            const Entity* const e = s.game->world().find(name);
            if (!e || !known || line.size() < 2 || !s.game->driving()) {
                fail("takeoff " + name);
                continue;
            }
            const EntityId id = e->id;
            const Vec3 goal = e->origin;
            const auto there = [&] {
                const Entity* const now = s.game->world().get(id);
                return !now || !now->present();
            };
            // Up to where it begins there may be no road: then by whatever ground leads there from one.
            std::vector<Vec3> up = {line[0]};
            {
                std::vector<Vec3> spots = roadsNear(line[0], 0, 9000);
                std::vector<size_t> onto(spots.size());
                std::iota(onto.begin(), onto.end(), size_t(0));
                spreads(spots, onto, line[0], 9000);
                size_t best = 0;
                for (size_t i = 0; i < spots.size(); ++i)
                    if (length(spots[i] - line[0]) < length(spots[best] - line[0])) best = i;
                if (!spots.empty() && length(spots[best] - line[0]) < 250 && onto[best] != best) up = wayTo(spots, onto, best), up.push_back(line[0]);
                std::printf("          %zu places on the way up to where it begins, from (%.0f %.0f %.0f)\n", up.size(), double(up[0].x), double(up[0].y), double(up[0].z));
            }
            int lost = 0;
            for (int n = 0; n < tries && !there() && s.game->driving(); ++n) {
                Vehicle* v = &s.game->car()->vehicle;
                const float yaw = std::atan2(line[1].y - line[0].y, line[1].x - line[0].x);
                const auto off = [&] { return std::remainder(yaw - v->yaw(), 2 * kPi); };
                if (length(v->position() - line[0]) > 60 || std::fabs(off()) > 0.1f) {
                    if (const float far = length(v->position() - line[0]); far > 60) drives(far > 600 ? up : std::vector<Vec3>{v->position(), line[0]});
                    if (!s.game->driving()) break;
                    v = &s.game->car()->vehicle;
                    // Sent back to a town on the way, or stuck: that was no try, but not for ever.
                    if (length(v->position() - line[0]) > 600 && ++lost < 40) {
                        --n;
                        continue;
                    }
                    bool ahead = std::fabs(off()) < 1.5f;
                    double turned = s.time();
                    for (const double end = s.time() + 40; s.time() < end && s.game->driving() && std::fabs(off()) > 0.08f;) {
                        if (s.time() - turned > 1.2) ahead = !ahead, turned = s.time();
                        GameInput in;
                        in.throttle = ahead ? (v->speed() < 200 ? 0.7f : 0) : (v->speed() > -160 ? -0.7f : 0);
                        in.right = clampf((ahead ? -3 : 3) * off(), -1, 1);
                        s.step(in);
                    }
                }
                for (int k = 0; k < 60 * 60 && s.game->driving() && (std::fabs(v->speed()) > 15 || v->boostLeft() < 0.99f); ++k) {
                    GameInput in;
                    in.throttle = v->speed() > 15 ? -0.6f : v->speed() < -15 ? 0.6f : 0, in.handbrake = std::fabs(v->speed()) < 60;
                    s.step(in);
                }
                const Vec3 began = v->position();
                float near = 1e9f, above = 0, lip = 0;
                size_t at = 0;  // the piece of the line he is on
                for (int k = 0; k < 60 * 14 && s.game->driving() && !there(); ++k) {
                    const Vec3 p = v->position(), to = goal - p;
                    if (length(to) < near) near = length(to), above = -to.z;
                    if (v->groundedWheels() > 1) lip = v->speed();
                    if (k > 120 && (v->speed() < 40 || (at + 1 >= line.size() && dot(to, v->forward()) < -200))) break;
                    // The place on it so far ahead of him.
                    float ahead = 90 + 0.14f * v->speed();
                    Vec3 want = line.back();
                    while (at + 1 < line.size()) {
                        const Vec3 d = line[at + 1] - line[at];
                        const float far = d.x * d.x + d.y * d.y, f = ((p.x - line[at].x) * d.x + (p.y - line[at].y) * d.y) / std::max(1.0f, far);
                        if (f < 1) {
                            float from = clampf(f, 0, 1);
                            for (size_t i = at; i + 1 < line.size(); ++i, from = 0) {
                                const float whole = std::hypot(line[i + 1].x - line[i].x, line[i + 1].y - line[i].y), left = whole * (1 - from);
                                if (ahead <= left || i + 2 == line.size()) {
                                    want = line[i] + (line[i + 1] - line[i]) * (from + ahead / std::max(1.0f, whole));  // on past the end of it
                                    break;
                                }
                                ahead -= left;
                            }
                            break;
                        }
                        ++at;
                    }
                    GameInput in;
                    in.throttle = 1, in.boost = true;
                    if (at + 1 < line.size()) in.right = clampf(-3 * std::remainder(std::atan2(want.y - p.y, want.x - p.x) - v->yaw(), 2 * kPi), -1, 1);
                    s.step(in);
                }
                const bool thrown = !s.game->driving() && s.game->playerAlive();
                flies(goal, near, above, there);
                if (thrown) remount();
                std::printf("%8.2f  takeoff %s %s: from (%.0f %.0f %.0f), left the ground with %.0f, passed %.0f away, %.0f above\n", s.time(), name.c_str(), there() ? "HIT" : "missed", double(began.x), double(began.y), double(began.z), double(lip), double(near), double(above));
            }
            if (!there()) fail("takeoff " + name);
            for (int k = 0; k < 60 * 6 && s.game->driving(); ++k) {
                GameInput in;
                in.throttle = s.game->car()->vehicle.speed() > 40 ? -0.6f : 0;
                s.step(in);
            }
        } else if (c == "reaches" && s.game->car()) {
            // Whether the vehicle can get there at all: with nobody at the wheel, straight on, from every piece of ground around it.
            const std::string name = word();
            const Entity* const e = s.game->world().find(name);
            if (!e) {
                fail("reaches " + name + ": there is none");
                continue;
            }
            const Vec3 goal = e->origin, size = e->fields.vector("clipModelInfo.size", {100, 100, 150});
            Game::Car car(*s.game->car()->kind, s.assets.solids.model());
            Vehicle& v = car.vehicle;
            const float top = v.spec().maxSpeed * (v.spec().boostLevel > 0 ? v.spec().boostSpeed : 1);
            std::printf("          %s: at most %.0f, with the boost %.0f for %.1f s\n", v.spec().entityDef.c_str(), double(v.spec().maxSpeed), double(top), double(v.spec().boostSeconds));
            struct Try {
                Vec3 from;
                float yaw = 0, speed = 0, gap = 1e9f, lip = 0;  // lip: how fast it was when it left the ground for the last time before it was nearest
                Vec3 off, last;
                bool known = false;
            };
            // As the drones measure it: units between the vehicle and the box; none is a hit.
            const auto shoot = [&](Try& r, bool boosts, double seconds, bool hold) {
                s.game->solids().near(r.from, 900, car.ground.placed);
                if (!v.place(r.from, r.yaw)) return;
                const Vec3 way = v.forward();
                v.setBoost(1), v.shove(v.middle(), way * r.speed);
                float lip = 0;
                Vec3 last = r.from;
                for (int n = 0; n < int(seconds * 60); ++n) {
                    if (n % 8 == 0) s.game->solids().near(v.position(), 700, car.ground.placed);
                    if (v.groundedWheels() > 1) lip = v.speed(), last = v.position();
                    const Vec3 to = v.position() + Vec3{0, 0, 40} - goal;
                    const Vec3 local{dot(to, e->axis.x), dot(to, e->axis.y), dot(to, e->axis.z)};
                    const float gap = std::max(0.0f, length(Vec3{std::max(0.0f, std::fabs(local.x) - size.x / 2), std::max(0.0f, std::fabs(local.y) - size.y / 2), std::max(0.0f, std::fabs(local.z) - size.z / 2)}) - 55);
                    if (gap < r.gap) r.gap = gap, r.off = to, r.lip = lip, r.last = last;
                    if (gap <= 0 || (n > 30 && (to.x * way.x + to.y * way.y > 250 || v.speed() < 60))) break;
                    DriveInput in;
                    in.engine = true, in.throttle = 1, in.boost = boosts;
                    if (hold) in.steer = clampf(2.5f * std::remainder(v.yaw() - r.yaw, 2 * kPi), -1, 1);
                    v.step(in);
                    v.takeEvents();
                }
            };
            std::vector<Vec3> known = roadsNear(goal, 0, 9000);
            std::vector<size_t> onto(known.size());
            std::iota(onto.begin(), onto.end(), size_t(0));
            spreads(known, onto, goal, 9000);
            const auto gets = [&](Vec3 p) { return std::any_of(known.begin(), known.end(), [&](Vec3 k) { return std::fabs(k.x - p.x) < 170 && std::fabs(k.y - p.y) < 170 && std::fabs(k.z - p.z) < 120; }); };
            std::vector<Vec3> ground;
            constexpr float kStep = 80, kFar = 3600;
            for (float x = -kFar; x <= kFar; x += kStep)
                for (float y = -kFar; y <= kFar; y += kStep) {
                    float z = goal.z + 2500;
                    for (int k = 0; k < 4 && std::hypot(x, y) > 150 && std::hypot(x, y) < kFar; ++k) {
                        TraceHit h;
                        const Vec3 at{goal.x + x, goal.y + y, z};
                        if (!s.game->solids().trace(at, {at.x, at.y, goal.z - 2500}, kContentsSolid, h)) break;
                        if (h.normal.z > 0.6f && h.position.z > goal.z - 1600) ground.push_back(h.position);
                        z = h.position.z - 120;
                    }
                }
            std::printf("          %zu pieces of ground, %zu where one gets to from the road\n", ground.size(), known.size());
            const auto tell = [&](const char* what, const Try& r) {
                std::printf("          %s: %s by %.0f, from (%.0f %.0f %.0f)%s heading %.1f, begun at %.0f, off the ground at (%.0f %.0f %.0f) with %.0f; nearest %.0f to the side, %.0f above\n", what, r.gap <= 0 ? "HIT" : "missed", double(r.gap), double(r.from.x), double(r.from.y), double(r.from.z),
                            r.known ? "" : " (nobody gets there)", double(r.yaw * 180 / kPi), double(r.speed), double(r.last.x), double(r.last.y), double(r.last.z), double(r.lip), double(std::hypot(r.off.x, r.off.y)), double(r.off.z));
            };
            const auto closer = [](const Try& x, const Try& y) { return x.known != y.known ? x.known : x.gap < y.gap; };
            // Thrown from each at once with some speed: how fast it would have to be there.
            std::vector<Try> good;
            for (const float share : {0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.25f, 1.5f, 2.0f}) {
                std::vector<Try> all;
                for (const Vec3& p : ground) {
                    Try r;
                    r.from = p, r.yaw = std::atan2(goal.y - p.y, goal.x - p.x), r.speed = top * share;
                    shoot(r, true, 3.5, false);
                    if (r.gap < 500) r.known = gets(p), all.push_back(r);
                }
                std::sort(all.begin(), all.end(), closer);
                std::printf("          with %.0f (%.0f mph): %zu of them hit, %zu where one gets to\n", double(top * share), double(top * share / 17.6f), size_t(std::count_if(all.begin(), all.end(), [](const Try& r) { return r.gap <= 0; })), size_t(std::count_if(all.begin(), all.end(), [](const Try& r) { return r.gap <= 0 && r.known; })));
                for (size_t i = 0; i < all.size() && i < 3; ++i) tell("  best", all[i]);
                if (share <= 1) good.insert(good.end(), all.begin(), all.begin() + std::ptrdiff_t(std::min<size_t>(all.size(), 400)));
            }
            // From standing, back along the same line.
            std::vector<Try> runs;
            for (const Try& g : good) {
                if (g.gap > 120) continue;
                const Vec3 way = forwardFromAngles(g.yaw, 0);
                for (float d = 100; d < 6500; d += 200) {
                    const Vec3 q = g.from - way * d;
                    TraceHit h;
                    if (!s.game->solids().trace(q + Vec3{0, 0, 600}, q - Vec3{0, 0, 1200}, kContentsSolid, h) || h.normal.z < 0.7f) continue;
                    Try r;
                    r.from = h.position, r.yaw = g.yaw;
                    shoot(r, true, 9, true);
                    r.known = gets(r.from);
                    if (r.gap < 400) runs.push_back(r);
                }
            }
            std::sort(runs.begin(), runs.end(), closer);
            std::printf("          from standing: %zu of %zu hit where one gets to\n", size_t(std::count_if(runs.begin(), runs.end(), [](const Try& r) { return r.gap <= 0 && r.known; })), runs.size());
            for (size_t i = 0; i < runs.size() && i < 8; ++i) tell("  run", runs[i]);
            for (size_t i = 0, n = 0; i < runs.size() && n < 3; ++i)
                if (!runs[i].known) tell("  run", runs[i]), ++n;
            // And with bends: from standing on the road, always at full power, whatever the wheel does, everything that comes of it.
            struct State {
                std::unique_ptr<Vehicle> car;
                Try r;
                Vec3 off;
                std::string wheel;
            };
            std::mt19937 dice(1);
            std::vector<State> now;
            std::map<std::array<int, 4>, float> been;
            std::vector<Vec3> roads = roadsNear(goal, 1200, 6000);
            std::shuffle(roads.begin(), roads.end(), dice);
            for (size_t i = 0; i < roads.size() && now.size() < 6000; ++i)
                for (int side = 0; side < 12; ++side) {
                    State st;
                    st.r.from = roads[i], st.r.yaw = float(side) * kPi / 6;
                    s.game->solids().near(st.r.from, 500, car.ground.placed);
                    st.car = std::make_unique<Vehicle>(car.kind->spec, car.ground);
                    if (!st.car->place(st.r.from, st.r.yaw)) continue;
                    st.car->setBoost(1);
                    now.push_back(std::move(st));
                }
            std::vector<Try> ends;
            std::vector<std::string> wheels;
            size_t hits = 0, tried = 0;
            for (int depth = 0; depth < 40 && !now.empty(); ++depth) {
                std::vector<State> next;
                for (State& st : now) {
                    s.game->solids().near(st.car->position(), 900, car.ground.placed);
                    const bool flying = st.car->groundedWheels() == 0;
                    for (int w = -2; w <= 2; ++w) {
                        if (flying && w) continue;
                        State n;
                        n.car = std::make_unique<Vehicle>(*st.car), n.r = st.r, n.off = st.off, n.wheel = st.wheel + "ABCDE"[w + 2];
                        ++tried;
                        const float before = n.r.gap;
                        for (int k = 0; k < 18 && n.r.gap > 0; ++k) {
                            if (n.car->groundedWheels() > 1) n.r.speed = n.car->speed(), n.off = n.car->position();
                            const Vec3 to = n.car->position() + Vec3{0, 0, 40} - goal;
                            const Vec3 local{dot(to, e->axis.x), dot(to, e->axis.y), dot(to, e->axis.z)};
                            const float gap = std::max(0.0f, length(Vec3{std::max(0.0f, std::fabs(local.x) - size.x / 2), std::max(0.0f, std::fabs(local.y) - size.y / 2), std::max(0.0f, std::fabs(local.z) - size.z / 2)}) - 55);
                            if (gap < n.r.gap) n.r.gap = gap, n.r.off = to, n.r.lip = n.r.speed, n.r.last = n.off;
                            DriveInput in;
                            in.engine = true, in.throttle = 1, in.boost = true, in.steer = float(w) * 0.5f;
                            n.car->step(in);
                            n.car->takeEvents();
                        }
                        if (n.r.gap < before && n.r.gap < 300) ends.push_back(n.r), ends.back().known = true, ends.back().speed = float(depth + 1) * 0.3f, wheels.push_back(n.wheel);
                        if (n.r.gap <= 0) {
                            ++hits;
                            continue;
                        }
                        const Vec3 at = n.car->position();
                        if (n.car->speed() < 100 || n.car->up().z < 0.3f || std::hypot(at.x - goal.x, at.y - goal.y) > 7000 || n.car->recoveries()) continue;
                        const std::array<int, 4> cell{int(std::floor(at.x / 130)), int(std::floor(at.y / 130)), int(std::floor(at.z / 150)), int(std::floor(n.car->yaw() / radians(10.0f)))};
                        float& fast = been[cell];
                        if (n.car->speed() < fast + 60) continue;
                        fast = n.car->speed();
                        next.push_back(std::move(n));
                    }
                }
                std::shuffle(next.begin(), next.end(), dice);
                // The nearer half of them first.
                std::stable_partition(next.begin(), next.end(), [&](const State& n) { return length(n.car->position() - goal) < 4500 && dot(goal - n.car->position(), n.car->velocity()) > 0; });
                if (next.size() > 12000) next.erase(next.begin() + 12000, next.end());
                now = std::move(next);
            }
            std::vector<size_t> order(ends.size());
            std::iota(order.begin(), order.end(), size_t(0));
            std::sort(order.begin(), order.end(), [&](size_t x, size_t y) { return closer(ends[x], ends[y]); });
            std::printf("          from standing on a road, with bends: %zu hits in %zu pieces\n", hits, tried);
            for (size_t i = 0; i < order.size() && i < 8; ++i) tell("  drive (seconds for speed)", ends[order[i]]), std::printf("            wheel %s\n", wheels[order[i]].c_str());
        } else if (c == "leap" && s.game->car()) {
            // Straight at it from all sides, with a long run, until one way leads there.
            const std::string name = word();
            const Entity* const e = s.game->world().find(name);
            const Vec3 goal = e ? e->origin : Vec3{};
            constexpr float kFall = 1066, kMiddle = 40;  // about
            float best = 1e9f, bestYaw = 0, bestFar = 0, bestFast = 0;
            Vec3 bestAt;
            bool hit = false;
            const auto attempt = [&](float yaw, float far, float speed = 1e9f) {
                const Vec3 from = goal - forwardFromAngles(yaw, 0) * far;
                TraceHit ground;
                Vehicle& v = s.game->car()->vehicle;
                if (!s.game->solids().trace(from + Vec3{0, 0, 1500}, from - Vec3{0, 0, 2500}, kContentsSolid, ground) || !v.place(ground.position, yaw)) return;
                v.setBoost(1);
                float fastest = 0;
                for (int n = 0; n < 60 * 12 && s.game->driving() && !hit; ++n) {
                    const Vec3 to = goal - v.position();
                    fastest = std::max(fastest, v.speed());
                    if (const float away = length(to); away < best) best = away, bestYaw = yaw, bestFar = far, bestAt = v.position() - goal, bestFast = fastest;
                    if (n > 60 && dot(to, v.forward()) < -200) break;
                    const float left = length(to);
                    GameInput in;
                    in.throttle = v.speed() < speed ? 1 : v.speed() > speed * 1.08f ? -0.5f : 0, in.boost = left < 3200 && v.speed() < speed * 0.97f, in.right = clampf(-2.5f * std::remainder(std::atan2(to.y, to.x) - v.yaw(), 2 * kPi), -1, 1);
                    run(1 / 60.0f, in);
                    hit = !s.game->world().get(e->id)->present();
                    if (hit) std::printf("          reached %s from %.0f away, heading %.0f\n", name.c_str(), double(far), double(yaw * 180 / kPi));
                }
            };
            // With a number behind the name: so many runs that begin on a road, where one gets to by driving, and lead straight to
            // it or past one other place; then ever closer to the best of them. With a 1 behind that they begin on any ground
            // that a vehicle gets to from the road.
            const int many = int(number(0));
            const bool wide = number(0) > 0;
            if (many > 0 && e) {
                struct Run {
                    size_t spot = 0;
                    Vec3 by;
                    bool turns = false;
                    float speed = 0, near = 1e9f, above = 0, fastest = 0;
                    int sure = 0;  // how many of eight more runs from about there hit as well
                };
                std::vector<Vec3> spots = roadsNear(goal, 500, 7000);
                if (spots.empty()) {
                    fail("leap " + name + ": no road near");
                    continue;
                }
                std::vector<size_t> onto(spots.size());  // where one comes from
                std::iota(onto.begin(), onto.end(), size_t(0));
                if (wide) spreads(spots, onto, goal, 14000), std::printf("          %zu places to begin at\n", spots.size());
                std::mt19937 dice(many);
                const auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(dice); };
                const float most = s.game->car()->vehicle.spec().maxSpeed;
                // Of a gate to drive through: how often that was counted.
                const auto passed = [&] {
                    int n = 0;
                    if (s.game->deeds()) for (const std::string& target : e->targets) n += s.game->deeds()->count("at/" + s.assets.map + "/" + target);
                    return n;
                };
                const int before = passed();
                const EntityId id = e->id;
                const auto drive = [&](Run& r, Vec3 beside, float turned) {
                    const Vec3 from = spots[r.spot] + beside, first = r.turns ? r.by : goal;
                    TraceHit ground;
                    if (!s.game->driving()) s.game->seat(*s.game->car()->kind, from, 0);
                    Vehicle& v = s.game->car()->vehicle;
                    if (!s.game->solids().trace(from + Vec3{0, 0, 150}, from - Vec3{0, 0, 300}, kContentsSolid, ground) || !v.place(ground.position, std::atan2(first.y - from.y, first.x - from.x) + turned)) return;
                    v.setBoost(1);
                    Run now = r;
                    for (int n = 0; n < 60 * 16 && s.game->driving() && !hit; ++n) {
                        const Vec3 to = goal - v.position();
                        now.fastest = std::max(now.fastest, v.speed());
                        if (length(to) < now.near) now.near = length(to), now.above = -to.z;
                        if (now.turns && std::hypot(now.by.x - v.position().x, now.by.y - v.position().y) < 250) now.turns = false;
                        if (n > 90 && ((!now.turns && dot(to, v.forward()) < -200) || v.speed() < 40)) break;
                        const GameInput in = towards(v, now.turns ? now.by : goal, now.turns, now.speed);
                        run(1 / 60.0f, in);
                        hit = now.near < 178 || (!wide && (!s.game->world().get(id)->present() || passed() > before));
                    }
                    flies(goal, now.near, now.above, [&] { return hit = hit || (!wide && passed() > before); });
                    r.near = now.near, r.above = now.above, r.fastest = now.fastest;
                };
                std::vector<Run> runs;
                const auto better = [](const Run& a, const Run& b) { return a.sure != b.sure ? a.sure > b.sure : a.near < b.near; };
                for (int n = 0; n < many && !hit; ++n) {
                    Run r;
                    if (runs.size() < 8 || n < many / 2) {
                        const float round = any(-kPi, kPi), far = any(200, 3500);
                        r.spot = dice() % spots.size();
                        // Mostly from higher up, if there is any such place.
                        for (int k = 0; k < 40 && wide && n % 4 && spots[r.spot].z < goal.z; ++k) r.spot = dice() % spots.size();
                        r.by = goal + Vec3{std::cos(round) * far, std::sin(round) * far, 0}, r.turns = dice() % 3 != 0, r.speed = most * any(0.3f, 1.4f);
                    } else {
                        const float loose = std::max(0.08f, 1.5f * (1 - float(n) / float(many)));
                        r = runs[size_t(dice() % std::min<size_t>(runs.size(), 12))], r.near = 1e9f, r.fastest = 0, r.sure = 0;
                        if (dice() % 2) r.spot = std::min(spots.size() - 1, r.spot + dice() % 5 - std::min<size_t>(r.spot, 2));
                        r.by += Vec3{loose * any(-400, 400), loose * any(-400, 400), 0}, r.speed *= 1 + loose * any(-0.15f, 0.15f);
                    }
                    drive(r, {}, 0);
                    if (hit && wide) {
                        for (int k = 0; k < 8; ++k) {
                            Run again = r;
                            again.near = 1e9f, hit = false;
                            drive(again, {any(-90, 90), any(-90, 90), 0}, any(-0.06f, 0.06f));
                            r.sure += hit;
                        }
                        hit = r.sure >= 6;
                    }
                    runs.push_back(r);
                    if (n >= many / 2 - 1) std::sort(runs.begin(), runs.end(), better), runs.resize(std::min<size_t>(runs.size(), 40));
                    if (hit || n + 1 == many) {
                        std::sort(runs.begin(), runs.end(), better);
                        for (size_t k = 0; k < runs.size() && k < (hit ? 1u : 4u); ++k) {
                            std::string way;
                            for (const Vec3& q : wayTo(spots, onto, runs[k].spot)) way += (way.empty() ? "" : ">") + std::to_string(int(q.x)) + "," + std::to_string(int(q.y)) + "," + std::to_string(int(q.z));
                            std::printf("          %s: %s %s ", hit ? "REACHED" : "missed", name.c_str(), way.c_str());
                            if (runs[k].turns) std::printf("%.0f,%.0f,%.0f", double(runs[k].by.x), double(runs[k].by.y), double(goal.z));
                            else std::printf("-");
                            std::printf(" %.0f; %.0f fast, passed %.0f away, %.0f above, %d of 8 sure\n", double(runs[k].speed), double(runs[k].fastest), double(runs[k].near), double(runs[k].above), runs[k].sure);
                        }
                    }
                }
                if (!hit) fail("leap " + name);
                continue;
            }
            for (const float far : {2600.0f, 4200.0f, 1400.0f})
                for (int side = 0; side < 24 && e && !hit; ++side) attempt(float(side) * kPi / 12, far);
            // Then where the ground makes a ramp that points at it: where a throw from there would pass how closely.
            if (e && !hit) {
                const auto height = [&](Vec3 p, float& z) {
                    TraceHit ground;
                    const bool any = s.game->solids().trace(p + Vec3{0, 0, 200}, p - Vec3{0, 0, 2500}, kContentsSolid, ground);
                    z = ground.position.z;
                    return any;
                };
                struct Way {
                    float miss, yaw, from, speed;
                };
                std::vector<Way> ways;
                const float fast = s.game->car()->vehicle.spec().maxSpeed;
                for (int side = 0; side < 180; ++side) {
                    const float yaw = float(side) * kPi / 90;
                    const Vec3 way = forwardFromAngles(yaw, 0);
                    Way best{1e9f, yaw, 0, 0};
                    for (float d = 200; d < 2200; d += 40) {
                        float z0 = 0, z1 = 0, z2 = 0;
                        const Vec3 lip = goal - way * d;
                        if (!height(lip - way * 90, z0) || !height(lip, z1) || !height(lip + way * 60, z2)) continue;
                        const float slope = (z1 - z0) / 90;
                        if (slope < -0.15f || (z2 - z1) / 60 > slope - 0.1f) continue;
                        for (const float share : {0.35f, 0.45f, 0.55f, 0.7f, 0.85f, 1.0f, 1.2f}) {
                            const float across = fast * share / std::sqrt(1 + slope * slope), t = d / across;
                            const float miss = std::fabs(z1 + kMiddle + across * slope * t - 0.5f * kFall * t * t - goal.z);
                            if (miss < best.miss) best = {miss, yaw, d, fast * share};
                        }
                    }
                    if (best.miss < 100) ways.push_back(best);
                }
                std::sort(ways.begin(), ways.end(), [](const Way& x, const Way& y) { return x.miss < y.miss; });
                std::printf("          %zu ways with a ramp or an edge\n", ways.size());
                for (const float run : {1.0f, 0.6f, 1.6f})
                    for (size_t i = 0; i < ways.size() && i < 40 && !hit; ++i) attempt(ways[i].yaw, ways[i].from + clampf(ways[i].speed * ways[i].speed / 900, 300, 2600) * run, ways[i].speed);
            }
            if (!hit) std::printf("          nearest: %.0f (%.0f above it, at most %.0f fast of %.0f), from %.0f away, heading %.0f\n", double(best), double(bestAt.z), double(bestFast), double(s.game->car()->vehicle.spec().maxSpeed), double(bestFar), double(bestYaw * 180 / kPi)), fail("leap " + name);
        } else if (c == "leaves") {
            s.leaves = word() == "on";
        } else if (c == "gun") {
            s.gun = word() == "on";
        } else if (c == "memory") {
            s.printMemory(word());
        } else if (c == "deeds") {
            if (!s.game->deeds()) continue;
            std::vector<Achievement> all = readAchievements(*s.game->assets().decls);
            judge(all, *s.game->deeds(), *s.game);
            for (const Achievement& a : all) std::printf("          %s %d of %d%s  %s\n", a.id.c_str(), a.have, a.need, a.done ? " done" : "", (s.game->assets().strings.get(a.title) + ": " + s.game->assets().strings.get(a.text)).c_str());
            // What is missing for each.
            for (const Achievement& a : all) {
                if (a.done) continue;
                const Deeds& d = *s.game->deeds();
                Story* const story = s.game->story();
                for (const auto& i : a.stats) if (d.count(i.name) < i.count) std::printf("LACKS %s %s %d of %d%s\n", a.id.c_str(), i.name.c_str(), d.count(i.name), i.count, a.allStats ? "" : " or");
                for (const auto& i : a.items) if (const int n = std::max(story ? story->count(i.name) : 0, d.count("item/" + i.name)); n < i.count) std::printf("LACKS %s %s %d of %d\n", a.id.c_str(), i.name.c_str(), n, i.count);
                for (const std::string& r : a.races) if (!d.count("won/" + r)) std::printf("LACKS %s race %s%s\n", a.id.c_str(), r.c_str(), a.allRaces ? "" : " or");
                for (const std::string& j : a.jobs) if (!story || story->jobs().state(j) != JobState::Completed) std::printf("LACKS %s job %s\n", a.id.c_str(), j.c_str());
                for (const std::string& q : a.places) if (!d.count("place/" + q)) std::printf("LACKS %s place %s\n", a.id.c_str(), q.c_str());
                for (const std::string& o : a.others) if (!d.count("reached/" + o)) std::printf("LACKS %s %s\n", a.id.c_str(), o.c_str());
            }
            std::printf("%s", s.game->deeds()->text().c_str());
        } else if (c == "hint") {
            const std::string name = word();
            Hint h;
            if (readHint(s.game->assets(), name, h)) std::printf("          %s, %.0f s: %s / %s\n", name.c_str(), double(h.seconds), h.touch.c_str(), h.pad.c_str());
            else std::printf("          %s: left out\n", name.c_str());
        } else if (c == "carry") {
            const std::string item = "vehicle/quickuse/" + word();
            const int had = s.game->inventory().count(item);
            for (int n = 0; n < 6 && s.game->driving() && had > 0 && s.game->inventory().count(item) == had; ++n) {
                CarGadgetDef d;
                if (readCarGadget(*s.game->assets().decls, item, d) && s.game->hud().throwable == s.game->assets().strings.get(d.name)) press(&GameInput::throwItem);
                else press(&GameInput::nextThrowable);
                run(0.8f, {});
            }
            if (s.game->inventory().count(item) != had - 1) fail(c + " " + item);
        } else if (c == "gunnext" || c == "repair") {
            press(c == "repair" ? &GameInput::heal : &GameInput::nextWeapon);
        } else if (c == "foes" || c == "gang" || c == "footcars" || c == "carthings" || c == "send" || c == "chase" || c == "ram" || c == "shotcar" || c == "wreck") {
            CarCombat* cars = CarCombat::of(*s.game);
            if (!cars) {
                fail(c);
                continue;
            }
            const auto foe = [&](const std::string& name, CarCombat::Foe& out) {
                for (CarCombat::Foe& f : cars->foes())
                    if (sameName(f.name, name)) return out = f, true;
                return false;
            };
            CarCombat::Foe f;
            if (c == "foes") {
                const float most = number(1e9f);
                static const char* const states[] = {"waits", "drives", "is a wreck", "is gone"};
                static const char* const minds[] = {"looks about", "on its round", "attacks"};
                const HudState h = s.game->hud();
                std::printf("%8.2f  own %.0f of %.0f, %d kinds of weapons, \"%s\" %d, lock %.1f, repairs %d\n", s.time(), double(h.vehicleHealth), double(h.vehicleMaxHealth), h.vehicleWeapons,
                            h.vehicleWeapon.c_str(), h.vehicleAmmo, double(h.vehicleLock), h.repairs);
                for (const CarCombat::Foe& o : cars->foes())
                    if (const float d = length(o.at - s.game->playerFeet()); d < most)
                        std::printf("          %s %s, %s %s, health %.0f at (%.0f %.0f %.0f), %.0f away\n", o.name.c_str(), states[int(o.state)], minds[int(o.mind)], o.attack.c_str(), double(o.health), double(o.at.x),
                                    double(o.at.y), double(o.at.z), double(d));
            } else if (c == "send") {
                if (const std::string name = word(); !cars->start(*s.game, name)) fail("send " + name);
            } else if (c == "wreck") {
                ProjectileDef bang;
                bang.name = "wreck", bang.blast = 1e6f, bang.blastRadius = 300;
                if (const std::string name = word(); !foe(name, f) || f.state != CarCombat::Foe::State::Driving) fail("wreck " + name);
                else s.game->explode(bang, f.at + Vec3{0, 0, 60}, s.game->world().player());
            } else if (c == "carthings") {
                // What mines and the hover turret do to whoever is after him, and what it takes to ask for the picture then.
                const double end = s.time() + double(number(120));
                std::map<std::string, float> had;
                std::map<size_t, std::pair<double, int>> asked;
                Thumb thumb(clumsy, s.options.seed);
                DriveInput d;
                for (int i = 0; before(end) && s.game->driving(); ++i) {
                    float near = 4500;
                    for (const CarCombat::Foe& o : cars->foes()) {
                        const auto [at, first] = had.emplace(o.name, o.health);
                        const float away = length(o.at - s.game->car()->vehicle.position());
                        if (o.state == CarCombat::Foe::State::Driving) {
                            if (away < near) near = away, f = o;
                            if (o.health < at->second) std::printf("%8.2f  %s: %.0f, %.0f left, %.0f away\n", s.time(), o.name.c_str(), double(at->second - o.health), double(o.health), double(away));
                        } else if (o.state == CarCombat::Foe::State::Wreck && at->second > 0 && !first) std::printf("%8.2f  %s: %.0f, a wreck\n", s.time(), o.name.c_str(), double(at->second));
                        at->second = o.state == CarCombat::Foe::State::Wreck ? 0 : o.health;
                    }
                    GameInput in;
                    in.throwItem = near < 4500 && i % 90 == 0;
                    if (near < 4500) {
                        std::vector<RoadPoint> way(1);
                        way[0].position = f.at;
                        thumb.drive(s.game->car()->vehicle, way, false, d);
                        in.right = thumb.stick().x, in.forward = thumb.stick().y;
                    }
                    s.step(in);
                    const auto from = std::chrono::steady_clock::now();
                    size_t shown = 0;
                    for (int k = 0; k < 20; ++k) shown = s.game->hud().rivals.size();
                    std::pair<double, int>& sum = asked[shown];
                    sum.first += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count() / 20, ++sum.second;
                }
                for (const auto& [n, sum] : asked) std::printf("%8.2f  with %zu numbers: %.2f us each time, %d steps\n", s.time(), n, sum.first / sum.second, sum.second);
            } else if (c == "footcars") {
                // On foot, with what is in the hands: at the nearest that is under way, beside it if the missile finds it by itself.
                const double end = s.time() + double(number(60));
                int fired = 0;
                std::string whom;
                float left = 0;
                const auto told = [&] { if (fired > 0) std::printf("%8.2f  %s: %d shots, %.0f left of %.0f\n", s.time(), whom.c_str(), fired, double(foe(whom, f) && f.state == CarCombat::Foe::State::Driving ? f.health : 0), double(left)); };
                for (int clip = s.game->hud().clip; before(end) && !s.game->driving();) {
                    float nearest = 6000;
                    CarCombat::Foe to;
                    for (const CarCombat::Foe& o : cars->foes())
                        if (const float d = length(o.at - s.game->playerFeet()); o.state == CarCombat::Foe::State::Driving && d < nearest && s.game->solids().sees(s.game->playerEye(), o.at + Vec3{0, 0, 60} + normalize(s.game->playerEye() - o.at) * 200)) nearest = d, to = o;
                    if (!to.name.empty() && to.name != whom) told(), whom = to.name, left = to.health, fired = 0;
                    GameInput in;
                    if (!to.name.empty()) {
                        const HudState h = s.game->hud();
                        const bool seeks = s.game->gun().def().locks;
                        const Vec3 d = to.at + Vec3{0, 0, 30} - s.game->playerEye();
                        in.yaw = std::remainder(std::atan2(d.y, d.x) + (seeks ? 0.2f : 0) - s.game->yaw(), 2 * kPi), in.pitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - s.game->pitch();
                        in.fire = seeks ? h.lock >= 1 : int(s.time() * 4) % 8 == 0;
                        if (h.clip < clip) ++fired;
                        clip = h.clip;
                    }
                    s.step(in);
                }
                told();
            } else if (c == "gang") {
                // Whoever comes, one after the other, the nearest first; waits for them in between.
                const double begun = s.time(), end = begun + double(number(120));
                Thumb thumb(clumsy, s.options.seed);
                DriveInput d;
                std::string after;
                double since = 0, stuck = 0;
                int beaten = 0;
                while (before(end) && s.game->driving()) {
                    Vehicle& v = s.game->car()->vehicle;
                    const auto away = [&](const CarCombat::Foe& o) { return length(o.at - v.position()); };
                    const bool there = foe(after, f) && f.state == CarCombat::Foe::State::Driving && s.time() - since < 25;
                    if (!there) {
                        beaten += !after.empty() && foe(after, f) && f.state == CarCombat::Foe::State::Wreck;
                        after.clear();
                        float nearest = 7000;
                        for (const CarCombat::Foe& o : cars->foes())
                            if (o.state == CarCombat::Foe::State::Driving && away(o) < nearest) nearest = away(o), after = o.name, f = o, since = s.time();
                    }
                    GameInput in;
                    in.heal = s.game->hud().vehicleHealth < 0.4f * s.game->hud().vehicleMaxHealth && int(s.time() * 4) % 2 == 0;
                    if (!after.empty()) {
                        std::vector<RoadPoint> way(1);
                        way[0].position = f.at;
                        if (away(f) > 2500) way = s.assets.roads.route(v.position(), f.at), way.push_back({f.at, 300});
                        thumb.drive(v, way, false, d);
                        in.right = thumb.stick().x, in.forward = thumb.stick().y, in.fire = s.game->hud().vehicleLock >= 1 || away(f) < 1500;
                        stuck = v.stuck() ? stuck + 1.0 / kTicksPerSecond : 0;
                        if (stuck > 2) in.recover = true, stuck = 0;
                        if (away(f) > 2500) thumb.restart();
                    } else if (std::fabs(v.speed()) > 40) {
                        in.forward = v.speed() > 0 ? -1.0f : 1.0f;
                    }
                    s.step(in);
                }
                std::printf("%8.2f  hunted for %.0f s, %d beaten, the own vehicle %.0f\n", s.time(), s.time() - begun, beaten, double(s.game->hud().vehicleHealth));
            } else if (c == "chase" || c == "ram") {
                const std::string name = word();
                const double begun = s.time(), end = begun + double(number(30));
                if (!s.game->driving() || !foe(name, f)) {
                    fail(c + " " + name);
                    continue;
                }
                Thumb thumb(clumsy, s.options.seed);
                DriveInput d;
                double stuck = 0;
                while (before(end) && s.game->driving() && foe(name, f) && f.state == CarCombat::Foe::State::Driving) {
                    Vehicle& v = s.game->car()->vehicle;
                    std::vector<RoadPoint> way(1);
                    way[0].position = f.at;
                    thumb.drive(v, way, false, d);
                    GameInput in;
                    in.right = thumb.stick().x, in.forward = thumb.stick().y, in.fire = c == "chase";
                    stuck = v.stuck() ? stuck + 1.0 / kTicksPerSecond : 0;
                    if (stuck > 3) in.recover = true, stuck = 0;
                    s.step(in);
                }
                std::printf("%8.2f  after %.1f s %s has %.0f left, the own vehicle %.0f\n", s.time(), s.time() - begun, name.c_str(), double(f.health), double(s.game->hud().vehicleHealth));
            } else {
                const std::string who = word(), name = word();
                const float angle = radians(number(30)), distance = number(330);
                std::vector<Game::Car*> all = s.game->otherCars();
                const Vehicle* v = who == "mine" && s.game->car() ? &s.game->car()->vehicle : nullptr;
                for (Game::Car* o : all)
                    if (const Entity* e = s.game->world().get(o->entity); e && sameName(e->name, who)) v = &o->vehicle;
                if (!v) {
                    fail("shotcar " + who);
                    continue;
                }
                GameView from = s.game->view();
                const float yaw = v->yaw() + angle;
                from.eye = v->middle() + Vec3{std::cos(yaw) * distance, std::sin(yaw) * distance, distance * 0.3f};
                from.yaw = yaw + kPi, from.pitch = -0.27f, from.roll = 0;
                s.shot(name, &from);
            }
        } else if (c == "entry") {
            // Off to a race without anybody who would take the entry; "travel MAP" is next.
            RaceDef def;
            const std::string name = word();
            if (!s.campaign || !readRace(*s.assets.decls, name, def) || !enterRace(*s.assets.decls, s.campaign->story(), def, 1, s.game->world().map(), "")) fail("entry " + name);
        } else if (c == "event") {
            // What a mission needs from the board that is open: a race and what it pays, or what is bought for that. Then back.
            Screen* const board = s.game->screen();
            if (!board) continue;
            const auto rows = [&](const std::string& kind) {
                std::vector<std::string> out;
                for (const Widget& w : board->page({874, 402}).widgets)
                    if (w.kind == Widget::Kind::Row && w.id.compare(0, kind.size(), kind) == 0) out.push_back(w.id);
                return out;
            };
            const auto isOn = [&](const char* id) {
                const Page page = board->page({874, 402});
                return std::any_of(page.widgets.begin(), page.widgets.end(), [&](const Widget& w) { return w.id == id && w.enabled; });
            };
            const auto wants = [&](const char* job) { return std::string(jobStateName(s.game->world().jobs().state(std::string("jobs/wasteland1/wellspring/") + job))) == "ACCEPTED"; };
            bool drives = isOn("do race") && wants("winsponsoredrace");  // that lies on top
            if (!drives && wants("armingdunebuster")) {
                const std::string guns = "inventory/vehicleupgrades/class2/dunebuster/weapons_machine_guns";
                if (const std::vector<std::string> has = rows(guns); !has.empty()) {
                    s.pressOn(*board, guns), board->page({874, 402});
                    if (isOn("do buy")) s.pressOn(*board, "do buy"), std::printf("%8.2f  event: buys the guns\n", s.time());
                    continue;
                }
                // Against the clock first, as that asks for no weapons; another one each time.
                std::vector<std::string> open;
                for (const bool clock : {true, false})
                    for (const std::string& id : rows("races/"))
                        if ((id.find("timetrial") != std::string::npos) == clock && (s.pressOn(*board, id), isOn("do race"))) open.push_back(id);
                if (!open.empty()) {
                    const std::string& id = open[size_t(raced++) % open.size()];
                    board->page({874, 402}), s.pressOn(*board, id), drives = true;
                    std::printf("%8.2f  event: drives %s\n", s.time(), id.c_str());
                }
            }
            if (!drives) continue;
            const char* const next[] = {"press", "do race", "wait", "0.5", "try", "travel", "try", "race", "1", "600", "wait", "5", "close", "wait", "1", "try", "travel"};
            todo.insert(todo.begin() + std::ptrdiff_t(at), std::begin(next), std::end(next));
        } else if (c == "racemenu") {
            // What the menu can do in a race, from between two steps: "again" or "leave".
            Race* race = Race::of(*s.game);
            const bool again = word() == "again";
            if (!race) {
                fail("racemenu: there is none");
                continue;
            }
            again ? race->restart(*s.game) : race->leave(*s.game);
            if (s.asks) s.askAll();
        } else if (c == "race" || c == "racers") {
            // Another one drives, that well (1 is as good as the others), for so many seconds or until the end.
            Race* race = Race::of(*s.game);
            if (!race || race->racers().empty()) {
                fail(c + ": there is none"), number(0), number(0);
                continue;
            }
            if (c == "race") {
                const float skill = number(1);
                const double end = s.time() + double(number(600));
                if (skill <= 0) {  // only tells of the line
                    const RaceLine& l = race->course().line;
                    for (float at = 0; at < l.length(); at += 200) {
                        const RaceLine::Place p = l.at(at);
                        std::printf("          %.0f: (%.0f %.0f %.0f) width %.0f, radius %.0f, %.0f mph\n", double(at), double(p.at.x), double(p.at.y), double(p.at.z), double(p.width), double(std::fabs(p.bend) > 1e-5f ? 1 / p.bend : 0), double(std::min(200.0f, l.speedAt(at, 900, 700) / 17.6f)));
                    }
                    continue;
                }
                race->selfDriving(true, skill);
                // He uses what the race hands out as anybody would: the shield once he is hit, a mine for whoever is close
                // behind, bombs for whoever is before him.
                std::map<std::string, std::string> called;
                for (const RaceDef::Item& i : race->race().items)
                    if (CarGadgetDef d; readCarGadget(*s.assets.decls, i.item, d)) called[s.assets.strings.get(d.name)] = i.item;
                constexpr float tick = 1.0f / kTicksPerSecond;
                float whole = 0, hit = 0, last = 0;
                bool pressed = false;
                while (race->phase() != Race::State::Over && race->phase() != Race::State::Left && s.time() < end) {
                    GameInput in;
                    const HudState hud = s.game->hud();
                    in.fire = race->race().weapons && (hud.vehicleLock >= 1 || (hud.vehicleWeapon != "" && hud.vehicleLock == 0 && s.time() - std::floor(s.time()) < 0.5));
                    in.heal = hud.repairs > 0 && hud.vehicleHealth < 0.4f * hud.vehicleMaxHealth;
                    hit = hud.vehicleHealth < whole ? 1 : hit - tick, whole = hud.vehicleHealth;
                    const Vehicle& me = s.game->car()->vehicle;
                    bool follows = false, before = false;
                    for (size_t i = 1; i < race->racers().size() && race->racers()[i].vehicle; ++i) {  // none before the first step
                        const Vec3 to = rotate(conjugate(me.pose().rotation), race->racers()[i].vehicle->position() - me.position());
                        follows |= to.x < -300 && to.x > -1300 && std::fabs(to.y) < 220, before |= to.x > 600 && to.x < 6000 && std::fabs(to.y) < to.x;
                    }
                    const auto now = called.find(hud.throwable);
                    const auto wants = [&](const std::string& item) {
                        return item == "vehicle/quickuse/shield" ? hit > 0 && hud.vehicleHealth < 0.7f * hud.vehicleMaxHealth : item == "vehicle/quickuse/roverbomb" ? before : follows;
                    };
                    last += tick;
                    if (!pressed && last > 1.5f && hud.throwables > 0 && now != called.end()) {
                        if (wants(now->second)) in.throwItem = true, last = 0;
                        else if (std::any_of(called.begin(), called.end(), [&](const auto& c) { return wants(c.second); })) in.nextThrowable = true, last = 1.4f;
                    }
                    pressed = in.throwItem || in.nextThrowable;
                    s.step(in);
                }
                race->selfDriving(false);
            }
            std::printf("%8.2f  %.2f s since the start\n", s.time(), double(race->seconds()));
            for (const Race::Racer& r : race->racers()) {
                const Vec3 p = r.vehicle->position();
                std::printf("          %d. %s: %d gates, at %.0f (%.0f %.0f %.0f), %.0f mph, best lap %.2f, finished %.2f, %d points, shot %d\n", r.place, r.name.empty() ? "the player" : r.name.c_str(), r.passed,
                            double(r.along), double(p.x), double(p.y), double(p.z), double(r.vehicle->speed() / 17.6f), double(r.bestLap), double(r.finished), r.points, r.wrecks);
            }
        } else if (c == "thumb") {
            clumsy = number(0.5f), boost = number(0) > 0;
        } else if (c == "deliver") {
            // From one mailbox, or meteor, to the next as the arrow has them.
            const double end = s.time() + double(number(300));
            through = at < todo.size() && todo[at] == "through" && ++at;
            GamePart* part = s.game->part("meteors");
            if (!part || !part->busy()) part = s.game->part("stanley");
            for (Vec3 to; part && s.game->driving() && before(end) && part->goal(*s.game, to);) {
                const double was = s.time();
                driveTo(to, end, 60, [&] {
                    Vec3 now = to;
                    return !part->goal(*s.game, now) || length(now - to) > 1;
                });
                if (s.time() <= was) s.step({});  // he is there and does not have it yet: without this no time would ever pass
            }
        } else if (c == "courier") {
            const double end = s.time() + double(number(300));
            const float grip = number(1700);
            Courier courier(grip, int(clampf(number(45), 0, 500)));
            GamePart* const part = s.game->part("stanley");
            for (Vec3 to; part && s.game->driving() && before(end) && part->goal(*s.game, to);) {
                // Which one is likely to be next: the nearest by the roads.
                Vec3 next;
                float least = std::numeric_limits<float>::max();
                for (const Entity& e : s.game->world().entities())
                    if (e.className == "idProp_GameStateInt" && e.active && e.present() && std::hypot(e.origin.x - to.x, e.origin.y - to.y) > 10)
                        if (const float effort = WayGuide::effort(s.assets.roads, to, e.origin, true, {}, true); effort < least) least = effort, next = e.origin;
                courier.set(s.assets.roads, s.game->playerFeet(), to, least < std::numeric_limits<float>::max() ? &next : nullptr);
                double slow = s.time();
                for (Vec3 now = to; s.game->driving() && before(end) && part->goal(*s.game, now) && length(now - to) < 1;) {
                    const Vehicle& v = s.game->car()->vehicle;
                    const DriveInput d = courier.step(v);
                    GameInput in;
                    in.right = d.steer, in.throttle = d.throttle != 0 ? d.throttle : 0.001f, in.boost = d.boost, in.handbrake = d.handbrake;
                    if (std::fabs(v.speed()) > 150) slow = s.time();
                    if (s.time() - slow > 6) in.recover = true, slow = s.time();
                    s.step(in);
                }
            }
        } else if (c == "miss") {
            while (at < todo.size())
                if (Entity* const e = s.game->world().find(todo[at])) {
                    e->touchable = false, passedBy.push_back(todo[at++]);
                    // How much room there is beside it, as a leap or a step to the side may do for that.
                    const Aabb& b = e->clipBounds;
                    const Vec3 mid = (b.min + b.max) * 0.5f;
                    float room[6];
                    for (int k = 0; k < 6; ++k) {
                        Vec3 to = mid;
                        to[k / 2] += k % 2 ? 1000.0f : -1000.0f;
                        TraceHit hit;
                        const float half = (b.max[k / 2] - b.min[k / 2]) * 0.5f;
                        room[k] = (s.game->solids().trace(mid, to, kContentsSolid | kContentsPlayerClip, hit) ? length(hit.position - mid) : 1000.0f) - half;
                    }
                    std::printf("          %s: (%.0f %.0f %.0f) to (%.0f %.0f %.0f), room beside it x %.0f %.0f, y %.0f %.0f, below %.0f, above %.0f\n", e->name.c_str(), double(b.min.x), double(b.min.y), double(b.min.z), double(b.max.x), double(b.max.y), double(b.max.z), double(room[0]),
                                double(room[1]), double(room[2]), double(room[3]), double(room[4]), double(room[5]));
                } else break;
        } else if (c == "notice") {
            for (const std::string& n : passedBy)
                if (Entity* const e = s.game->world().find(n)) e->touchable = true, std::printf("          %s: %s\n", n.c_str(), e->present() ? "still there" : "gone");
            passedBy.clear();
        } else if (c == "steer") {
            // By hand: how far the pedal is down, where the wheel is, and for how long.
            GameInput in;
            in.throttle = number(0), in.right = number(0);
            if (in.throttle > 1) in.throttle = 1, in.boost = true;
            const Vec3 from = s.game->playerFeet();
            run(number(1), in);
            const Vec3 p = s.game->playerFeet();
            std::printf("%8.2f  steered from (%.0f %.0f %.0f) to (%.0f %.0f %.0f), %.0f units, facing %.0f\n", s.time(), double(from.x), double(from.y), double(from.z), double(p.x), double(p.y),
                        double(p.z), double(length(p - from)), s.game->car() ? double(s.game->car()->vehicle.yaw() * 180 / kPi) : 0);
        } else if (c == "drive" || c == "ride" || c == "walk") {
            const std::string name = word();
            const double begun = s.time(), end = begun + double(number(180));
            Vec3 p;
            if (!place(name, p) || (c != "walk") != s.game->driving()) {
                fail(c + " " + name);
                continue;
            }
            if (c != "walk") {
                driveTo(p, end, 60);
                if (!s.game->car()) continue;
                const Vec3 at = s.game->car()->vehicle.position();
                if (getOff) std::printf("%8.2f  no road for vehicles to %s: the rest from (%.0f %.0f %.0f) is on foot\n", s.time(), name.c_str(), double(getOff->x), double(getOff->y), double(getOff->z)), p = *getOff;
                if (c == "drive" && length(Vec3{at.x - p.x, at.y - p.y, 0}) > 700) fail("drive " + name + ": did not arrive"), s.state();
            } else {
                std::vector<RoadPoint> way = s.assets.roads.route(s.game->playerFeet(), p, RoadNetwork::Use::Walk);
                way.push_back({p, 200});
                for (const RoadPoint& r : way) {
                    const auto far = [&](Vec3 q) { return length(Vec3{q.x - s.game->playerFeet().x, q.y - s.game->playerFeet().y, 0}); };
                    while (far(r.position) > 40 && before(end)) s.step(s.bot->straight(r.position));
                }
                s.step({});
                if (!s.bot->arrived(p, 60)) fail("walk " + name + ": did not arrive"), s.state();
            }
        } else if (c == "travel" || c == "visitmap") {
            const std::string map = word();
            if (c == "visitmap") {
                if (!s.campaign) {
                    fail("visitmap: only in the campaign");
                    continue;
                }
                s.campaign->story().goTo(map, "");
            } else {
            fends(20);
            double end = s.time() + 10;
            int lives = 5;
            // Look about for the sign that has the button.
            while (s.campaign && !s.game->leaving() && before(end)) {
                if (!s.game->playerAlive() && lives-- <= 0) break;
                if (!s.game->playerAlive()) {
                    // Shot before the door: that leads back a bit, and the arrow here again.
                    std::printf("%8.2f  died at the door\n", s.time());
                    while (!s.game->playerAlive() && !s.game->leaving()) s.step({});
                    run(0.6f, {});
                    for (const double tired = s.time() + 120; !atGoal() && s.game->playerAlive() && before(tired);) along(true);
                    end = s.time() + 10;
                    continue;
                }
                if (s.campaign->story().leaving()) run(0.1f, {});
                else if (Screen* garage = s.game->screen()) {
                    // Drive out; and what has come up meanwhile, such as the end of a round, is only closed.
                    bool leads = false;
                    for (const Widget& w : garage->page({874, 402}).widgets) leads |= w.id == "do leave" && w.enabled;
                    if (leads && !garageKey.empty()) {
                        s.pressOn(*garage, garageKey), garage->page({874, 402});
                        std::printf("%8.2f  drives out with %s\n", s.time(), garageKey.c_str());
                    }
                    if (leads) s.pressOn(*garage, "do leave");
                    else s.pressOn(*garage, "close");
                    run(0.2f, {});
                } else if (transitionAt(s.game->world(), s.game->playerFeet(), s.game->yaw()) != kNoEntity) press(&GameInput::use);
                else if (s.time() > end - 7 && s.time() < end - 3 && s.game->hud().way && !s.game->driving()) along(false);  // to the very end of the marks, and looks about again there
                else {
                    GameInput in;
                    in.yaw = 0.05f;
                    s.step(in);
                }
            }
            if (!s.campaign || !s.game->leaving()) {
                fail("travel"), s.state();
                continue;
            }
            }
            if (s.piles) s.printMemory("before " + map);
            s.campaign->leave(*s.game);
#ifdef __linux__
            if (twins.on() && twins.every <= 0 && !saveFile.empty()) {
                if (!s.campaign->write(s.campaign->pack(), error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
                s.assets.settle();
                s.game->restThreads(), s.restSound();
                if (twins.part(s.gameDir, saveFile, s.campaign->map(), s.deeds.text(), saveFile)) {
                    // Nothing that the test player remembers from before.
                    s.campaign->setSaveFile(saveFile), todo = twins.plan, at = 0, s.steps = 0, stop = false, trying = false;
                    doors.clear(), since.clear(), entered.clear(), garageKey.clear(), diedBefore = s.deaths = 0;
                    stoodAt = {}, stoodSince = asideUntil = 0, upSince = -9, aside = 1, tries = 0;
                    if ((twins.loads && !s.campaign->resume(error)) || !s.begin(error, false)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
                    continue;
                }
            }
#endif
            // As if the program ended on the way; or as the app does it while it runs.
            if (!saveFile.empty() && (!s.campaign->write(s.campaign->pack(), error) || (!s.neverLoads && !s.campaign->resume(error)))) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
            if (!s.begin(error, false)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
            if (s.campaign->map() != map) fail("travel: this is " + s.campaign->map());
            // Not on a race track: nothing is saved there, and waiting for that would lose the race.
            if (s.loadsOften && s.campaign->map().compare(0, 12, "game/tracks/") != 0) {
                const std::vector<std::string> more{"wait", "2", "try", "resume"};
                todo.insert(todo.begin() + std::ptrdiff_t(at), more.begin(), more.end());
            }
        } else if (c == "restart") {
            if (!s.game->failed()) {
                if (!trying) fail("restart: nothing failed");
            } else if (!s.campaign || !s.campaign->resume(error) || !s.begin(error, s.campaign->fits(s.assets))) return std::fprintf(stderr, "restart: %s\n", error.c_str()), 1;
        } else if (c == "killed") {
#ifdef __linux__
            if (s.ends.folder.empty()) return std::fprintf(stderr, "killed: only with --ends\n"), 2;
            {
                const double seconds = double(number(120));
                s.ends.arm(seconds, at + 1 < todo.size() && todo[at] == "in" ? (++at, word()) : "");
            }
#endif
        } else if (c == "monkey" || c == "commute") {
            // For so many seconds; "wild": also beside things that it did not walk to.
            const double seconds = c == "monkey" ? double(number(60)) : 0;
            const bool wild = at < todo.size() && todo[at] == "wild" && ++at;
            const uint32_t seed = s.options.seed * 1000003u + uint32_t(at);
            if (!s.campaign || saveFile.empty()) {
                fail("monkey: only in the campaign, with --save");
                continue;
            }
            const auto broke = [&](const std::string& what) { std::printf("%8.2f  MONKEY %s: %s\n", s.time(), what.c_str(), error.c_str()), ++s.broken, std::fflush(stdout); };
            Monkey::Host host;
            host.game = [&]() -> Game& { return *s.game; };
            host.bot = [&]() -> Bot& { return *s.bot; };
            host.picture = [&](float dt, const GameInput& in) { s.appPicture(dt, in); };
            host.say = [&](const std::string& what) { std::printf("%8.2f  %s\n", s.time(), what.c_str()); };
            host.menu = [&](const std::string& what) {
                Campaign& c = *s.campaign;
                if (what == "picture") return s.shot("monkey"), s.pictures;
#ifdef __linux__
                if (what == "another slot" || what == "new game") {
                    // As the app does it, see saveTo: and newCampaign: there.
                    if (s.ends.folder.empty() || !s.ends.armed) return false;
                    const int to = int(s.ends.pick(app::kSaveSlots));
                    const std::string before = c.saveFile(), file = app::slotFile(s.ends.folder, to);
                    std::printf("ENDS %s in slot %d, was in %d\n", what.c_str(), to, s.ends.slot);
                    if (what == "another slot") {
                        if (!s.game->calm()) return false;
                        const std::vector<Entrance> entrances = c.story().entrances();
                        if (!c.write(c.pack(*s.game), error, file)) return broke("cannot save there"), false;
                        s.ends.wrote("last", *s.game, c, to);
                        if (file != before) copyEntrances(before, file, entrances), deleteSudden(before);
                        c.setSaveFile(saveFile = file), s.ends.useSlot(to);
                        return true;
                    }
                    if (s.game->canLeave() && !s.save(error)) broke("cannot save");
                    c.setSaveFile(saveFile = file), s.ends.useSlot(to);
                    c.newGame(s.ends.pick(2) ? Campaign::Beginning::Ark : Campaign::Beginning::Hagar);
                    s.forget();
                    if (!s.begin(error, false)) broke("cannot begin " + c.map()), std::exit(4);
                    return true;
                }
#endif
                if (what == "save") return s.save(error) || (broke("cannot save"), false);
                const std::string was = c.map();
                if (what == "travel") {
                    if (s.piles) s.printMemory("before " + c.map());
                    c.leave(*s.game);
                    if (!c.write(c.pack(), error)) broke("cannot save on the way");
#ifdef __linux__
                    // What there is now is what came along; where he stands is for the next level to say.
                    s.ends.travelled(*s.game, c, s.level);
#endif
                } else if (what == "entrance") {
                    const std::vector<std::string> files = c.entranceFiles();
                    SaveInfo info;
                    if (files.empty() || files[0].empty() || !c.saved(info, error, files[0])) return false;
                    if (!c.goBack(files[0], error)) return broke("cannot go back"), false;
                } else {
                    SaveInfo info;
                    if (!c.saved(info, error)) return false;
                    if (!c.resume(error)) return broke("cannot go on from the save"), false;
                }
                if (what == "anew") s.forget();
                if (!s.begin(error, what != "travel" && c.map() == was && c.fits(s.assets))) broke("cannot begin " + c.map()), std::exit(4);
                std::printf("          in %s, %s\n", c.map().c_str(), what.c_str());
                return true;
            };
            if (SaveInfo info; !s.campaign->saved(info, error)) s.save(error);  // so that there is one to go back to
            std::printf("%8.2f  monkey %u%s\n", s.time(), seed, wild ? ", wild" : "");
            Monkey monkey(host, seed, wild);
            failures += (c == "monkey" ? monkey.play(seconds) : monkey.commute()) + std::exchange(s.broken, 0);
            std::printf("%8.2f  the monkey is done\n", s.time());
        } else if (c == "guntable") {
            printGunTable(*s.game);
        } else if (c == "carstranger") {
            CarStranger who;
            who.game = [&]() -> Game& { return *s.game; };
            who.place = word();
            const std::string how = word();
            who.mixed = how == "mixed", who.things = how == "things";
            who.tryAll();
        } else if (c == "stranger") {
            Stranger who;
            who.game = [&]() -> Game& { return *s.game; };
            who.place = word();
            const std::string how = word();
            who.pockets = how != "empty", who.mixed = how == "mixed";
            who.tryAll();
        } else if (c == "throwbench") {
            throwBench(s);
        } else if (c == "bagtable") {
            printBagTable(*s.game);
        } else if (c == "carguntable") {
            printCarGunTable(*s.assets.decls);
        } else if (c == "racelife" || c == "racewild") {
            const std::string name = word();
            RaceLife life;
            life.rate = clampf(number(60), 20, 240), life.seed = s.options.seed * 7919u + uint32_t(at);
            if (!s.campaign || saveFile.empty()) {
                fail("racelife: only in the campaign, with --save");
                continue;
            }
            const auto wrong = [&](const std::string& what) { std::printf("%8.2f  RACE %s\n", s.time(), what.c_str()), ++failures, std::fflush(stdout); };
            RaceLife::Host host;
            host.game = [&]() -> Game& { return *s.game; };
            host.picture = [&](float dt, const GameInput& in) { s.appPicture(dt, in); };
            host.say = [&](const std::string& what) { std::printf("%8.2f  %s\n", s.time(), what.c_str()); };
            host.wrong = wrong;
            if (s.pictures) host.warn = [&] {
                if (const std::string what = s.lessPages(); !what.empty()) wrong(name + ": " + what);
            };
            host.menu = [&](const std::string& what) {
                Campaign& c = *s.campaign;
                const std::string was = c.map();
                const bool travels = what.rfind("travel", 0) == 0, anew = what == "travel anew" || what == "away";
                if (travels) {
                    c.leave(*s.game);
                    if (!c.write(c.pack(), error)) return wrong("cannot save on the way: " + error), false;
#ifdef __linux__
                    s.ends.travelled(*s.game, c, s.level);
#endif
                } else if (what == "away" && s.game->canLeave() && !s.save(error)) return wrong("cannot save: " + error), false;
                if ((!travels || anew) && !c.resume(error)) return wrong("cannot go on from the save: " + error), false;
                if (anew) s.forget();
                if (!s.begin(error, !travels && !anew && c.map() == was && c.fits(s.assets))) wrong("cannot begin " + c.map() + ": " + error), std::exit(4);
                return true;
            };
            c == "racewild" ? life.wild(host, name) : life.play(host, name);
            failures += std::exchange(s.broken, 0);
            s.printMemory("after " + name);
        } else if (c == "fiddle") {
            // "fiddle N": moves N things in the settings; "fiddle N back": and all as it was before the next step.
            const int n = int(number(1));
            const bool back = at < todo.size() && todo[at] == "back" && ++at;
            const app::Settings was = s.settings.value_or(app::Settings());
            const std::string moved = s.fiddle(moves, n);
            if (back) s.settings = was, s.apply();
            std::string now = s.settings->text();
            std::replace(now.begin(), now.end(), '\n', ',');
            std::printf("%8.2f  moved %s\nsettings are %s\n", s.time(), moved.c_str(), now.c_str());
        } else if (c == "copied") {
            // The text that the app would have copied here, but for what only a device knows.
            app::FeedbackFacts f;
            f.about = "rage_play", f.settings = s.settings.value_or(app::Settings()), f.difficulty = app::MenuFacts().difficulties[size_t(s.options.skill)];
            f.place = s.assets.map + (s.campaign ? s.campaign->keeps() ? " (story)" : " (tried)" : "");
            const Vec3 p = s.game->playerFeet();
            f.where = std::to_string(int(p.x)) + " " + std::to_string(int(p.y)) + " " + std::to_string(int(p.z)), f.next = s.game->hud().objective;
            f.doings.assign(s.did.end() - std::ptrdiff_t(std::min<size_t>(s.did.size(), 20)), s.did.end());
            std::printf("%s", app::reportText(f).c_str());
        } else if (c == "newgame" || c == "mygame" || c == "tryout") {
            const std::string what = c == "mygame" ? std::string() : word();
            const std::string file = c == "newgame" || (c == "mygame" && at < todo.size() && todo[at].find(".sav") != std::string::npos) ? word() : std::string();
            if (!own || (c == "newgame" && file.empty())) {
                fail(c + ": only in the campaign, and with a file");
                continue;
            }
            if (!putAway()) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
            loadedFor = s.campaign;
            if (c == "tryout") {
                const std::shared_ptr<Campaign> t = own->trying(what, s.options.seed);
                if (!t) {
                    fail("tryout: no " + what);
                    continue;
                }
                s.campaign = t, s.tryWatch = TryOutWatch(*findTryOut(what)), s.tryOver = false;
            } else {
                s.campaign = own;
                if (!file.empty()) own->setSaveFile(saveFile = file);
                if (c == "newgame") s.forget(), own->newGame(what == "ark" ? Campaign::Beginning::Ark : Campaign::Beginning::Hagar);
                else if (!own->resume(error)) return std::fprintf(stderr, "mygame: %s\n", error.c_str()), 1;
            }
            if (!fromMenu(c + " " + what)) return std::fprintf(stderr, "%s: %s\n", c.c_str(), error.c_str()), 1;
        } else if (c == "goon") {
            // As the menu does it: on from the last save, in the level that is still there. "fresh": with nothing left of before.
            const std::string was = s.campaign ? s.campaign->map() : "";
            const bool fresh = at < todo.size() && todo[at] == "fresh" && ++at;
            if (!s.campaign || !s.campaign->resume(error)) {
                fail("goon: " + error);
                continue;
            }
            if (fresh) s.forget();
            if (!s.begin(error, s.campaign->map() == was && s.campaign->fits(s.assets))) return std::fprintf(stderr, "goon: %s\n", error.c_str()), 1;
            std::printf("on from the last save\n");
        } else if (c == "entrances") {
            // Once for each level on the way: to where it was entered, then to where the one before was, and on from there.
            if (!s.campaign) {
                fail("entrances: only in the campaign");
                continue;
            }
            // He may walk out again at once by the door that he came in by, so it is not levels that are counted.
            if (!entered.insert(s.campaign->map() + "|" + s.game->hud().objective).second) continue;
            const std::vector<std::string> files = s.campaign->entranceFiles();
            std::printf("%8.2f  entrances of %s: %zu\n", s.time(), s.campaign->map().c_str(), files.size());
            std::vector<std::string> more{"try", "stuck", "0", "state", "try", "arrow", "30"};
            if (files.size() > 1 && !files[1].empty()) more.insert(more.end(), {"try", "stuck", "1", "state"});
            todo.insert(todo.begin() + std::ptrdiff_t(at), more.begin(), more.end());
        } else if (c == "gone") {
            // The app ends without warning: what is on the disk is all there is.
            std::printf("%8.2f  gone\n", s.time());
            std::fflush(nullptr);
            ::_exit(0);
        } else if (c == "stuck") {
            // As the menu does it: to where the player came into this level, 0, or into the one before, 1.
            const size_t which = size_t(number(0));
            const std::vector<std::string> files = s.campaign ? s.campaign->entranceFiles() : std::vector<std::string>();
            const std::string was = s.campaign ? s.campaign->map() : "";
            const double played = s.campaign ? s.campaign->story().playSeconds() : 0;
            if (which >= files.size() || files[which].empty()) {
                fail("stuck: no such entrance");
                continue;
            }
            if (!s.campaign->goBack(files[which], error) || !s.begin(error, s.campaign->map() == was && which == 0)) return std::fprintf(stderr, "stuck: %s\n", error.c_str()), 1;
            std::printf("%8.2f  back from %s after %.0f s to where %s was entered after %.0f s\n", s.time(), was.c_str(), played, s.campaign->map().c_str(), s.campaign->story().playSeconds());
        } else if (c == "friends") {
            World& w = s.game->world();
            std::vector<EntityId> all;
            for (const Entity& x : w.entities())
                if (x.present() && x.actor && !x.actor->dead && x.actor->kind == ActorKind::Ai) all.push_back(x.id);
            for (const EntityId id : all) {
                Entity* e = w.get(id);
                Bandit* const b = s.game->banditAt(id);
                if (!e || (b && b->quarry())) continue;
                const Vec3 at = b ? b->chest() : e->origin + Vec3{0, 0, 45};
                int near = 0;
                std::string harm;
                for (const Entity& x : w.entities()) {
                    const std::string decl = x.present() && x.target && x.fields.boolean("explodes") ? x.fields.text("explodeDamage") : std::string();
                    const Field* d = decl.empty() ? nullptr : w.decls().find("damage", decl);
                    if (!d) continue;
                    harm = decl;
                    near += length(x.origin - at) < float(d->number("edit.radius"));
                }
                const float had = std::exchange(e->actor->health, 1e6f);
                const auto taken = [&] { return double(1e6f - std::exchange(e->actor->health, 1e6f)); };
                ProjectileDef bomb;
                bomb.name = "test", bomb.blast = 500, bomb.blastRadius = 60;
                s.game->explode(bomb, at, w.player());
                const double own = taken();
                if (b) s.game->strikeBody(*b, nullptr, 500, at, {1, 0, 0}, w.player());
                const double shot = taken();
                if (!harm.empty()) blast(w, at, harm, w.player(), 0, kNoEntity, true);
                const char* what = !b ? "no fighter" : b->friendly() ? "friendly" : "at peace";
                std::printf("  FRIEND %s %s%s health %.0f, %d barrels beside; takes from explosions %.0f, from shots %.0f, from barrels %.0f\n", e->name.c_str(), what, e->actor->unhurt ? " (unhurt)" : "", double(had), near, own, shot, harm.empty() ? -1.0 : taken());
                e->actor->health = had;
            }
        } else if (c == "census") {
            // Everybody who may fight, for comparing.
            int up = 0;
            for (const auto& b : s.game->bandits()) {
                const Entity* e = s.game->world().get(b->entity());
                if (!e || !e->present() || b->dead()) continue;
                const Vec3 f = b->feet();
                std::printf("  here %s: %s at %.0f %.0f %.0f\n", e->name.c_str(), b->facts().c_str(), double(f.x), double(f.y), double(f.z)), ++up;
            }
            std::printf("  %d up\n", up);
        } else if (c == "surroundings") {
            printThings(*s.game, s.materials());
        } else if (c == "hollows") {
            printHollows(*s.game);
        } else if (c == "outandin") {
            // Off to another level and at once back again, without being there.
            if (!s.campaign || !s.game->canLeave()) {
                fail("outandin: not now");
                continue;
            }
            const std::string here = s.campaign->map(), spot = s.campaign->story().spot();
            s.campaign->story().goTo("game/wasteland1/wasteland1_none", "");
            s.campaign->leave(*s.game);
            s.campaign->story().goTo(here, spot);
            if (!s.campaign->story().goThere() || !s.begin(error, false)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        } else if (c == "resume" || c == "away") {
            if (!s.campaign) {
                fail("resume: only in the campaign");
                continue;
            }
            // The clock stands still while the next level is on its way.
            if (s.game->leaving()) {
                s.campaign->leave(*s.game);
                if (!s.campaign->write(s.campaign->pack(), error) || (!s.neverLoads && !s.campaign->resume(error)) || !s.begin(error, false)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
                continue;
            }
            const double end = s.time() + (c == "away" ? 0 : 45);
            while ((!s.game->calm() || s.game->hud().reloading) && before(end)) s.step(s.game->driving() ? GameInput() : s.bot->stay());
            if (c == "away" && !s.game->canLeave()) {
                fail("away: nothing would be saved");
                continue;
            }
            if (c == "resume" && !s.game->calm()) {
                // Out of rounds, perhaps. Then it leaves like somebody who puts the phone away.
                if (s.game->canLeave()) std::printf("%8.2f  left in the middle of a fight\n", s.time());
                else {
                    fail("resume: no peace for saving");
                    continue;  // the app saves nothing then
                }
            }
            if (s.neverLoads) {
                if (!s.save(error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
                continue;
            }
            const HudState was = s.game->hud();
            const Vec3 feet = s.game->playerFeet();
            const bool driving = s.game->driving();
            const Inventory::State things = s.game->inventory().state();
            if (!s.save(error) || !s.campaign->resume(error) || !s.begin(error, true)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
            // Before the first step: somebody lying near may come within reach as he settles, and have something on him.
            std::map<std::string, int> a = things.items, b = s.game->inventory().state().items;
            const int money = s.game->hud().money;
            for (int n = 0; n < 40; ++n) s.step({});
            const HudState is = s.game->hud();
            const float moved = length(s.game->playerFeet() - feet);
            std::printf("%8.2f  reloaded, %.0f units away\n", s.time(), double(moved));
            if (moved > 60 || s.game->driving() != driving || is.weapon != was.weapon || is.clip != was.clip || std::fabs(is.health - was.health) > 12 || money != was.money || a != b) {
                fail("resume: something is different");
                std::printf("          was %s with %d in it, health %d, money %d%s; is %s with %d, health %d, money %d%s\n", was.weapon.c_str(), was.clip, int(was.health), was.money, driving ? ", driving" : "", is.weapon.c_str(), is.clip, int(is.health),
                            money, s.game->driving() ? ", driving" : "");
                for (const auto& [name, count] : a)
                    if (b[name] != count) std::printf("          %s: was %d, is %d\n", name.c_str(), count, b[name]);
                s.state();
            }
        } else if (c == "job") {
            const std::string name = word(), to = word();
            const JobState state = to == "ACCEPTED" ? JobState::Accepted : to == "READYTOTURNIN" ? JobState::ReadyToTurnIn : to == "COMPLETED" ? JobState::Completed : JobState::None;
            if (state == JobState::None) fail("job " + name + ": no state " + to);
            else s.game->world().applyJob(name, state);
        } else if (c == "layer") {
            s.game->world().changeLayers({}, {word()});
            s.step({});
        } else if (c == "show") {
            const std::string who = word();
            if (const Entity* e = s.game->world().find(who)) s.game->world().setHidden(e->id, false);
            else fail("show " + who);
            s.step({});
        } else if (c == "until") {
            s.waitingFor = word();
            const double end = s.time() + double(number(20));
            while (!s.waitingFor.empty() && before(end)) s.step({});
            if (!s.waitingFor.empty()) fail("until " + s.waitingFor);
            s.waitingFor.clear();
        } else if (c == "state") {
            s.state();
        } else if (c == "box") {
            const std::string name = word();
            const Entity* e = s.game->world().find(name);
            if (!e) fail("box " + name);
            else std::printf("          %s: (%.0f %.0f %.0f) to (%.0f %.0f %.0f)%s\n", name.c_str(), double(e->clipBounds.min.x), double(e->clipBounds.min.y), double(e->clipBounds.min.z), double(e->clipBounds.max.x), double(e->clipBounds.max.y), double(e->clipBounds.max.z), e->present() ? "" : ", not there");
        } else if (c == "car") {
            if (const Game::Car* v = s.game->car()) {
                const Vec3 p = v->vehicle.position(), up = v->vehicle.up();
                std::printf("          the vehicle is at (%.0f %.0f %.0f), its roof towards %.2f %.2f %.2f, %s, %s%s, stands %.0f of %.0f\n", double(p.x), double(p.y), double(p.z), double(up.x), double(up.y), double(up.z), v->vehicle.canEnter(s.game->playerFeet()) ? "in reach" : "out of reach", v->vehicle.spec().entityDef.c_str(), v->vehicle.spec().throwsDriver ? ", throws one off" : "", double(s.game->hud().vehicleHealth), double(s.game->hud().vehicleMaxHealth));
            } else std::printf("          no vehicle here\n");
        } else if (c == "rests") {
            // Into each thing of the level that moves at times, as if it had come down on him: does he get out of all of them?
            std::vector<EntityId> all;
            for (const Entity& e : s.game->world().entities())
                if (e.present() && e.className == "idMover" && s.game->solids().boxOf(e.id).valid()) all.push_back(e.id);
            int in = 0, held = 0;
            for (const EntityId id : all) {
                const Aabb b = s.game->solids().boxOf(id);
                if (!b.valid() || !s.game->playerAlive()) continue;
                const Vec3 from{b.center().x, b.center().y, b.min.z + 30};
                TraceHit hit;
                if (!s.game->solids().trace(from, from - Vec3{0, 0, 300}, kContentsSolid, hit) || hit.normal.z < 0.7f) continue;
                const Vec3 at = hit.position + Vec3{0, 0, 1};
                const Capsule person{16, 88};
                if (s.game->solids().filledBy(Mover::Player, person, at) == kNoEntity) continue;
                ++in;
                s.game->placePlayer(at, 0);
                for (int n = 0; n < 24 && s.game->playerAlive() && s.game->solids().filledBy(Mover::Player, person, s.game->playerFeet()) != kNoEntity; ++n) {
                    GameInput way;
                    way.forward = 1;
                    GameInput turn;
                    turn.yaw = kPi / 2;
                    s.step(turn), run(0.5f, way);
                }
                const Vec3 p = s.game->playerFeet();
                const bool stays = s.game->playerAlive() && s.game->solids().filledBy(Mover::Player, person, p) != kNoEntity;
                held += stays;
                const Entity* const e = s.game->world().get(id);
                std::printf("%8.2f  %s in %s: from (%.0f %.0f %.0f) to (%.0f %.0f %.0f)\n", s.time(), stays ? "STAYS" : "gets out", e ? e->name.c_str() : "?", double(at.x), double(at.y), double(at.z), double(p.x), double(p.y), double(p.z));
            }
            std::printf("rests: %zu things that move, inside of %d, stays in %d\n", all.size(), in, held);
        } else if (c == "reaches") {
            // From where, if from anywhere, each of the things named in a file can be used or taken: by its place alone.
            std::ifstream file(word());
            const Capsule person;
            for (std::string name; std::getline(file, name);) {
                // Also those whose layer is not there yet, which find() passes over.
                const auto& all = s.game->world().entities();
                const auto it = std::find_if(all.begin(), all.end(), [&](const Entity& o) { return o.name == name; });
                const Entity* const e = it == all.end() ? nullptr : &*it;
                if (!e) {
                    std::printf("REACH %s: not in the level\n", name.c_str());
                    continue;
                }
                Vec3 at = !e->fields.text("inventoryDecl").empty() ? e->origin : s.game->gripOf(*e);
                if (e->clipBounds.valid() && length(e->clipBounds.center() - at) > 300) at = e->clipBounds.center();
                std::map<std::string, int> why;
                bool found = false;
                Vec3 stands;
                const LevelSolids::Query query(s.game->solids(), Mover::Player, s.game->world().player());
                const auto keeps = [&](Vec3 from) -> std::string {
                    TraceHit ground;
                    if (!s.game->solids().trace(from, from - Vec3{0, 0, 260}, kContentsSolid | kContentsPlayerClip, ground)) return "no floor";
                    if (ground.normal.z < 0.7f) return "too steep";
                    stands = ground.position + Vec3{0, 0, 1};
                    Contact wall;
                    return query.deepest(person, stands + Vec3{0, 0, 2}, 2, wall) ? "no room" : s.game->keepsFrom(stands, *e);
                };
                for (const float far : {40.f, 20.f, 60.f, 80.f, 100.f, 120.f, 150.f})
                    for (int k = 0; k < 72 && !found; ++k) {
                        const float turn = float(k / 3) * kPi / 12, up[] = {60, 20, 120};
                        const std::string what = keeps(at + Vec3{std::cos(turn) * far, std::sin(turn) * far, up[k % 3]});
                        if (found = what.empty(); !found) ++why[what];
                    }
                std::string reasons;
                for (const auto& [what, n] : why) reasons += " " + what + " " + std::to_string(n) + ";";
                std::printf("REACH %s %s %s%s%s at (%.0f %.0f %.0f):%s\n", found ? "ok" : "NOWHERE", name.c_str(), e->className.c_str(), e->active ? "" : " not there yet", e->hidden ? " hidden" : s.game->world().promptOf(*e) || e->className == "idDoor_Parametric" || !e->fields.text("inventoryDecl").empty() ? "" : " offers nothing now", double(at.x), double(at.y), double(at.z), found ? "" : reasons.c_str());
            }
        } else if (c == "blocks") {
            // What stands in the player's way here, apart from the level itself.
            const Vec3 at = s.game->playerFeet();
            const float far = number(150);
            for (const Aabb& b : s.game->solids().obstacles(Mover::Player))
                if (at.x > b.min.x - far && at.x < b.max.x + far && at.y > b.min.y - far && at.y < b.max.y + far && at.z > b.min.z - far && at.z < b.max.z + far) std::printf("          solid (%.0f %.0f %.0f) to (%.0f %.0f %.0f)\n", double(b.min.x), double(b.min.y), double(b.min.z), double(b.max.x), double(b.max.y), double(b.max.z));
            for (const Entity& e : s.game->world().entities()) {
                const Aabb b = e.present() ? s.game->solids().boxOf(e.id) : Aabb();
                if (b.valid() && at.x > b.min.x - far && at.x < b.max.x + far && at.y > b.min.y - far && at.y < b.max.y + far && at.z > b.min.z - far && at.z < b.max.z + far)
                    std::printf("          %s, %s: (%.0f %.0f %.0f) to (%.0f %.0f %.0f)\n", e.name.c_str(), e.className.c_str(), double(b.min.x), double(b.min.y), double(b.min.z), double(b.max.x), double(b.max.y), double(b.max.z));
            }
            for (const Ladder& l : s.game->solids().ladders())
                if (at.x > l.box.min.x - far && at.x < l.box.max.x + far && at.y > l.box.min.y - far && at.y < l.box.max.y + far && at.z > l.box.min.z - far && at.z < l.box.max.z + far)
                    std::printf("          ladder (%.0f %.0f %.0f) to (%.0f %.0f %.0f), from (%.0f %.0f %.0f) to (%.0f %.0f %.0f)\n", double(l.box.min.x), double(l.box.min.y), double(l.box.min.z), double(l.box.max.x), double(l.box.max.y), double(l.box.max.z), double(l.foot.x), double(l.foot.y), double(l.foot.z), double(l.landing.x), double(l.landing.y), double(l.landing.z));
            // Which ways the player gets on, a step of 24 at a time.
            const LevelSolids::Query query(s.game->solids(), Mover::Player, s.game->world().player());
            for (int i = 0; i < 8; ++i) {
                const Vec3 way = {std::cos(float(i) * kPi / 4), std::sin(float(i) * kPi / 4), 0};
                Contact hit;
                if (query.deepest(Capsule(), at + way * 24 + Vec3{0, 0, 20}, 1, hit))
                    std::printf("          towards %.0f %.0f: something with the side %.2f %.2f %.2f\n", double(way.x), double(way.y), double(hit.normal.x), double(hit.normal.y), double(hit.normal.z));
            }
            for (const LevelSolids::Body& b : s.game->solids().bodies)
                if (length(b.feet - at) < far) std::printf("          body at (%.0f %.0f %.0f), %.0f wide, %.0f high\n", double(b.feet.x), double(b.feet.y), double(b.feet.z), double(2 * b.radius), double(b.height));
        } else if (c == "posts") {
            // Everybody whom the level has, also those who come later: whether there is a floor and room where they stand, and a way from there to the player.
            const NavMesh& nav = s.game->assets().nav;
            NavScratch scratch;
            NavPath path;
            NavOptions free;
            free.maxDrop = 320;
            int all = 0;
            std::vector<std::string> odd;
            for (const Entity& e : s.game->world().entities()) {
                if (e.className != "idAI2") continue;
                ++all;
                const Vec3 at = Bandit::standing(*s.game, e.origin);
                TraceHit hit;
                Contact wall;
                std::string what;
                if (!s.game->solids().trace(at + Vec3{0, 0, 20}, at - Vec3{0, 0, 300}, kShotContents, hit)) what += ", no floor";
                if (LevelSolids::Query(s.game->solids(), Mover::Character, e.id).deepest(Capsule(), at + Vec3{0, 0, 26}, 10, wall)) what += ", in a wall";
                if (!nav.empty() && !nav.nearest(at, 200)) what += ", away from all paths";
                else if (!nav.empty() && (!nav.findPath(at, s.game->playerFeet(), free, scratch, path) || !path.complete)) what += ", no way to the player";
                char place[64];
                std::snprintf(place, sizeof place, " at (%.0f %.0f %.0f)", double(at.x), double(at.y), double(at.z));
                if (!what.empty()) odd.push_back(e.name + place + (e.active ? "" : ", not there yet") + what);
            }
            std::printf("          %d in the level, %zu odd\n", all, odd.size());
            for (const std::string& o : odd) std::printf("          %s\n", o.c_str());
        } else if (c == "about") {
            const float most = number(500);
            const bool all = number(0) > 0;
            for (const Entity& e : s.game->world().entities()) {
                const char* const offer = e.present() ? s.game->world().promptOf(e) : nullptr;
                Vec3 at = e.origin;
                place(e.name, at);
                if (const float d = length(at - s.game->playerFeet()); (offer || all) && e.present() && d < most) std::printf("          %s: %s at (%.0f %.0f %.0f), %.0f away\n", e.name.c_str(), offer ? offer : e.className.c_str(), double(at.x), double(at.y), double(at.z), double(d));
            }
        } else if (c == "who") {
            for (const Entity& e : s.game->world().entities())
                if (const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction"); e.present() && !talks.empty() && s.game->people() && s.game->people()->find(e.id)) {
                    const Vec3 h = s.game->people()->find(e.id)->head();
                    std::printf("          %s with %s, eyes at (%.0f %.0f %.0f), %.0f away\n", e.name.c_str(), talks.c_str(), double(h.x), double(h.y), double(h.z), double(length(h - s.game->playerEye())));
                }
        } else if (c == "greet") {
            // To everybody nearby who has something to say or to offer, the nearest first, and yes to all of it.
            const float most = number(4000);
            Story* const story = s.game->story();
            std::vector<std::pair<float, std::string>> people;
            for (const Entity& e : s.game->world().entities()) {
                const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
                const Field* const d = !e.present() || talks.empty() ? nullptr : s.assets.decls->find("aiplayerinteraction", talks);
                if (!d || !story || !s.game->people() || !s.game->people()->find(e.id)) continue;
                Interactions all = readInteractions(*d);
                for (Interaction& i : all.list) i.name = lowerName(talks) + "#" + i.name;
                const TalkChoice::What what = chooseTalk(all, s.game->world().jobs(), story->query(), story->heard()).what;
                if (const float far = length(s.game->people()->find(e.id)->head() - s.game->playerEye()); far < most && what != TalkChoice::What::Nothing && what != TalkChoice::What::Progress) people.push_back({far, talks});
            }
            std::sort(people.begin(), people.end());
            std::vector<std::string> next;
            for (const auto& [far, who] : people)
                for (const char* w : {"try", "visit", "", "60", "try", "talk", "60", "try", "agree", "wait", "1", "try", "talk", "40", "try", "agree", "wait", "1", "try", "close"}) next.push_back(*w ? w : who);
            todo.insert(todo.begin() + std::ptrdiff_t(at), next.begin(), next.end());
        } else if (c == "cards") {
            // Every collector's card that lies that near and can be walked to, the nearest first.
            const float most = number(3000);
            std::vector<std::pair<float, std::string>> cards;
            for (const Entity& e : s.game->world().entities())
                if (const float far = length(e.origin - s.game->playerFeet()); e.present() && far < most && e.fields.text("inventoryDecl").find("collectorcard") != std::string::npos) cards.push_back({far, e.name});
            std::sort(cards.begin(), cards.end());
            std::vector<std::string> next;
            for (const auto& [far, card] : cards)
                for (const char* w : {"try", "go", "", "60", "try", "take", ""}) next.push_back(*w ? w : card);
            todo.insert(todo.begin() + std::ptrdiff_t(at), next.begin(), next.end());
        } else if (c == "offers") {
            // What a thorough player finds here, one thing a line: people with something to say, doors, boards, jobs, money.
            Story* const story = s.game->story();
            if (!story) continue;
            World& w = s.game->world();
            const Vec3 me = s.game->playerFeet();
            std::printf("AT %s %.0f,%.0f,%.0f %s dollars %d\n", s.assets.map.c_str(), double(me.x), double(me.y), double(me.z), s.game->driving() ? "driving" : "afoot", s.game->inventory().count("inventory/currency/currency_unit"));
            for (const Entity& e : w.entities()) {
                if (!e.present()) continue;
                const Vec3 at = e.clipBounds.valid() ? e.clipBounds.center() : e.origin;
                const int far = int(length(at - me));
                if (e.className == "idVolume_ShowGui_Leveltransition") std::printf("DOOR %s %d\n", e.name.c_str(), far);
                if (e.fields.text("inventoryDecl").find("collectorcard") != std::string::npos) std::printf("CARD %s %d %s %.0f,%.0f,%.0f\n", e.name.c_str(), far, e.fields.text("inventoryDecl").c_str(), double(at.x), double(at.y), double(at.z));
                if (e.className == "idProp_JobPosting") for (const std::string& job : jobsOnBoard(w, e)) std::printf("BOARD %s %d %s\n", e.name.c_str(), far, job.c_str());
                const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
                const Field* const d = talks.empty() ? nullptr : s.assets.decls->find("aiplayerinteraction", talks);
                if (!d || !s.game->people() || !s.game->people()->find(e.id)) continue;
                Interactions all = readInteractions(*d);
                for (Interaction& i : all.list) i.name = lowerName(talks) + "#" + i.name;
                const TalkChoice t = chooseTalk(all, w.jobs(), story->query(), story->heard());
                const char* const what[] = {"-", "message", "offer", "progress", "complete", "outfits"};
                std::printf("TALK %s %s %d %s\n", talks.c_str(), what[int(t.what)], far, t.item && !t.item->job.empty() ? t.item->job.c_str() : "-");
            }
            for (const auto& [job, state] : w.jobs().states())
                if (state != JobState::None) std::printf("JOB %s %s\n", job.c_str(), jobStateName(state));
            for (; at < todo.size() && todo[at].compare(0, 5, "jobs/") == 0; ++at)
                if (w.jobs().state(todo[at]) != JobState::Completed && w.jobs().available(todo[at], story->query())) std::printf("CAN %s\n", todo[at].c_str());
        } else if (c == "follow") {
            const double end = s.time() + double(number(120));
            const bool fight = number(1) > 0;
            while (!atGoal() && before(end) && !s.game->leaving()) along(fight);
            s.step({});
            if (!atGoal()) fail("follow: did not arrive"), s.state();
        } else if (c == "arrow" || c == "approach") {
            // The whole way: to the vehicle if the arrow leads there first, along the road, and the rest on foot.
            int inVain = 0;
            int unsure = 0;
            int looking = 0;         // at what is to be used first, in vain
            double throughBars = 0;  // it is seen like that, and until then he walks on
            if (std::exchange(noRoundsIn, s.game->assets().map) != s.game->assets().map) noRounds.clear();
            // From some place only the bomb car goes on: that is as far as the arrow leads on foot.
            Vec3 stood = s.game->playerFeet();
            double stoodFrom = s.time();
            Vec3 post = stood;
            float postYaw = s.game->yaw();
            double postFrom = s.time();
            bool byCar = false;
            double bodiesFrom = 0;
            std::vector<EntityId> struck;
            const double end = s.time() + double(number(300));
            run(0.6f, {});
            const auto close = [&] {
                if (c != "approach" || s.game->driving() || !s.game->hud().way || !s.game->hud().wayName.empty() || s.game->wayOpener() != kNoEntity || s.game->guide().line().empty()) return false;
                return s.game->guide().length() < 500 && s.bot->nearest(true) == nullptr;
            };
            while (before(end) && !s.game->leaving()) {
                if (close()) break;
                // Nobody stands like a post for long: a few steps to somewhere else, and on from there.
                if (const Vec3 at = s.game->playerFeet(); s.game->driving() || length(at - post) > 1 || std::fabs(s.game->yaw() - postYaw) > 0.01f) post = at, postYaw = s.game->yaw(), postFrom = s.time();
                else if (s.time() - postFrom > 10 && s.game->playerAlive() && s.game->hud().way && !s.bot->nearest(true)) {
                    GameInput in;
                    const int side = int(s.time()) % 4;
                    in.forward = side < 2 ? -1.0f : 0.5f, in.right = side % 2 ? 1.0f : -1.0f, in.yaw = 0.01f;
                    run(1, in), postFrom = s.time() - 5;
                }
                // Whoever falls gets up again further back.
                if (!s.game->playerAlive() || s.game->phase() != Game::Phase::Playing) {
                    run(0.5f, {});
                    continue;
                }
                // The way may still be looked for, or somebody has to die first.
                for (int n = 0; n < 40 * 60 && !s.game->hud().way && s.game->hud().foe.empty() && s.game->playerAlive(); ++n) {
                    const Bandit* b = s.game->driving() ? nullptr : s.bot->nearest(true);
                    if (b && n % 240 == 60 && s.game->hud().clip == 0 && s.game->hud().reserve == 0) s.game->selectWeapon("weapon/fists");
                    GameInput in;
                    // Somebody is left who is not to be seen from here: one goes and looks for him.
                    const Bandit* hidden = b || s.game->driving() || n < 8 * 60 ? nullptr : s.bot->nearest(false);
                    if (b) in = s.bot->toward(b->feet());
                    else if (hidden && hidden->fighting() && length(hidden->feet() - s.game->playerFeet()) < 1500) in = s.bot->toward(hidden->feet());
                    else if (!s.game->driving() && n > 5 * 60 && n % 300 < 30) in.forward = -1, in.jump = n % 300 == 0, s.bot->minds(in);  // off what one has climbed
                    s.bot->rearm(in);  // it may have found rounds since
                    s.step(in);
                }
                const HudState h = s.game->hud();
                if (!h.foe.empty() && s.game->playerAlive() && !s.game->driving()) {
                    // Nobody gets past that one. New rounds come from a machine, if there is one.
                    const Entity* full = nullptr;
                    int rockets = 0;
                    const int launcher = s.bot->able ? s.bot->launcher(rockets) : -1;
                    const bool spent = launcher >= 0 && rockets <= 0;  // a pistol would take for ever
                    if (h.clip + h.reserve == 0 || spent)
                        for (const Entity& e : s.game->world().entities())
                            if (sameName(e.fields.text("scriptObject.type"), "rocket_dispenser") && e.present() && s.game->world().promptOf(e)) full = &e;
                    // With his fists up he may still have some.
                    if (full && !spent && s.bot->armed()) {
                        GameInput in;
                        s.bot->rearm(in), s.step(in);
                        continue;
                    }
                    GameInput in = full ? s.bot->reach(s.game->gripOf(*full)) : s.bot->foe(h);
                    if (rockets > 0 && s.game->inventory().weapons()[size_t(launcher)].name != s.game->inventory().heldName()) in.weapon = launcher;
                    s.step(in);
                    continue;
                }
                if (!h.way) break;
                if (Vec3 lies; !s.game->driving() && !s.bot->armed() && (!s.bot->nearest(true) || s.game->wayMan()) && (s.bot->rounds(noRounds, lies) || (s.game->wayMan() && s.bot->rounds(noRounds, lies, 10000)))) {
                    // Without a round left one looks about for some first, seen or not if the way ends at somebody who has to be shot.
                    for (const double until = std::min(end, s.time() + (s.game->wayMan() ? 60 : 25)); before(until) && s.game->playerAlive() && !s.bot->armed() && length(lies - s.game->playerFeet()) > 1;) {
                        const Vec3 d = lies - s.game->playerFeet();
                        s.step(length(Vec3{d.x, d.y, 0}) > 80 ? s.bot->toward(lies, false) : s.bot->reach(lies));
                        if (!s.bot->lies(lies)) break;
                    }
                    noRounds.push_back(lies);
                } else if (!s.game->driving() && !s.bot->armed() && s.game->wayMan() && s.time() > bodiesFrom && s.bot->find(4000, {}, lies)) {
                    // None lie about: those he has not searched yet may have some on them.
                    gather(4000, 120, 30), bodiesFrom = s.time() + 20;
                } else if (const Bandit* b = !s.game->driving() && !s.bot->armed() && s.game->wayMan() ? s.bot->toStrike(s.game->wayMan(), struck) : nullptr) {
                    // Nor there: with his fists at one of the others, who has some.
                    const EntityId id = b->entity();
                    s.game->selectWeapon("weapon/fists");
                    for (const double until = std::min(end, s.time() + 45); before(until) && s.game->playerAlive() && !s.bot->armed() && (b = s.game->banditAt(id)) && !b->dead();) s.step(s.bot->toward(b->feet()));
                    struck.push_back(id), bodiesFrom = 0;
                    if (struck.size() > 12) struck.clear();
                } else if (!s.game->driving() && s.bot->carried()) {
                    run(0.1f, {});
                } else if (s.game->driving()) {
                    run(0.6f, {});
                    // On a lift under way there is no arrow, and nobody drives over its edge.
                    for (const double until = std::min(end, s.time() + 20); before(until) && s.game->driving() && !s.game->hud().way;) s.step({});
                    if (!s.game->driving() || !s.game->hud().way) continue;
                    driveTo(s.game->guide().roadEnd(), end, 8, nullptr, true);
                    // Not where it only got no further: from there one walks, however far off the end of the road is.
                    if (elsewhere && s.game->driving() && s.game->hud().way && length(s.game->guide().roadEnd() - s.game->car()->vehicle.position()) > 3000) continue;
                    for (int n = 0; n < 20 && s.game->driving(); ++n) press(&GameInput::use), run(0.3f, {});
                    run(0.6f, {});
                } else if (const Entity* lever = s.game->world().get(s.game->wayLever())) {
                    const Vec3 grip = s.game->gripOf(*lever), d = grip - s.game->playerFeet();
                    s.step(length(Vec3{d.x, d.y, 0}) > 80 ? s.bot->straight(grip) : s.bot->reach(grip));
                    if (s.game->wayLever() == kNoEntity) run(5, {});  // off it goes
                } else if (const Entity* e = s.game->world().get(s.game->wayOpener()); e && Openers::shot(*e) && length(e->origin - s.game->playerFeet()) < 900) {
                    // From somewhere not too near, or else a little further along. Of several that do the same, the next one
                    // if that was in vain.
                    std::vector<EntityId> same{e->id};
                    for (const Entity& o : s.game->world().entities())
                        if (o.id != e->id && Openers::shot(o) && o.targets == e->targets) same.push_back(o.id);
                    const EntityId id = same[size_t(inVain++) % same.size()], opener = e->id;
                    Vec3 thing = s.game->world().get(id)->origin, from;
                    const double until = std::min(end, s.time() + 12);
                    if (!s.bot->sightOf(thing, from)) along(true);
                    else while (s.game->wayOpener() == opener && before(until) && s.game->playerAlive()) {
                        GameInput in = s.bot->shootAt(thing, from);
                        const HudState hud = s.game->hud();
                        s.bot->rearm(in);  // not with an empty gun
                        in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
                        s.step(in);
                    }
                } else if (const Bandit* man = s.game->wayMan(); man && s.game->guide().line().empty()) {
                    // No way leads to him, up on a gallery, say: from where he can be hit.
                    const EntityId id = man->entity();
                    Vec3 thing = man->eye() - Vec3{0, 0, 30}, from;
                    if (const double until = std::min(end, s.time() + 8); s.bot->armed() && s.bot->sightOf(thing, from))
                        while (before(until) && s.game->playerAlive() && s.game->wayMan() && s.game->wayMan()->entity() == id) {
                            GameInput in = s.bot->shootAt(s.game->wayMan()->eye() - Vec3{0, 0, 30}, from);
                            const HudState hud = s.game->hud();
                            s.bot->rearm(in), in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
                            s.step(in);
                        }
                    else s.step(s.bot->toward(man->feet()));
                } else if (s.game->wayOnto()) {
                    s.step(s.bot->straight(*s.game->wayOnto()));
                } else if (const Entity* core = s.game->world().get(s.game->wayOpener()); core && Openers::isShot(s.game->world(), *core) && s.game->coreInView(*core, s.game->playerEye()) && !s.bot->nearest(true)) {
                    // In view: shot from here, and once more if somebody comes in between.
                    const Vec3 at = *s.game->coreInView(*core, s.game->playerEye()), from = s.game->playerFeet();
                    const EntityId id = core->id;
                    const auto live = [&] { const Entity* e = s.game->world().get(id); return e && Openers::isShot(s.game->world(), *e); };
                    if (const Game::Shot with = s.game->shotFor(*core); !with.weapon.empty() && s.game->choose(with.weapon, with.ammo)) run(3, {});
                    for (const double till = s.time() + 25; before(std::min(end, till)) && live() && s.game->playerAlive() && !s.bot->nearest(true);) {
                        GameInput in = s.bot->shootAt(at, from);
                        const HudState hud = s.game->hud();
                        if (!s.bot->rearm(in)) {
                            // Without a round left: what he can throw, each time a little higher, and then whatever lies about.
                            for (int tries = 0; s.game->hud().throwables > 0 && live() && s.game->playerAlive() && tries < 12; ++tries) {
                                const Vec3 d = at - s.game->playerEye(), up{0, 0, std::hypot(d.x, d.y) * 0.08f * float(tries % 4 - 1)};
                                for (int i = 0; i < 40; ++i) in = s.bot->shootAt(at + up, from), in.fire = in.aim = false, s.step(in);
                                press(&GameInput::throwItem), run(4, {});
                            }
                            if (live()) gather(1200, 30), run(0.5f, {});
                            break;
                        }
                        in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
                        s.step(in);
                    }
                    if (!live()) run(1, {});
                } else if (const Entity* opener = s.game->world().get(s.game->wayOpener()); opener && s.game->world().promptOf(*opener) && length(opener->origin - s.game->playerFeet()) < 160 && ((!h.prompt.empty() && s.game->useTarget() == opener->id) || s.time() > throughBars)) {
                    // It has to be looked at. If it is not on offer then, it is behind bars, and the way leads round to it.
                    if (h.prompt.empty() || s.game->useTarget() != opener->id) {
                        s.step(s.bot->reach(s.game->gripOf(*opener)));
                        if (++looking > 5 * 60) looking = 0, throughBars = s.time() + 20;
                    }
                    else {
                        // As the lock says to whoever has only the parts for it.
                        if (opener->className == "idProp_LockGrinder" && s.game->inventory().count("inventory/lockgrinder") == 0) {
                            if (s.game->openWorkbench(); Screen* const bench = s.game->screen())
                                for (const char* id : {"make", "inventory/recipes/lockgrinder", "do make", "close"}) bench->page({874, 402}), s.pressOn(*bench, id);
                            run(0.5f, {});
                            std::printf("%8.2f  makes a lock grinder: has %d\n", s.time(), s.game->inventory().count("inventory/lockgrinder"));
                        }
                        s.step({}), press(&GameInput::use), run(5, {});  // reach() may have it down already
                    }
                } else if (const Entity* key = s.game->world().get(s.game->wayKey()); key && s.game->wayOpener() == kNoEntity && length(key->origin - s.game->playerFeet()) < 160) {
                    s.step(s.bot->reach(s.game->gripOf(*key)));
                } else if (const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective(); storeOf(o)) {
                    blowUp(*storeOf(o));
                } else if (const Bandit* b = atGoal() && s.bot->able && s.bot->armed() ? s.bot->nearest(true) : nullptr) {
                    // Whoever shoots at him there comes first.
                    s.step(s.bot->toward(b->feet()));
                } else if (atGoal() && s.game->wayOpener() != kNoEntity) {
                    // Right into it, or it is to be used.
                    const Entity* e = s.game->world().get(s.game->wayOpener());
                    if (!h.prompt.empty()) press(&GameInput::use), run(1, {});
                    else if (e && length((e->clipBounds.valid() ? e->clipBounds.center() : e->origin) - s.game->playerFeet()) > 300) run(0.5f, {});  // the way ends here for now, before a field
                    else along(true);
                } else if (atGoal() && h.wayName.empty()) {
                    // Into what waits for the player, not only up to it.
                    const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
                    const Entity* waits = s.game->world().get(o.entity);
                    // Far from it, the way is still being looked for.
                    if (waits && waits->className.compare(0, 9, "idTrigger") != 0 && length(waits->origin - s.game->playerFeet()) > 400 && unsure < 20) {
                        run(1, {}), ++unsure;
                        continue;
                    }
                    // A door to elsewhere has to show its button to whoever just follows the marks to their end, and does not look for it.
                    if (waits && waits->className == "idVolume_ShowGui_Leveltransition" && doors.insert(s.game->assets().map + "/" + waits->name).second) {
                        const std::string door = waits->name;
                        const auto shows = [&] { return transitionAt(s.game->world(), s.game->playerFeet(), s.game->yaw()) != kNoEntity && !s.game->hud().prompt.empty(); };
                        const double from = s.time();
                        while (before(from + 3) && s.game->playerAlive() && !s.game->leaving() && !shows()) along(false);
                        if (s.game->playerAlive()) std::printf("%8.2f  door %s: %s where the arrow ends\n", s.time(), door.c_str(), shows() ? "shows its button" : "SHOWS NO BUTTON");
                        continue;
                    }
                    // A switch, say, is used. Whom to talk to, what to take and where to leave have commands of their own.
                    const bool own = waits && ((s.game->people() && s.game->people()->find(waits->id)) || !waits->fields.text("inventoryDecl").empty() || waits->className.find("Leveltransition") != std::string::npos || waits->className.find("Vehicle") != std::string::npos);
                    if (waits && !own && waits->className.compare(0, 9, "idTrigger") != 0 && !h.prompt.empty() && s.game->useTarget() == waits->id) {
                        press(&GameInput::use), run(1, {});
                        const Entity* e = s.game->world().get(o.entity);
                        if (e && s.game->hud().way && s.game->useTarget() == e->id) break;  // that did nothing
                        continue;
                    }
                    if (waits && waits->className == "idVolume_ShowGui_Leveltransition" && h.prompt.empty()) {
                        const Vec3 in = waits->clipBounds.valid() ? waits->clipBounds.center() : waits->origin;
                        for (const double till = s.time() + 3; before(till) && s.game->hud().prompt.empty();) s.step(s.bot->straight(in));
                        if (s.game->hud().prompt.empty()) break;
                        press(&GameInput::use), run(1, {});
                        continue;
                    }
                    if (!waits || waits->className.compare(0, 9, "idTrigger") != 0) break;
                    const auto still = [&] {
                        const Entity* e = s.game->world().get(o.entity);
                        return e && e->present() && s.campaign->story().objective(s.game->world()).entity == o.entity;
                    };
                    for (const double till = s.time() + 3; before(till) && still();) s.step(s.bot->straight(waits->origin));
                    if (still()) break;
                    run(1, {});
                } else if (atGoal()) {
                    // It may stand before a door: it is the one that is looked at.
                    for (int n = 0; n < 40 && s.game->car() && !s.game->driving(); ++n) s.step(s.bot->meet(s.game->car()->vehicle.middle()));
                    press(&GameInput::use);
                    if (!s.game->driving()) along(false);
                } else {
                    if (length(s.game->playerFeet() - stood) > 60) stood = s.game->playerFeet(), stoodFrom = s.time();
                    const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
                    const Entity* waits = s.game->world().get(o.entity);
                    byCar = waits && waits->className == "idTrigger_RcBombcar_Damage" && s.game->wayKey() == kNoEntity && s.game->wayOpener() == kNoEntity && length(o.place - stood) < 2500 &&
                            s.time() - stoodFrom > 5;
                    if (byCar) break;
                    along(true);
                }
            }
            if (c == "approach") {
                if (!close()) std::printf("APPROACH %s\n", s.game->leaving() ? "left the level" : "did not get near"), s.state();
            } else if (!s.game->leaving() && (!s.game->hud().way || s.game->driving() || (!atGoal() && !byCar))) fail("arrow: did not arrive"), s.state();
        } else if (c == "errand") {
            // All that a mission asks for in one place: whoever is near first, then what the arrow leads to, and the way there.
            if (!s.campaign) return std::fprintf(stderr, "errand: only with a story, as from \"step:NAME\"\n"), 1;
            const double end = std::isfinite(errandEnd) ? errandEnd : s.time() + double(number(600));
            errandEnd = std::numeric_limits<double>::infinity();
            if (std::exchange(s.begins, false)) {
                // From where he came in, with what he had then.
                const double left = end - s.time();
                if (!s.campaign || !s.campaign->resume(error) || !s.begin(error, s.campaign->fits(s.assets))) return std::fprintf(stderr, "errand: %s\n", error.c_str()), 1;
                std::printf("%8.2f  begins the level again, %.0f s left\n", s.time(), left);
                errandEnd = s.time() + left, todo.insert(todo.begin() + std::ptrdiff_t(at), "errand");
                continue;
            }
            if (s.campaign && s.game->failed()) {
                // As somebody would press.
                std::printf("%8.2f  the mission has failed, once more\n", s.time()), ++s.deaths;
                errandEnd = end;
                const std::vector<std::string> again{"restart", "wait", "1", "errand"};
                todo.insert(todo.begin() + std::ptrdiff_t(at), again.begin(), again.end());
                continue;
            }
            const auto ends = [&](const char* how) { std::printf("%8.2f  errand: %s; fell %d times, %d more got up by himself\n", s.time(), how, s.deaths, s.rises); };
            if (s.game->screen() && s.time() < end) {
                errandEnd = end;
                const std::vector<std::string> looks{"event", "close", "wait", "1", "errand"};
                todo.insert(todo.begin() + std::ptrdiff_t(at), looks.begin(), looks.end());
                continue;
            }
            if (s.game->leaving() || !before(end)) {
                ends(s.credits ? "the end of the game" : s.game->leaving() ? "left the level" : s.time() < end ? "a screen is open" : "NOT DONE");
                continue;
            }
            const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
            const Entity* const e = s.game->world().get(o.entity);
            const bool use = e && e->present() && (s.game->world().promptOf(*e) || !e->fields.text("inventoryDecl").empty()) && length(e->origin - s.game->playerFeet()) < 400;
            if (e && atGoal() && length(o.place - s.game->playerFeet()) < 300 && !s.bot->nearest(true) && e->className.find("ransition") != std::string::npos) {
                ends("at the way out");
                continue;
            }
            std::vector<std::string> next;
            if (!s.game->playerAlive() || s.game->phase() != Game::Phase::Playing) next = {"wait", "1"};
            // With his fists he gets at nobody behind bars: on along the arrow, every other time.
            else if (s.bot->nearest(true) && (s.bot->armed() || !s.game->hud().way || (onward = !onward))) next = {"hunt", "30", "wait", "0.5"};
            else if (use) next = {"try", "fetch", "8", "wait", "1"};
            else if (atGoal() && !s.game->hud().prompt.empty()) next = {"use", "wait", "2"};
            else if ((atGoal() && s.game->wayOpener() == kNoEntity) || !s.game->hud().way) next = {"wait", "1", "try", "hunt", "20"};
            else next = {"try", "arrow", std::to_string(std::max(5, int(std::min(end - s.time(), 60.0))))};
            // Where nothing leads on, somebody would press about and not stand still.
            if (length(s.game->playerFeet() - errandAt) > 100 || s.time() < errandSince) errandAt = s.game->playerFeet(), errandSince = s.time();
            if (s.time() - errandSince > 30 && s.game->playerAlive()) {
                next.clear();
                for (int n = 0; n < 6; ++n)
                    for (const char* w : {"move", "1", "0", "3", "look", "100", "0"}) next.push_back(w);
            }
            next.push_back("errand");
            todo.insert(todo.begin() + std::ptrdiff_t(at), next.begin(), next.end());
            errandEnd = end;
        } else if (c == "fetch") {
            // What the arrow leads to, and what has to be opened for it.
            fends(20);
            const double end = s.time() + double(number(20));
            // In a legend it is a part of the game that says where to.
            if (GamePart* const legend = isLegendMap(s.assets.map) ? s.game->part("legend") : nullptr) {
                Vec3 first, to;
                const auto near = [&] { return legend->goal(*s.game, to) && length(to - s.game->playerFeet()) < 300; };
                if (!near()) fail("fetch: nothing near");
                for (first = to; before(end) && near() && lengthSq(to - first) < 1 && !s.game->screen();) fends(5), s.step(s.bot->reach(to));
                continue;
            }
            const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
            const auto there = [&] {
                const Entity* e = s.game->world().get(o.entity);
                return e && s.campaign->story().objective(s.game->world()).entity == o.entity ? e : nullptr;
            };
            if (!there() && !s.game->leaving()) fail("fetch: nothing to fetch");
            // From afar along the paths: straight on there may be a ravine.
            while (const Entity* e = before(end) ? there() : nullptr) {
                fends(5);
                const Vec3 at = s.game->gripOf(*e), d = at - s.game->playerFeet();
                GameInput in = length(Vec3{d.x, d.y, 0}) > 600 && !s.game->driving() ? s.bot->toward(at, false) : s.bot->reach(at);
                if (s.game->hud().prompt == "Drive") in.use = false;
                s.step(in);
            }
            if (there() && !s.game->leaving()) fail("fetch: it is still there"), s.state();
        } else if (c == "arrive") {
            // From some steps before the end of the arrow, as somebody goes who only follows it and does not look about.
            constexpr float kBefore = 500;
            const double end = s.time() + double(number(25)), began = s.time();
            for (int n = 0; n < 20 * 60 && (!s.game->hud().way || s.game->guide().line().size() < 2); ++n) s.step({});
            const Objective o = s.campaign ? s.campaign->story().objective(s.game->world()) : Objective();
            const Entity* const e = s.game->world().get(o.entity);
            const std::string what = e ? e->className + " " + e->name : o.hasPlace ? "a place" : "nowhere";
            // It may lead to the vehicle first: then from somewhere close to where that would have brought him.
            for (int k = 0; k < 24 && o.hasPlace && !s.game->hud().wayName.empty(); ++k) {
                const float turn = 0.7853982f * float(k), far = 400 + 150 * float(k / 8);
                TraceHit ground;
                const Vec3 by = o.place + Vec3{std::cos(turn), std::sin(turn), 0} * far;
                if (!s.game->solids().trace(by + Vec3{0, 0, 250}, by - Vec3{0, 0, 400}, kContentsSolid | kContentsPlayerClip, ground) || ground.normal.z < 0.75f) continue;
                s.game->placePlayer(ground.position + Vec3{0, 0, 4}, turn + kPi), run(1.2f, {});
            }
            const std::vector<Vec3> line = s.game->guide().line();
            if (!s.game->hud().way || !s.game->hud().wayName.empty() || line.size() < 2) {
                std::printf("ARRIVE no arrow | %s | job %s | %s\n", what.c_str(), o.job.c_str(), s.game->hud().objective.c_str());
                continue;
            }
            const Vec3 to = line.back();
            Vec3 from = line.front();
            float left = kBefore;
            for (size_t i = line.size() - 1; i > 0; --i) {
                const float l = length(line[i] - line[i - 1]);
                if (l >= left) {
                    from = lerp(line[i], line[i - 1], left / l);
                    break;
                }
                left -= l;
            }
            if (length(from - s.game->playerFeet()) > 100) {
                TraceHit ground;
                if (s.game->solids().trace(from + Vec3{0, 0, 60}, from - Vec3{0, 0, 300}, kContentsSolid | kContentsPlayerClip, ground)) from = ground.position;
                s.game->placePlayer(from + Vec3{0, 0, 4}, std::atan2(to.y - from.y, to.x - from.x)), run(0.6f, {});
            }
            float best = 1e9f;
            double since = s.time();
            std::string prompt, other;
            // A button nearby may be somebody else's.
            const auto its = [&] {
                if (!e) return true;
                const EntityId use = s.game->useTarget();
                if (s.game->people() && s.game->people()->find(e->id)) return prompt.compare(0, 4, "Talk") == 0 || use == e->id;
                if (e->className.find("Leveltransition") != std::string::npos) return transitionAt(s.game->world(), s.game->playerFeet(), s.game->yaw()) == e->id;
                return use == e->id || !s.game->world().promptOf(*e);
            };
            const double most = std::max(end, s.time() + 8);
            while (before(most) && !s.game->leaving() && s.game->playerAlive() && s.game->phase() == Game::Phase::Playing && s.time() - since < 10) {
                const float far = length(s.game->playerFeet() - to);
                if (far < best - 8) best = far, since = s.time();
                prompt = s.game->hud().prompt;
                if (!prompt.empty() && far < 300 && its()) break;
                if (!prompt.empty()) other = " (another's: " + prompt + ")", prompt.clear();
                along(false);
            }
            const Vec3 at = s.game->playerFeet();
            const bool gone = s.game->leaving() || !s.campaign || s.campaign->story().objective(s.game->world()).entity != o.entity;  // walking into it was enough
            std::printf("ARRIVE %s | %s | job %s | %.0f s, %.0f from it, %.0f from the end at (%.0f %.0f %.0f) | %s\n", !prompt.empty() ? ("button \"" + prompt + "\"").c_str() : gone ? "done by walking there" : ("NO BUTTON" + other).c_str(), what.c_str(), o.job.c_str(),
                        s.time() - began, double(length(o.place - at)), double(length(to - at)), double(at.x), double(at.y), double(at.z), s.game->hud().objective.c_str());
        } else if (c == "followjob") {
            // As in the menu's list of jobs; "-" leaves it to the story again.
            const std::string job = word();
            Story* const story = s.game->story();
            if (!story || (job != "-" && !story->canFollow(job))) fail("followjob " + job);
            else story->follow(job == "-" ? "" : job);
        } else if (c == "route") {
            if (s.campaign) {
                for (const std::string& n : s.campaign->story().jobs().notes()) std::printf("          note %s\n", n.c_str());
                const Objective o = s.campaign->story().objective(s.game->world());
                const Entity* e = s.game->world().get(o.entity);
                std::printf("          to %s at (%.0f %.0f %.0f), job %s\n", o.hasPlace ? e ? e->name.c_str() : "a place" : "nowhere", double(o.place.x), double(o.place.y), double(o.place.z), o.job.c_str());
            }
            if (const Entity* key = s.game->world().get(s.game->wayKey())) std::printf("          first to %s\n", key->name.c_str());
            if (const Entity* opener = s.game->world().get(s.game->wayOpener())) std::printf("          first to %s\n", opener->name.c_str());
            if (const Entity* lever = s.game->world().get(s.game->wayLever())) std::printf("          by using %s\n", lever->name.c_str());
            if (const auto on = s.game->wayOnto()) std::printf("          onto what stands at (%.0f %.0f %.0f)\n", double(on->x), double(on->y), double(on->z));
            for (const Vec3& p : s.game->guide().line()) std::printf("          by (%.0f %.0f %.0f)\n", double(p.x), double(p.y), double(p.z));
            const std::vector<Vec3> car = s.game->carWay();
            for (size_t i = 0; i < car.size(); i += i + 5 < car.size() ? 4 : 1) std::printf("          the bomb car by (%.0f %.0f %.0f)\n", double(car[i].x), double(car[i].y), double(car[i].z));
        } else if (c == "things") {
            for (const Game::Thing& t : s.game->things()) std::printf("          %3d %s%s (%s)\n", t.count, t.name.c_str(), t.held ? ", in hand" : "", t.item.c_str());
            for (const Game::OpenJob& j : s.game->openJobs()) {
                const Story::Tally t = s.game->story() ? s.game->story()->tallyOf(j.job) : Story::Tally();
                std::printf("          job: %s%s%s\n", j.title.c_str(), j.done ? ", done" : "", t.of > 0 ? (", " + std::to_string(t.have) + " of " + std::to_string(t.of)).c_str() : "");
            }
        } else if (c == "expect") {
            const std::string what = word();
            if (what == "job") {
                const std::string job = word(), state = word(), is = jobStateName(s.game->world().jobs().state(job));
                if (is != state) fail("expect job " + job + " " + state + ", is " + is);
            } else if (what == "alive" || what == "dead") {
                if (s.game->playerAlive() != (what == "alive")) fail("expect " + what);
            } else if (what == "kills") {
                const int n = int(number(0));
                if (s.game->hud().kills < n) fail("expect kills");
            } else if (what == "phase") {
                const std::string p = word();
                if (p != phaseName(s.game->phase())) fail("expect phase " + p + ", is " + phaseName(s.game->phase()));
            } else if (what == "map") {
                const std::string map = word();
                if (s.assets.map != map) fail("expect map " + map + ", is " + s.assets.map);
            } else if (what == "item") {
                const std::string item = word();
                const int n = int(number(1));
                if (s.game->inventory().count(item) < n) fail("expect item " + item + ", there are " + std::to_string(s.game->inventory().count(item)));
            } else if (what == "driving") {
                if (s.game->driving() != (word() == "yes")) fail("expect driving");
            } else if (what == "way") {
                const std::string to = word();
                run(0.6f, {});  // it is found now and then
                const HudState h = s.game->hud();
                Vec3 p;
                if (to == "no" ? h.way : !h.way || (to == "vehicle") != !h.wayName.empty()) fail("expect way " + to), s.state();
                else if (to != "no" && to != "vehicle" && (!place(to, p) || std::fabs(length(p - s.game->playerFeet()) / 39.37f - h.wayMeters) > 5)) fail("expect way " + to), s.state();
            } else {
                return std::fputs(kUsage, stderr), 2;
            }
        } else {
            return std::fputs(kUsage, stderr), 2;
        }
    }
#ifdef __linux__
    over = true;
#endif
#ifdef __linux__
    } catch (const Parted&) {
        s.campaign->setSaveFile(saveFile), todo = twins.plan, at = 0, s.steps = 0, stop = false, trying = false;
        doors.clear(), since.clear(), entered.clear(), garageKey.clear(), diedBefore = s.deaths = 0;
        stoodAt = {}, stoodSince = asideUntil = 0, upSince = -9, aside = 1, tries = 0;
        s.eachStep = {}, s.bot = std::make_unique<Bot>(*s.game);
        if (twins.loads && (!s.campaign->resume(error) || !s.begin(error, twins.quick))) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    }
#endif
    s.state();
    s.saveSound();
    if (s.losses) s.printLosses();
    if (!s.deedsFile.empty()) std::ofstream(s.deedsFile) << s.deeds.text();
    if (s.campaign) std::printf("%zu saves, slowest %.1f ms, %.1f of them to pack; %.0f s in the campaign\n", s.saves, s.slowestSave, s.slowestPack, s.campaign->story().playSeconds());
    for (const std::string& map : s.shut) std::printf("NOT FOR PLAYERS: was in %s, where a player could not go.\n", map.c_str());
    if (s.log && s.game)
        for (const std::string& what : scriptComplaints(s.game->world())) std::printf("the level's script: %s\n", what.c_str());
    if (s.ledger) s.printLedger();
    if (s.companyToo) s.company.end();
    if (s.asked) std::printf("asked as the app does %zu times\n", s.asked);
    if (s.flashes) std::printf("flashes: at most %.1f in a second, more than 3 in %d seconds; of light alone, without what moves by itself, %.1f and %d; faint ones at most %.1f, more than 3 in %d seconds\n", double(s.flashMost), s.flashSeconds, double(s.lightMost), s.lightSeconds, double(s.faintMost), s.faintSeconds);
    if (s.watcher) s.watcher->report();
    if (s.gait) s.gait->report();
    if (std::vector<float>& t = s.stepTimes; !t.empty()) {
        std::sort(t.begin(), t.end());
        const auto at = [&](double part) { return double(t[size_t(part * double(t.size() - 1))]); };
        std::printf("paced: half of the steps took up to %.2f ms, 9 of 10 up to %.2f, 99 of 100 up to %.2f, the longest %.1f\n", at(0.5), at(0.9), at(0.99), at(1));
    }
    std::printf("most links of the paths looked at in one step: %zu\n", size_t(s.mostLinks));
    std::printf("%zu steps, %.3f ms each, worst %.1f ms; %d failures%s\n", s.steps, s.total / double(std::max<size_t>(1, s.steps)), s.worst, failures, oncemore ? (", " + std::to_string(oncemore) + " times once more after a death").c_str() : "");
#ifdef __linux__
    // The threads of the one it was copied from are not there to be waited for.
    if (twins.copied() || revisit.copied()) std::fflush(nullptr), ::_exit(failures ? 1 : 0);
#endif
    if (s.tooMany) std::printf("FAILED: %d steps looked at more than %zu links\n", s.tooMany, size_t(s.linksAllowed));
    return failures || s.tooMany ? 1 : 0;
}
