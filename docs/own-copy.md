# Playing with your own copy: getting the files onto a device

How it works, and what is not tried. Sizes are those of the PC version from Steam, English voices.

## What is needed

The engine reads the game's files as they are. Nothing is converted, so there is no "data set" to build: it is a choice of
files, in the same folders as in the installation.

| | files | size |
| --- | --- | --- |
| the whole installation | 360 | 22.8 GB |
| `mp/`, a second game for several players | 69 | 7.3 GB |
| programs, DirectX, videos, `.pageLines`, settings | | 0.5 GB |
| **needed for all levels of the single player game** | 54 | **15.0 GB** |

Of the 15.0 GB, 2.4 GB are the archives and sounds in `base/`, 1.8 GB are `_vmtr.pages` (people, things and menus) and
10.8 GB are the page files of the levels. Each level's list in the archive names its page files, so the choice needs no table
in this repository, and it can be made for a few levels only: the first wasteland with its town takes 6.9 GB.

So a drive or a zip needs only three folders of the installation: `base/`, `virtualtextures/` and `dlc/` (the sewers; not everybody
has it). With what is in them and not needed that is 15.3 GB. The whole
story was played to its end with only these files, on Linux and without drawing it, and it never asked for another one. The
files with pictures were checked by the lists that the levels have of them: none names one in `mp/`. Of the 15.0 GB nothing more
can go: every page file belongs to a level that the story, a side job or a race leads to, or to people, things and menus.
The app itself leaves out the rest too, whatever it is given.

## On a Mac: the Windows version with SteamCMD

