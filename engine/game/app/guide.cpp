#include "engine/game/app/guide.h"

#include "engine/game/app/app_name.h"

namespace rage::app {

std::vector<GuidePart> gettingStarted(const std::string& device) {
    return {
        {"In short", ""},
        {"From Steam on Windows, with a USB drive",
         "1. Install RAGE with Steam. Right-click it: Manage, Browse local files.\n"
         "2. On the drive, make a folder “RAGE”. Copy three folders into it from the one that opens: “base”, “virtualtextures” and “dlc”. They need about 16 GB of free space.\n"
         "3. Plug it in here; a Lightning port needs an adapter with power. In this app, tap “Add your game files”, then “Choose the game's folder”.\n"
         "4. If you do not see the drive, tap “Browse”. Open “RAGE” on it and tap “Open” at the top.\n"
         "5. Keep the app open until the copy is done; it says how long that takes. Then tap “New game”."},
        {"With a zip that is already on this " + device,
         "1. Do not tap the zip in the Files app: that unpacks it there, and takes up the space twice.\n"
         "2. In this app, tap “Add your game files”, then “Choose the game's folder”.\n"
         "3. You cannot choose the zip itself. Open the folder that it is in, such as Downloads, and tap “Open” at the top.\n"
         "4. Tap “Unpack it”, and keep the app open until it is done. Then tap “New game”.\n"
         "5. Now you can delete the zip in the Files app. Delete it under “Recently Deleted” there too, or it still takes up space."},
        {"What you need", ""},
        {"Nothing leaves this " + device, "The app never sends anything by itself, and it does not need the internet."},
        {"Your own copy of RAGE", "The game from 2011, for Windows, for example from Steam. Not RAGE 2. This app, " + std::string(kAppName) + ", comes without the game."},
        {"Free space", "About 15 GB for everything, or 10 GB for only the first part of the story. The computer needs about 23 GB for the game, and a drive about 16 GB."},
        {"On the computer", ""},
        {"Windows", "Install RAGE with Steam. Then, in Steam, right-click RAGE and choose Manage, then Browse local files. The folder that opens is the one you need. It has a folder “base” in it."},
        {"What to copy", "Only “base”, “virtualtextures” and “dlc”. The sewers are in “dlc”; if you do not have it, copy the other two. You can copy the whole folder “RAGE” too, but that is 23 GB instead of 16: the rest is mostly multiplayer, in “mp”, and the app never uses it. Do not delete anything in Steam's own folder."},
        {"Mac", "Steam installs RAGE only on Windows. The easiest way is to install it on a Windows computer and take the folder “RAGE” from there. Without one, there is Valve's free tool SteamCMD."},
        {"Mac, with SteamCMD",
         "We have not tried this ourselves. It downloads the Windows version with your own Steam account, and needs about 23 GB.\n"
         "1. Open the app Terminal. Type each of these lines, and press Return after it:\n"
         "mkdir ~/Steam && cd ~/Steam\n"
         "curl -sqL \"https://steamcdn-a.akamaihd.net/client/installer/steamcmd_osx.tar.gz\" | tar zxvf -\n"
         "./steamcmd.sh\n"
         "2. When it says “Steam>”, type these, with the name of your account in the third. It asks for your password, and perhaps for a code:\n"
         "@sSteamCmdForcePlatformType windows\n"
         "force_install_dir ./RAGE/\n"
         "login NAME\n"
         "app_update 9200 validate\n"
         "quit\n"
         "3. The game is then in your home folder, in “Steam”, then “RAGE”. If the download stops, type the lines from “./steamcmd.sh” on again."},
        {"Copy it to this " + device, ""},
        {"With a drive", "Make a folder “RAGE” on a USB drive with about 16 GB of free space, copy the three folders into it, and plug it into this " + device + ". Most drives work as they are. If this " + device + " does not show yours, format it as exFAT on the computer. That deletes everything on it. Here, choose “Add your game files”, then “Choose the game's folder”. If you do not see the drive, tap “Browse”. Open the folder “RAGE” on it and tap “Open” at the top. The app takes only what it needs. If the port here is Lightning and not USB-C, you need an adapter such as Apple's Lightning to USB 3, with a charger plugged into it."},
        {"From a shared folder", "This takes longer than a drive, and is harder to set up. We have not tried it ourselves. Both must be on the same network.\n"
         "1. On Windows, right-click the folder “RAGE”: Show more options, Give access to, Specific people. Choose yourself, then Share.\n"
         "2. Find the address: Settings, Network & internet, Wi-Fi or Ethernet, then the properties of your network. It is the number next to “IPv4 address”, such as 192.168.1.20.\n"
         "3. Here, in the Files app: Browse, the button with three dots, Connect to Server. Type smb:// and that number. Choose Registered User, with the name and the password of your Windows account, not the PIN. After that, choose the folder in this app, the same way as on a drive."},
        {"As a zip", "A zip of the three folders is fine too, or of the whole folder “RAGE”, made by Windows or a Mac, with any name. The app unpacks it: choose the folder that the zip is in, on a drive or on this " + device + ", such as Downloads. If the game is in several zips, put all of them into one folder. Or put them into the app's folder: in the Files app, open " + appFolder(device) + ". A zip on this " + device + " and the game both need free space: about 31 GB with only the three folders in the zip, up to 40 GB with everything. When the game is unpacked, you can delete the zip. Unpack other kinds, such as 7z or rar, on the computer. We have tried a zip on a real device."},
        {"With a cable", "Connect this " + device + " to the computer. On a Mac open the Finder, on Windows the app Apple Devices or iTunes. Choose this " + device + ", then Files, and drag a folder “RAGE” with only the three folders in it onto " + kAppName + ", which is this app. This copies all that is in it, so you need about 16 GB of free space here. The app notices when it is done."},
        {"With the Files app", "However the folder gets to this " + device + ": you can also put it into " + appFolder(device) + ", yourself. The folders “base” and “virtualtextures” must be inside it. The app notices when it is there."},
        {"While it copies", "Keep the app open and this " + device + " awake; it says how long it takes. We expect 5 to 10 minutes from a fast drive, and half an hour or more from a slow one or over a network. If it stops, start it again: it continues where it left off."},
        {"If something is missing", ""},
        {"“This folder cannot be used”", "Choose the folder “RAGE” itself, the one that has “base” in it, and wait until Steam has downloaded the whole game."},
        {"The files are in iCloud", "In the Files app, touch and hold the folder and choose “Download Now” or “Keep Downloaded”. Wait until all of it is there."},
        {"“This copy of the game is not complete”", "In Steam, right-click RAGE and choose Properties, then Installed Files, then Verify integrity of game files. Then copy again. Files that are already here are not copied twice."},
        {"The game is in the wrong language", "In Steam, right-click RAGE, choose Properties, then Language, and pick another one. Wait for the download, then copy again. If people still speak the old language, choose the new one in the menu: Settings, Sound and text, Game language."},
        {"A place is gray", "Its pictures are not here yet. “Copy more of the game” in the menu lists every missing place and its file, and copies them from your drive or computer."},
        {"Something else", "Choose “Copy a report” under “Help”, and paste it " + std::string(kWhereToWrite) + "."},
        {"The first steps", ""},
        {"By touch", "Left thumb: walk. Right thumb: look. The buttons on the right shoot, aim, jump and crouch. When you can use something, a button with a hand appears. “Help” in the menu explains every button."},
        {"With a controller", "It works for the whole game and its menus: connect it in the Settings app under Bluetooth, and “Help” in the menu explains every button. Only what belongs to iOS is made for touch: choosing the folder, writing a comment and sharing a report. The button that goes back closes these windows."},
        {"Where to go", "The arrow at the top points to what comes next. In the menu, under “Jobs”, you choose which job it follows."},
        {"When you fall", "When its defibrillator is ready, your suit can bring you back. Swipe on each side the way its arrow points, again and again: that fills the bar. Then tap once when the light is in the ring. With a controller, push the sticks and pull a trigger. The fuller the bar and the closer the light, the more health you get. If you do nothing, you still get up, but with little health. After that it needs time to recharge."},
        {"Saving", "The game saves by itself. You can keep three separate games."},
        {"Can't get any further?", "In the menu, choose “Stuck? Back to the start of this place”. You lose what you did since you got there. The menu asks first, and shows how much playing time that is."},
        {"Still stuck?", "“Go back further” in the menu takes you to the place before, or to an earlier save. Your last save is kept there too."},
        {"Too hard?", "Settings, Difficulty. You can change it at any time."},
        {"Tips", ""},
        {"The shotgun", "No shop sells it. It is the reward for repairing the radio tower, a job from the Outrigger settlement."},
        {"What shops show", "Some ammo and upgrades appear only when you own the weapon. Others are always there, so check before you buy. You can sell ammo for weapons that you do not have."},
        {"Before the prison", "Stock up on ammo and bandages in Wellspring. There is no shop in the prison."},
        {"Short of money?", "Many side jobs pay 100 to 200 dollars each: look at the job boards, and ask around in Subway Town. Many main jobs pay nothing."},
        {"Armored enemies", "Keep Feltrite and AV2x rounds, Pulse Shot and Fat Mammas for them. They do twice the damage to armor."},
        {"Energy cores", "Shoot the glowing core, or throw two EMP grenades close to it, and it stays off. A few in the prison give way only to an EMP grenade, and come back after five seconds."},
    };
}

std::vector<GuidePart> whatWorks() {
    return {
        {"Works", ""},
        {"The story", "From the first drive to the end, in both parts of the wasteland. Our automatic test player finishes it; you may be the first person to do so."},
        {"Beside the story", "Side jobs, job boards, the sewers, races, the garage, shops, the workbench, Mutant Bash TV, and the card, dice, knife and banjo games."},
        {"Achievements", "Our test player has reached all 44. They stay in this app: there is no Game Center."},
        {"Playing", "By touch or with a controller. We have not tried a real controller yet, only a simulated one. Keyboard and mouse do not work in the game. The game saves by itself, and you can keep three separate games."},
        {"Not yet, or different", ""},
        {"Multiplayer", "Nobody can play with or against others. One of the Legends of the Wasteland, made for two, can be played alone: “Try something” in the menu."},
        {"The Scorchers", "We have not tried this add-on. The sewers, which came separately, work."},
        {"Languages", "People speak the language of your copy of the game. The menus of this app are in English only. We have tried only the English version of the game."},
        {"Older devices", "The app needs iOS 15 or later. We have tried it from iOS 16.4 on, but only in a simulator on a computer."},
        {"Long sessions", "We have tried only one real iPhone so far, and no real iPad. If yours gets hot or slow, lower “Visual effects” in the settings, under Graphics."},
        {"The two movies", "The movies at the start and the end play only if you convert them on a computer first. Without them the game starts and ends without a movie, and nothing else is missing."},
        {"Other versions", "We tried it with the version from Steam. An older version from a disc, without updates, should start, but we had no copy to try."},
        {"Feel", "Some rules are not written in the game's files, so we had to guess them. If something feels wrong, tell us: “Help”, then “Copy a report”."},
    };
}

}  // namespace rage::app
