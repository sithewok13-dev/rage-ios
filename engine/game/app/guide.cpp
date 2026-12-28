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
        {"As a zip", "A zip of the folder is fine too, made by Windows or a Mac, with any name. The app unpacks it: from a drive, choose the folder it is in. Or put it into the app's folder; then it needs room for the zip and the game. Other kinds, such as 7z or rar, have to be unpacked on the computer."},
        {"With a cable", "Connect this " + device + " to the computer. On a Mac open the Finder, on Windows the app Apple Devices or iTunes. Choose this " + device + ", then Files, and drag the folder onto " + kAppName + ". This copies everything, about 23 GB. The app sees by itself when it is done."},
        {"While it copies", "Keep the app open and this " + device + " awake; it says how long it takes. As a rough idea, 10 GB take about 5 minutes from a drive or by cable and 15 to 20 minutes over a slow network. If it stops, start it again: it goes on where it was."},
        {"If something is missing", ""},
        {"“This folder cannot be used”", "Choose the folder “RAGE” itself, the one that has “base” in it, and wait until Steam has loaded the whole game."},
        {"The files are in iCloud", "In the Files app, hold your finger on the folder and choose “Download Now” or “Keep Downloaded”. Wait until all of it is there."},
        {"“This copy is not complete”", "In Steam: right-click RAGE, Properties, Installed Files, Verify integrity of game files. Then copy again. What is there already is not copied twice."},
        {"The game is in the wrong language", "In Steam, open the Properties of RAGE and choose another language. Wait for the download, then copy again."},
        {"A place is gray", "Its pictures are not here yet. “Copy more of the game” in the menu lists every place that is missing, with its file."},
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
        {"Armored enemies", "Keep Steel, Feltrite and AV2x ammo for them. It does twice the damage to armor."},
        {"Energy cores", "One EMP grenade only switches a core off for a few seconds. Throw two in a row, close to it."},
    };
}

std::vector<GuidePart> whatWorks() {
    return {
        {"Works", ""},
        {"The story", "From the first drive to the end, in both parts of the wasteland. Our test robots finish it; you may be the first person who does."},
        {"On the side", "Side jobs, job boards, the sewers, races, the garage, shops, the workbench, Mutant Bash TV, and the card, dice, knife and banjo games."},
        {"Playing", "By touch or with a controller. The game saves by itself, in three places."},
        {"Not yet, or different", ""},
        {"Multiplayer", "Not included. Only the story for one player."},
        {"The Scorchers", "We have not tried this add-on."},
        {"Languages", "People speak the language of your copy. The menus of this app are in English only. We have tried only the English version of the game."},
        {"Long sessions", "Few phones have been tried. If yours gets hot or slow, choose lower effects under Picture."},
        {"The two movies", "At the start and the end, only if you convert them on a computer first."},
        {"Other versions", "We play with the one from Steam. One from a disc, without updates, loads, but nobody has played it through."},
        {"Feel", "Some rules are not written in the game's files, so we judged them by eye. If something feels wrong, choose “Send feedback”."},
    };
}

}  // namespace rage::app
