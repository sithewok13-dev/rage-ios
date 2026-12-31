# How it is built

An engine, written from nothing in C++17, that plays the story of RAGE (2011) from the player's own copy of the game: an app
for iPhone and iPad with Metal, and tools for Linux that run the same game without a screen. No file of the game is in here.
All that is the game's own (levels, texts, scripts, sounds) is read from the player's copy while it runs.

## Build and test on Linux

    sudo apt-get install -y build-essential cmake git python3
    git clone <this repository> rage && cd rage
    cmake -B build -DRAGE_WERROR=ON
    cmake --build build -j4
    ctest --test-dir build -j4

The tests need nothing of the game: what they read is made up. There is nothing else to install, no library and no submodule.
`-DRAGE_SANITIZE=ON` in a second folder builds with the address and undefined-behaviour sanitizers. With a copy of the game
at hand, `docs/checks.md` has the checks that play it, and `docs/own-copy.md` tells which of its files are needed. The app
needs a Mac: `apple/README.md`.

## What is where

Each line uses those above it, with one or two exceptions. Every header begins with what it is for, and often with how it is used.

| | |
| --- | --- |
| `engine/core` | vectors, the camera, a capsule that walks and collides, touches |
| `engine/scene` | `scene.h`: a level as every renderer gets it. It knows no file format and no graphics interface |
| `engine/render` | what both renderers share: what to draw, which pages of textures to load, particles, occlusion, the look |
| `engine/formats` | readers for the game's files. `resources.h` opens the archives, `rage_level.h` turns a level into a `Scene` |
| `engine/swf`, `anim`, `audio`, `ai/nav` | consoles in the levels, characters, the mixer, ways over walkable floor |
| `engine/game/world` | the logic of a level: entities, triggers, jobs, and the machine that runs level scripts |
| `engine/game/story` | what goes across levels: jobs, belongings, people, the save |
| `engine/game/cards`, `vehicle` | the card game; vehicles, roads and who drives there |
| `engine/game/play` | a level that is played: `Game`, the enemies, weapons, the arrow. `cinematic`, `town`, `opening` and `race` belong to it |
| `engine/game/app` | what is around the game (menu, settings, slots, reports), without UIKit |
| `engine/render/preview` | the renderer that draws on the processor |
| `apple` | the app: Metal, sound output, views, the import of the game's files |
| `tests` and the folders `tests` in `engine` | the tests, and a made-up game for them |
| the folders `cli` | the tools |

## A step

The game goes on in steps of 1/60 s, whatever the display does. `Game::update(dt, input)` makes as many as have come due, and
`draw` and `picture` work out what lies between two of them. The same start, seed and input give the same game, so two builds can be
compared line by line.

`Game::step` (`engine/game/play/game.cpp`) goes roughly like this:

1. The parts: a `GamePart` (`part.h`) is something that runs along with a level, such as cinematics, towns, races or drop ships.
2. The player moves, uses things and shoots, or drives.
3. The enemies.
4. The world: `World::step` runs the timers, triggers and scripts and leaves events behind.
5. Those events are handed to the game, the parts and the story.

An entity of a map gets its behaviour by the name of its class: an `EntityLogic`, put down with `World::registerClass` in one of the
`entities*.cpp`. What needs a picture or a sound leaves `World` as an `Event`, as it knows neither.

## A frame

`drawInMTKView:` in `GameViewController.mm` gathers the input, calls `PlaySession::update` (the game's steps, then the sounds and the
`DynamicFrame` with all that moves) and shows the display and the menu. `MetalRenderer::draw` then culls, copies the
pages of textures that have come, draws the scene, what is blended and the last step over the whole picture. Up to
`kFramesInFlight` frames are under way at a time, and each holds on to its scene until the GPU is done with it.

## The two renderers

`MetalRenderer` is for the phone. `software_renderer` makes pictures on Linux, for tests, for looking at a level and as a
reference in the checks of the app. Both draw from `Scene`, `DrawList` and `DynamicFrame` and share what is in `engine/render`,
but each has its own shading: a change to how something looks has to be made in `Shaders.metal` and in
`software_renderer.cpp`.