Not tried by us. Put together from what is public: Valve's page about
[SteamCMD](https://developer.valvesoftware.com/wiki/SteamCMD) and what others wrote about it. 9200 is RAGE's number at Steam.
In the app Terminal:

    mkdir ~/Steam && cd ~/Steam
    curl -sqL "https://steamcdn-a.akamaihd.net/client/installer/steamcmd_osx.tar.gz" | tar zxvf -
    ./steamcmd.sh

and at its prompt `Steam>`, with the name of your own account; it asks for the password, and perhaps for a code:

    @sSteamCmdForcePlatformType windows
    force_install_dir ./RAGE/
    login NAME
    app_update 9200 validate
    quit

The game is then in `~/Steam/RAGE`.

## From a shared folder of a Windows computer

Not tried by us. The device and the computer must be on the same network.

1. Share: right-click the folder `RAGE`, Show more options, Give access to, Specific people; choose yourself, then Share.
2. Find the address: Settings, Network & internet, Wi-Fi or Ethernet, the properties of the network, "IPv4 address".
3. On the device, in the Files app: Browse, the button with three dots, Connect to Server, `smb://` and that address, Registered
   User, the name and the password of the Windows account (not the PIN). Then choose the folder in the app.

## What there is: `rage_copy`

    cmake -B build && cmake --build build --target rage_copy
    build/engine/formats/rage_copy "…/steamapps/common/RAGE"            lists what is needed, and names what is missing
    build/engine/formats/rage_copy "…/steamapps/common/RAGE" Rage       makes the folder for the device
    … --only wasteland1/      … --only wasteland1,wellspring      … --language french

It only reads the installation. A copy that was interrupted goes on where it stopped, and it checks the free space before it
starts. The choice takes less than 0.1 seconds and about 40 MB of memory on a PC; copying needs 1 MB.

The folder `Rage` then goes into the folder of the app, which is called Serenity Now: with Finder or iTunes over a cable, or with
the Files app (On My iPhone > Serenity Now) from a drive or a shared folder. There is no need for zip files on this way, but they work: see below.

For Windows it builds with MinGW, without CMake (not tried on a real Windows yet):

    g++ -std=c++17 -O2 -DNOMINMAX -D_FILE_OFFSET_BITS=64 -static -I. engine/formats/cli/rage_copy.cpp ^
        engine/formats/installation.cpp engine/formats/resources.cpp engine/formats/inflate.cpp engine/formats/game_files.cpp -o rage_copy.exe

## The pictures of menus and maps without the big page file

The card table, the maps and the menus take their pictures from `virtualtextures/_vmtr.pages`, which is large. On a device
without the room for it, a file of about a hundredth of its size does as well. `rage_pages` makes it from your own copy of
the game:

    cmake -B build && cmake --build build --target rage_pages
    build/engine/formats/rage_pages ROOT _vmtr_small.pages

`ROOT` is the folder that holds `base/`. Copy the result to `virtualtextures/_vmtr_small.pages` in the game's folder on
the device (Files app: On My iPhone > Serenity Now, which is the app, > `Rage`). It is
read only when `_vmtr.pages` is not there; whoever has that needs nothing else. Without either, the screens work but show no
pictures. Do not pass the file on: it holds the game's own pictures.

## Can the phone do it itself?

Yes, as there is nothing to compute. What the choice costs is far below what loading a level costs. What counts is

- **room**: 15.0 GB, or 13.2 GB with the small extract of `_vmtr.pages` (`rage_pages`), where most people and things then have
  no pictures. Zip files need room twice for the one that is being unpacked; a plain folder does not.
- **time**: at 35 MB/s, about what a cable with USB 2 gives, 15 GB take 7 minutes; at 10 MB/s over a slow network 25
  minutes. These speeds are assumed, not measured.
- **being left alone**: iOS stops an app in the background, so it has to go on after an interruption. `copyInstallation`
  does.

The phone cannot fetch the game from Steam: that takes the owner's sign-in and Steam's own program. The files have to come
from a computer or a drive.

## What there is in the app

1. In the app, "Choose the game's folder" on the panel "Add your game files" (`GameImport.mm`): the system's folder picker, which reaches
   drives at the USB-C socket and shared folders, then the sizes, a question, and the copy with what is done and how long it
   still takes. It can be stopped, and goes on later from the file it was at, also after the app ended. The check in
   the simulator opens the picker and copies a made-up game of a few bytes. No test of ours covers a real drive, a shared folder
   or gigabytes; leaving the app in the middle of it was tried only in the simulator, for a moment. The time that is told beforehand comes from reading the folder for a
   second; the check knows a full device, a wrong folder, and a copy that broke off and goes on (`first_start.h` has the texts).
2. On the same panel, only the first part of the world to begin with (9.7 GB, 9.3 GB without the sewers), the rest later: "Copy more of the game" in the
   menu, or where the story leads to a place that is not there yet. The first part includes the race that the story asks for,
   which is kept with the tracks. The app recommends everything wherever there is room for it: with the first part alone
   the story stops after the first wasteland.

Other editions may have other patches or languages; the tool lists what it finds, but only the one above has been looked at.

## What people bring instead, and what the app does

| | |
| --- | --- |
| the whole Steam folder, or a folder around it | found up to two folders further in; only what is needed is copied |
| only `base/`, or the `.pages` in the wrong folder | says which folder is missing, or which one to move |
| a zip by Windows, a Mac or anything else, under any name | unpacked by the app (stored or deflate, also beyond 4 GB): from a chosen folder, or from the app's own. There it stays until the player says otherwise: the app asks about every zip, and before it deletes one it reads all that came from it once more. `mp/`, programs and `__MACOSX` are left out |
| several zips, one of them missing, half downloaded, or still in iCloud | the others are unpacked; the one that cannot be used is named, with why. In the app's own folder only while the game lacks something. Without the main archive the app says that all zips belong in one folder |
| a zip with a password, or packed in another way; 7z, rar, a disc image, an installer | named, with what to do on the computer |
| half a file or half a zip | named; copying again goes on from there |
| files that are only in iCloud or the like | counted, with how to load them in the Files app |
| RAGE 2, a console version, a version without the story | named |
| no updates (from a disc) | taken; it should load, but there was no such copy to try |
| voices in another language | all that are there are taken. People and texts are in that language; with more than one it is English, and the player can choose in the settings. The archive has the texts of nine languages and the lengths of the voices of eight, in the same format; only the English voices were ever heard |
| large letters in names | do not matter |
| too little room | says how much is missing, and looks again when the player comes back |
| copying by hand while the app is open | the app waits until nothing changes anymore, and goes on by itself |
| the app put away or closed in the middle | goes on where it was; a compressed file starts over |
| a file deleted later | its places are listed under “Copy more of the game” |

Tried with made-up files, and zips with real ones of up to 5.5 GB on Linux. On the one real iPhone the game came in as zips, by way
of the Files app. Not tried: a real drive, a real iCloud folder, a real demo.

The files stay with their owner: neither the tool nor the app sends anything anywhere, and the result must not be passed on.
