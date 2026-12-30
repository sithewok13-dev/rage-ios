# Checks before a new version

Beside the tests (`ctest`), which need nothing of the game, these play it. They need the player's own copy of the game, and
what they write is made from it: keep it out of the repository.

1. **The story by its steps:** `rage_play GAMEDIR new --stop --seed N --save FILE loop story` for the seeds 1, 2, 3, 1893 and
   1896. Nothing may fail. The falls (`Died player1` with `--log`) are counted and compared with the version before.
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
6. **No step that takes too long:** the whole game as in 3 with `OPTIONS="--person --damage 0.6 --files --most-links 300000"`. No
   line may hold `HITCH`. It counts the links of the paths that one step looks at for the arrow, not the time, and so it does
   not matter what else the machine does. Up to 280000 have been seen in the large half of the Dead City; the fault that made
   the game stutter before a shut gate took 455000. That one also shows by standing still there for 20 seconds with
   `--most-links 200000`: `place -10424 -2504 2908 0 wait 20`. What else makes a step long it does not see.
