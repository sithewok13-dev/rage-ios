# Flashing light

Light that flashes over a large part of the picture can trigger seizures in people with photosensitive epilepsy. The
game counts and limits it.

**What counts.** A flash is a swing up and down of at least a tenth of full brightness, the darker side below 80 %, over
at least a quarter of a field ten degrees wide. More than three in a second are too many. This is the general flash
threshold of WCAG 2.3.1; strong red is counted by itself. The size of the field is for a phone held 30 cm away, which is
an assumption. Swings of half that size are counted as well ("faint ones"), because a dark place can flicker unpleasantly
without reaching the threshold.

**How to count.** `rage_play GAMEDIR LEVEL --flashes [--calm] [--log] COMMAND...` looks at 30 pictures a second and prints
the seconds with many flashes and the most there were. What only turning around does is left out. A second
number, "of light alone", leaves out who and what moves by itself as well: somebody pale who fights quite close before a dark
wall is counted as a flash, though no light flashes. `--calm` is the switch
"Reduce flashing". It is a measurement by a rule in the software preview, not on a phone, and no medical guarantee.

**What was counted.** Every level, about two minutes of each: walking, fighting where a story step starts there,
and firing where one may. Of light alone there were never more than two flashes in a second, and with any of the player's guns
held down or tapped in a dark room two at most. With what moves there were up to seven for a few seconds in six levels: attackers who
swing their arms right before the eye. Nothing of that is light, and it is left as it is.

**What is limited for everybody**

- flickering lamps stay closer to their mean, in `engine/render/look.h`
- muzzle flashes of automatic guns are less than half as large as those of single shots (in a dark place a third more is too much
  already), in `Game::drawOwnFlash`
- streaks of light where a shot hits are no longer than 1.8 metres, `kLongestAtHit` in `engine/game/play/game_effects.cpp`. Those
  of the pulse cannon were ten metres long and made up to four flashes in a second, more or fewer by chance: count with several seeds
- films on screens fade very shortly instead of cutting, `calmFilm()` in `engine/formats/screen_video.h`
- large flames burn more slowly near by, and one sees through them quite close, in `engine/game/play/level_effects.cpp`
- which fires are left out when there are too many changes slowly, in the same file
- lightning is no wider close by than some metres away, in `engine/game/play/level_part.cpp`

**With "Reduce flashing"** muzzle flashes are smaller and fainter still, light from shots and blasts comes up slowly
(`CalmGlow`), lamps and flames are calmer, and lightning keeps its way for longer. "Automatic" follows Reduce
Motion and Dim Flashing Lights of the system.

Whoever adds light, fire, a film or a full-screen effect should count it.
