# rage-ios

Serenity Now is an app for iPhone and iPad that plays RAGE, the game from 2011, from your own copy of it. The engine is written
new, in C++17 and Metal. This repository has no files of the game, and the app comes without it: you need the version for
Windows, for example from Steam. Not RAGE 2.

- **What works, and what does not:** the app says it itself, under "Help", "What works so far" (`whatWorks()` in
  `engine/game/app/guide.cpp`). In short: the story from the start to the end with its side jobs and races, by touch or with a
  controller. A program that plays by itself has finished it; perhaps nobody has done so by hand yet. It was tried on one real
  iPhone, and otherwise in simulators. There is no multiplayer.
- **What you need:** an iPhone or iPad with iOS 15 or later (tried from 16.4 on) and about 15 GB of free space, or 10 GB for
  the first part of the story. How the game gets onto the device is in the app under "Getting started".
- **Building the app:** [apple/README.md](apple/README.md). It needs a Mac with Xcode.
- **The code:** [docs/architecture.md](docs/architecture.md) tells how it is built, where to begin reading, and how to build and test
  it on Linux. [docs/checks.md](docs/checks.md) has the checks that play the game before a new version.
- **The two movies at the start and the end:** [docs/films.md](docs/films.md).
- **Your data:** the app has no network code. It sends nothing; you can make a report and send it yourself.

This is not a product of id Software, Bethesda Softworks, ZeniMax Media or Microsoft, and none of them endorses it. RAGE is a
trademark of its owner. To play, you need your own copy of the game. The notices for the work of others are in
[THIRD_PARTY.md](THIRD_PARTY.md), and in the app under "Help", "Notices".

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