## Pages

The textures of a level are far larger than memory: they are cut into pages, in files of gigabytes. `PageStreamer`
(`engine/render/page_streamer.h`) works out which of them matter from where the player stands, and reads and unpacks them on
threads of its own, into a pool of a fixed size. A table for each texture tells where a page is, or the next coarser one that is there. A
small picture of what is in view is read back from the GPU and says which come first. The game's pages are packed in a way
of their own (`vt.h`); `page_atlas.h` turns them into something a GPU can sample.

## Levels

`Campaign` (`play/campaign.h`) names the next level. `loadGameAssets` reads what the game needs of it, a `LevelProvider` makes
the `Scene`, both off the main thread, and `Game::start` puts the `World` together. The old level goes before the new one comes where memory
is short. When `Game::leaving` says so, the story keeps how the level was left, and it begins anew. The comment at
the top of `campaign.h` has this as code.

## Saves

`Story` holds what outlives a level, among it the state of every level that was visited. Classes read and write their state with
one function for both ways (`StateIo`), so that these cannot come apart, and what a later version added is told by the version in
the file. `save_file.h` writes next to the old file and renames, so there is always a whole one. `save_history.h` keeps some
earlier ones and one for an end without warning. Saves of earlier versions have to load.

## Scripts

The levels have scripts in a language that looks like C. `script_program.h` reads them from the player's copy when a level
loads, `script_machine.h` runs them. That holds for the maps in `runsLevelScript`; for others some functions are run
(`levelScriptParts`) and the rest is written by hand in C++, in `entities*.cpp`. A function that cannot be read is left out and named.

## Threads

The game is for one thread. Others load levels, read pages and sounds, look for what walls hide, and work out a few things beside
the game (`Aside` in `play/aside.h`: whoever asks for the result waits for it, so the game stays the same each time).

## The scripted player

`rage_play` plays the real game without a screen: by commands, by the steps of the story, or as a bot that only follows
the arrow, from the first level to the last. Without arguments it lists all that it can do. Most faults were found that way.
`rage_play` and `rage_preview` also write pictures; those are made from the game and stay out of here.

## The other tools

All but `rage_preview` need a copy of the game. Most tell what they can do when called without arguments, the rest at the top of
their source, which is in the folder `cli` next to what they use.

| | |
| --- | --- |
| `ragels` | lists, reads and checks the archives |
| `rage_copy`, `rage_pages` | the files that are needed out of an installation; the small file with the pictures of the menus |
| `rage_preview` | a level, or a made-up one, as a picture |
| `rageanim`, `rage_sound`, `rage_screen` | check animations; check and play sounds; draw the consoles in the levels |
| `rage_world_run`, `rage_story_run`, `rage_steps` | the logic of a level, the first mission, and the main story without fights |
| `rage_drive`, `rage_town`, `rage_card_table` | driving; what the towns sell; the card game many times over |
| `rage_load`, `rage_memory` | how long a level takes to load, and how much memory |
| `rage_app_look` | the menu and the buttons as the app lays them out, as JSON |

## Where to begin

`engine/scene/scene.h`, then `engine/game/world/world.h`, `engine/game/play/game.h` and `part.h`: the comments at the top first.
For something small to follow from end to end, take a class in `entities.cpp` and its test in `engine/game/world/tests`.

## More about single matters

`docs/flashing.md`: how flashing light is counted and limited. `docs/textures.md`: which textures a device gets, and what is known of
them. `docs/films.md`: the two films. `docs/texts.md`: every text of the app with its place in the source, for proofreading;
it is made by hand and can be behind.

## Customs

- What is not known but chosen is called a guess where it stands.
- Files of the game may be damaged or missing: readers check every bound, and what is missing is named, not a crash.
- A fault is mended together with a test that fails without it.
- Nothing of the game comes in here: no files, no pictures, no texts, no scripts, also not in tests or messages.
