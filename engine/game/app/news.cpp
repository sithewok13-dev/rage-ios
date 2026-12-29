#include "engine/game/app/news.h"

namespace rage::app {

const std::vector<News>& news() {
    static const std::vector<News> kNews = {
        {0,
         "December 29, 2026",
         {
             "Leaving the app in a fight now saves nearly every time, and enemies still know you after loading.",
             "The wingstick flies farther, hits more often and comes back.",
             "Levels load faster, and the arrow finds its way to Sally and around Dan's house.",
             "Help is clearer, works better with a controller, and tells the truth about energy cores.",
             "Boosts, the state of your car and the gadget you chose come along to the next level.",
         }},
        {1548,
         "December 29, 2026",
         {
             "Locked doors are really locked now, and more levels have their own music and moving things.",
             "Every gun, on foot and on the car, fires as fast as in the original.",
             "Enemies in dark places are easier to see, and lights flash less.",
             "The first hour is clearer, and tells you about two jobs before they are gone.",
             "Slow, hot or crashed? \"Copy a report\" now says how each level ran.",
         }},
        {1448,
         "December 29, 2026",
         {
             "A new game that starts with the opening no longer gets stuck at Dan's ATV.",
             "Already stuck there? Get off the ATV and on again, and the mission goes on.",
         }},
        {1446,
         "December 29, 2026",
         {
             "A window in the Dead City no longer drops you into a booth with no way out.",
             "Enemies fire back or hide when you shoot from far away, and bodies no longer vanish while you look at them.",
             "Setting out with few bandages or little ammo? The game tells you once, before the long fights.",
             "In the prison, orders come from whoever gives them. The job list counts what you still need to find.",
             "The arrow stays at the bomb base and on steep mountains. A new screen ignores taps meant for the last one.",
         }},
        {1393,
         "December 29, 2026",
         {
             "The light is closer to the original: more detail in sand and rock, and dark places are really dark.",
             "Too dark? Settings > Graphics has a new Brightness slider, and the menu steps aside while you move it.",
             "Something wrong? In Help, \"Copy a report\" copies all we need to know. You paste it where you write to us.",
             "Whoever gives you a job is easier to hear over noise. EMP grenades now hurt Enforcers and sentry bots.",
             "The arrow leads right to Sally and Captain Marshall, and rivals make it over the gap in the race tracks.",
         }},
        {1355,
         "December 29, 2026",
         {
             "Plants sway in the wind, shadows are softer, and gun edges and faraway colors look closer to the original.",
             "Losing a Mutant Bash TV show that you had won before no longer locks you in the studio.",
             "The game needs less memory, which helps most in races and on older iPhones.",
             "If a copy of your game files stops, the app says why and continues where it was. In films, Skip always comes.",
             "The fallen slab in the Dead City no longer traps you, and the arrow only leads to ammo you can reach.",
         }},
        {1310,
         "December 29, 2026",
         {
             "Crates are solid, and you can smash them. In Jackal Canyon, bombs hang from balloons.",
             "Races hand out mines, shields and repairs, and boost refills come back at each race's own pace.",
             "Bandits call out where they see you, and if the game pauses by itself, the menu says why.",
             "Lights keep their glow behind raindrops and blood, and sounds stop when they should.",
             "The arrow no longer points through a closed gate, and more places where you could get stuck are fixed.",
         }},
        {1259,
         "December 29, 2026",
         {
             "The app is now called Serenity Now, also in the Files app. Your game and your saves are still there.",
             "Bandits shout where you are, dodge when you aim at them, lose their nerve, and come around the side.",
             "People are easier to hear over a fight, and wingsticks can take heads off.",
             "Blood is no longer pink, gas tanks and barrels blow up, and bone piles and crates no longer hide.",
             "A call or an alarm pauses the game, and more places where you could get stuck are fixed.",
         }},
        {1182,
         "December 28, 2026",
         {
             "Guns look bigger and closer. Speed in mph and distance in feet, if your iPhone uses them.",
             "Your health comes back sooner on Easy and Normal, and the ATV throws you off only in a crash at high speed.",
             "On foot, the arrow leads over a cliff far less often, and two places where you could get stuck are fixed.",
             "Upgraded plans no longer remove the plain ones, and a missed Mutant Bash TV show can be booked again.",
             "Every pool and stream has its own waves, and the last drive of the game is a real fight now.",
         }},
        {1107,
         "December 28, 2026",
         {
             "Copy your game in as you have it: the whole Steam folder or a zip. The app finds what it needs.",
             "Less flashing: big fires no longer blink, and Settings has a switch to reduce flashing.",
             "Captain Marshall's escape: the arrow leads you to whoever attacks him, and he is no longer nearly dead when you load.",
             "Hit something hard on the ATV and it throws you off. That is how you score the field goals.",
             "Cars and people have shadows in the sun.",
         }},
        {1046,
         "December 28, 2026",
         {
             "Mutant Bash TV goes on if you are down as a round ends.",
             "You can leave Subway Town on foot after the airship ride.",
             "Smaller flashes when you hold the trigger of a machine gun.",
         }},
        {1041,
         "December 28, 2026",
         {
             "The opening and closing movies play, if you add their files.",
             "Grenades land where you look, and no longer fly through people.",
             "Lights no longer flash the whole screen, and dark sewer rooms can be seen.",
             "Enemies show their wounds, glass reflects, and guards with shields turn more slowly on Easy and Normal.",
             "Three more places where you could get stuck are fixed.",
         }},
        {981,
         "December 27, 2026",
         {
             "Sharper ground while you drive. Lamps glow, floors shine, and clouds drift.",
             "Play with a controller only, with the names of its buttons.",
             "Larger text, and hold or tap for aiming and crouching.",
             "Lost Mutant Bash TV? You get back the ammo you came with.",
             "Played the original? Answer a few questions under Help.",
         }},
        {886,
         "December 27, 2026",
         {
             "The missions in the vault, the prison and the canyon can no longer get stuck where they did.",
             "Stanley's mail: the arrow knows the jump, and looks further ahead when you drive fast.",
             "A hint for enemies with a shield.",
             "Put the wrong files in? The app says what they are and what to do.",
             "This page is new.",
         }},
        {841,
         "December 27, 2026",
         {
             "Stuck? The menu can take you back to the start of the place you are in, or to the place before.",
             "Armor, spikes and tires for your car now do something, and you can see them.",
             "The arrow takes you right up to the sewer doors.",
             "Much less to draw out in the wasteland, so your phone should stay cooler.",
             "You now see and hear what you pick up.",
         }},
    };
    return kNews;
}

std::string newsKey() { return news().empty() || news()[0].lines.empty() ? "" : news()[0].date + ": " + news()[0].lines[0]; }

}  // namespace rage::app
