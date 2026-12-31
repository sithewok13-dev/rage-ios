# Serenity Now

Serenity Now is an app for iPhone and iPad that plays RAGE, the game from 2011, from your own copy of it. The engine is written
new, in C++17 and Metal. This repository has no files of the game (only a few screenshots), and the app comes without it: you need the version for
Windows, for example from Steam. Not RAGE 2.

![A buggy on a dirt road in the wasteland, with the ruined city ahead](docs/screenshots/2-wasteland.jpg)

Pictures from the engine running on a computer, so without the touch buttons. The game and its art are id Software's.
More of them are in [docs/screenshots](docs/screenshots).

- **What works, and what does not:** the story from the start to the end, with its side jobs, races, shops and small games, by
  touch or with a controller. A program that plays by itself has finished it; perhaps nobody has done so by hand yet. It was
  tried on one real iPhone, and otherwise in simulators. There is no multiplayer, the add-on The Scorchers was not tried, and
  the menus of the app are in English only. The app has the whole list under "Help", "What works so far" (`whatWorks()` in
  `engine/game/app/guide.cpp`).
- **What you need:** an iPhone or iPad with iOS 15 or later (tried from 16.4 on), about 15 GB of free space on it, or 10 GB for
  the first part of the story, and a computer with Windows to install the game with Steam. Other ways are in the app.
  On an old device with little memory the largest places may not run; the app warns before it copies anything.
- **Getting the app:** the file, an `.ipa`, is under "Releases" on this page. It is not in the App Store and not signed, so you sign
  it yourself, with a signing app such as Feather and an Apple account or a certificate of your own. With a Mac you can also build
  it. Both ways are in [apple/README.md](apple/README.md).
- **Getting the game onto the device:** three of its folders are enough, `base`, `virtualtextures` and `dlc`, together 16 GB:
  as a folder or as zips, from a USB drive, a shared folder, over a cable, or from
  the Files app. The app copies or unpacks what it needs and tells you every step, under "Getting started". What it takes, and what
  it makes of incomplete files, is in [docs/own-copy.md](docs/own-copy.md), also a way with a Mac alone that we have not tried.
- **When something is wrong, or feels off:** choose "Copy a report" under "Help" in the app and paste it into a new issue on this
  page, with a few words from you. It has the version, the device, your place in the game and what happened last, but not who you are.
- **The code:** [docs/architecture.md](docs/architecture.md) tells how it is built, where to begin reading, and how to build and test
  it on Linux. [docs/checks.md](docs/checks.md) has the checks that play the game before a new version.
- **The two movies at the start and the end:** [docs/films.md](docs/films.md).
- **Your data:** the app has no network code. It sends nothing; you can make a report and send it yourself.

The code is free software under the [GNU General Public License, version 3](LICENSE). That covers this code, not the game.

This is not a product of id Software, Bethesda Softworks, ZeniMax Media or Microsoft, and none of them endorses it. RAGE is a
trademark of its owner. To play, you need your own copy of the game. The notices for the work of others are in
[THIRD_PARTY.md](THIRD_PARTY.md), and in the app under "Help", "Notices".
