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
