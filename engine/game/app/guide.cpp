#include "engine/game/app/guide.h"

#include "engine/game/app/app_name.h"

namespace rage::app {

std::vector<GuidePart> gettingStarted(const std::string& device) {
    return {
        {"What you need", ""},
        {"Nothing leaves this " + device, "The app never sends anything by itself, and it needs no internet."},
        {"Your own copy of RAGE", "The game from 2011, for Windows, for example from Steam. Not RAGE 2. The app comes without the game."},
        {"Room", "About 9 GB for the first part of the story, 15 GB for everything. The computer needs about 23 GB for the game."},
        {"On the computer", ""},
        {"Windows", "Install RAGE with Steam. Then in Steam: right-click RAGE, Manage, Browse local files. The folder that opens is the one you need. It has a folder “base” in it."},
        {"Mac", "Steam installs RAGE only on Windows. The easiest way is to install it on a Windows computer and take the folder “RAGE” from there. Without one, Valve's free tool SteamCMD can load the Windows version with your own account. We have not tried this way ourselves."},
        {"Onto this " + device, ""},
        {"With a drive", "Copy the folder “RAGE” onto a USB drive in the format exFAT and plug it into this " + device + ". Here, choose “Add your game files”, then “Choose the game's folder”, and pick it on the drive. The app takes only what it needs."},
        {"From a shared folder", "Share the folder on your computer. In the Files app: Browse, the button with three dots, Connect to Server. Then choose it here in the same way. It takes longer than a drive."},
        {"With a cable", "Connect this " + device + " to the computer. On a Mac open the Finder, on Windows the app Apple Devices or iTunes. Choose this " + device + ", then Files, and drag the folder onto " + kAppName + ". This copies everything, about 23 GB."},
        {"While it copies", "Keep the app open and this " + device + " awake; it says how long it takes. As a rough idea, 10 GB take about 5 minutes from a drive or by cable and 15 to 20 minutes over a slow network. If it stops, start it again: it goes on where it was."},
        {"If something is missing", ""},
        {"“This folder cannot be used”", "Choose the folder “RAGE” itself, the one that has “base” in it, and wait until Steam has loaded the whole game."},
        {"“This copy is not complete”", "In Steam: right-click RAGE, Properties, Installed Files, Verify integrity of game files. Then copy again. What is there already is not copied twice."},
        {"No voices, or in another language", "Set RAGE to English in Steam, under Properties, Language, and copy again."},
        {"A place is grey", "Its pictures are not here yet. “Copy more of the game” in the menu lists every place that is missing, with its file."},
        {"Something else", "Choose “Send feedback” under “Help and log”."},
        {"The first steps", ""},
        {"By touch", "Left thumb: walk. Right thumb: look. The buttons on the right shoot, aim, jump and crouch. When you can use something, its button appears."},
        {"The way", "The arrow at the top leads to what comes next. In the menu under “Jobs” you choose which job it follows."},
        {"Saving", "The game saves by itself. In the menu you can keep three games next to each other."},
        {"No way on?", "In the menu, choose “Stuck? Back to the start of this place”. You lose what you did since you came in. The menu asks first, and shows how much play that is."},
        {"Still stuck?", "“Go back further” in the menu leads to the place before, or to an earlier save. Your last save is kept there too."},
        {"Too hard?", "Settings, Difficulty. You can change it at any time."},
        {"Good to know on the way", ""},
        {"The shotgun", "No shop sells it. You only get it for the job at the radio tower, from the Outrigger settlement."},
        {"What shops show", "You see ammo and upgrades only for weapons that you own. Sell ammo for weapons that you do not have."},
        {"Before the prison", "Fill up in Wellspring. The next shop is a long way off, in Subway Town."},
        {"Short of money?", "Side jobs pay, 100 to 350 dollars each: look at the job boards, and ask around in Subway Town. Many main jobs pay nothing."},
        {"Armoured enemies", "Keep Steel, Feltrite and AV2x ammo for them. It does twice the damage to armour."},
        {"Energy cores", "One EMP grenade only switches a core off for a few seconds. Throw two in a row, close to it."},
    };
}

}  // namespace rage::app
