# Checks before a new version

Beside the tests (`ctest`), which need nothing of the game, these play it. They need the player's own copy of the game, and
what they write is made from it: keep it out of the repository.

1. **The story by its steps:** `rage_play GAMEDIR new --stop --seed N --save FILE loop story` for the seeds 1, 2, 3, 1893 and
   1896. Nothing may fail, but for seed 1 at present: there the bot shoots all its ammunition, hides from
   a mounted gun and stays there. The falls (`Died player1` with `--log`) are counted and compared with the version before.
2. **The whole game by the arrow:** `engine/game/play/cli/whole_game.sh RAGE_PLAY GAMEDIR OUT SEED...`. Every run has to get to
   the END. Here every change of level goes through the save.
3. **The same in one go:** `ONEGO=1 engine/game/play/cli/whole_game.sh ...`, at least one seed before every version. The app
   does not read its save while it runs, and what is right only after loading, or only without, shows only here.
4. **Whether a save holds everything:** `rage_play GAMEDIR continue --save FILE --twins DIR ...` lets two go on from each arrival,
   one from memory and one from the save, and tells what differs first. With `--twins-every 1 --twins-quick` it does so in the
   middle of a level, whenever the app would save on its way to the background. `--twins-do "close census wait 25 census"`
   compares the enemies, `surroundings` in place of `census` everything else.
   How much somebody would lose whose app ends at any moment: `--losses`, with the whole game as in 3.
5. **Ended without warning at any moment:** `rage_play GAMEDIR continue --ends DIR --save FILE --seed N monkey 20 wild killed 80
   monkey 80 wild`, over and over with other seeds, kills its own process while it plays. DIR holds the slots as the app names
   them, the first one being "Rage saved game.dat". The next run goes on from what is there, by either answer, and compares.
   With `killed 80` before any other commands they are what goes on until then. Look at the lines with `ENDS`: `WRONG` is a
   fault, and after `MORE` stands what he has more of than when it was saved. A wingstick that was on its way back is one of
   these, rightly.
6. **The same with pictures and without:** `engine/game/play/cli/same.sh RAGE_PLAY GAMEDIR SAVES`, with a folder of some 25
   saves from all over the game; a minute and a half on four cores. It names the first step and the things that are not the
   same. With `B="--draws --pictures"` also the materials are loaded. With `A="--frames 60" B="--frames uneven"` (or 30, 15,
   120) it shows whether the game depends on how many pictures a phone makes. Whatever could not be compared counts as a fault.
7. **What an ear makes of it:** `--heard FILE` with any of these (with `whole_game.sh` in `OPTIONS`, the path in full) writes down
   what became of every sound: when, where, how loud after everything, and for spoken lines how long they were above all the
   rest. `engine/game/play/cli/heard.py FILE...` lists what somebody would notice: lines that never sound, are cut, talked over
   or drowned, loops left on, sounds that are lacking, moments that are too loud, subtitles that do not go with the voice.
   `heard.py --against OLD NEW` compares two versions. Much of what it lists is the game's own doing or the player's: look at
   the script before anything is mended. A line counts as heard when it is above the rest where a phone still sounds; that
   threshold is chosen, not measured.
8. **No step that takes too long:** the whole game as in 3 with `OPTIONS="--person --damage 0.6 --files --most-links 300000"`. No
   line may hold `HITCH`. It counts the links of the paths that one step looks at for the arrow, not the time, and so it does
   not matter what else the machine does. Up to 280000 have been seen in the large half of the Dead City; the fault that made
   the game stutter before a shut gate took 455000. That one also shows by standing still there for 20 seconds with
   `--most-links 200000`: `place -10424 -2504 2908 0 wait 20`. What else makes a step long it does not see.
9. **Nothing that only grows:** the whole game as in 3 with `--piles --draws --pictures --sounds FILE` in `OPTIONS`, and one level
   entered 40 times with `outandin wait 15 memory NAME` over and over. Each line `memory` tells what is in use, how many there
   are of what could pile up, the size of the save and how long steps took since the last such line. For the same level the
   memory in use without recordings has to stay within some 15 MB over the whole game. Recordings fill up to 48 MB and stay
   there. A picture (`shot`, and `monkey` now and then) loads some 135 MB for the renderer of this tool until the level is left.
   What the app itself keeps for its screen is not in it.
