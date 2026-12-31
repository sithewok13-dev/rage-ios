# The iOS app

Build on a Mac with Xcode and CMake 3.22 or newer:

    cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
    open build-ios/rage_ios.xcodeproj

Set your team on the `RageApp` target to run it on a device, and, if Xcode says that the identifier is taken, another bundle
identifier. It is built and tested with Xcode 16.4. A newer one may build an app that behaves differently, as with the iOS 27
SDK its window can be resized, which is not tried.

## Without a Mac

The `.ipa` is under "Releases" on the page of this repository. It is not signed. iOS starts nothing that is not signed, so it has to
be signed with an Apple account or a certificate of your own, by a signing app on the device, such as Feather, or a program on a
computer. (Every run of CI, `.github/workflows/ios.yml`, makes one too: `Rage-unsigned-ipa` among its artifacts, for people who are
signed in to GitHub.)

- With a free Apple account a signature lasts for seven days. After that the app does not open until it is signed again; the
  game and the saves stay.
- Always sign it with the same identifier and the same account or certificate, and install a new version over the old one. With another
  identifier it becomes a second app, with an empty folder of its own.
- Do not delete the app to update it: that deletes the game's files and the saved games too.
- It needs no special rights (entitlements).
- If iOS says "Untrusted Developer" when you open it: in the Settings app, General, then VPN & Device Management, tap the name of the
  account or certificate under the app, and trust it. That needs the internet once.
- If iOS asks for Developer Mode: in the Settings app, Privacy & Security, then Developer Mode under Security. The device restarts, and
  asks once more. Apple says that the switch is there only once the device was paired with a Mac. We have not tried how a device without one gets it.

## Where the game goes

The app looks for a folder named `Rage` in its Documents (Files app: On My iPhone > Serenity Now).
The app is called Serenity Now, which stands only in `engine/game/app/app_name.h`; RAGE is always the game. Files, folders and
the target keep the name Rage, so that a new version finds what an older one left.
Zips of the game next to it are unpacked into it at launch. They stay: the app asks whether to delete them, and does it only after reading every file that came from them once more.
The app has to stay open for that and needs as much free room as is in the largest zip. If it is ended
in between it goes on where it was, and a zip goes only when all of it is there with the right checksums.
Level readers plug in through `engine/scene/level_provider.h`.

The controls of the game are below. In a level that is only looked at, such as the built-in test level: drag on the left half to
move, on the right half to look. The buttons switch between walking and flying, jump or go up and down, and pause. Game controller:
left stick moves, right stick looks, A jumps (or rises), B descends, Y switches walking and flying, right trigger runs, Menu pauses.

The pause button opens the menu: go on, save, start or change games, the jobs, a map of the wasteland (drag, pinch, tap
twice), what is carried, the achievements, and the settings: look speed for touch, controller and aiming, invert, aim assist, left-handed
layout, size of the buttons, vibration, hints, volume of music, effects and voices, subtitles, frames per second (120 where the
display can), resolution, how much is seen and heard of being hurt, and difficulty. "Reset all settings" puts them back to how they were at first. All of it, and the panels with instructions, can be used with a controller:
D-pad or left stick to move and to change a setting, A to choose, B to go back, the shoulder buttons for the next page,
the right stick to scroll or move the map, Menu to go on playing. What is in the menu and how one moves through it is in
`engine/game/app`, with tests; `MenuView.mm` only shows it.

"New game" plays the story from the opening on, or from the first settlement with "Play the opening" off: people to talk to, jobs, driving, and ways from level to
level. The game saves by itself, whenever something worth keeping has happened and it is quiet, and when the app
goes to the background. There is room for three games: `Rage saved game.dat`, which is slot 1 and where earlier versions
saved, `Rage saved game 2.dat` and `Rage saved game 3.dat`, next to the game folder. "Continue" goes on with the latest
one, and "Go back to the last save" is in the pause menu. A saved game that this version cannot read is never
overwritten: it is kept with `(old)` in its name. If a file is missing the app names it. "Choose a place" still opens any level
directly, without the story: a level with a mission of its own is played (one so far), the others are for looking
around. That does not touch the saved game.

While playing, the right thumb has buttons to fire (drag on it to look at the same time), aim, reload, jump, crouch
and strike and, when they do something, to use, bandage, throw, and change the weapon, the ammunition and what is
thrown. Holding the button for the next weapon shows all of them with their ammunition, to tap the one wanted. A
rifle with a scope has another button while aiming that looks closer. The stick pushed all the way forward sprints. Aiming and crouching stay on until the next press. The bag at
the top lists what is carried and the jobs under way; tap something to take it in hand. In a vehicle the stick points
where to go, with buttons for boost, handbrake and getting out, for its weapons and repairs once it has them, and one that puts it back on its wheels when it is
stuck. The offer of a job has buttons to accept and decline. The arrow at the top points to the objective.

| Game controller | On foot | In a vehicle |
| --- | --- | --- |
| left stick, right stick | move (press: sprint), look (press: strike) | steer, look |
| right trigger, left trigger | fire, aim | accelerate, brake and reverse |
| A, B, X, Y | jump, crouch, reload, use | boost, handbrake, handbrake, get out |
| right shoulder, left shoulder | next weapon (held: choose a weapon, something to throw or a gadget), throw | fire, next weapon |
| D-pad up, down | bandage, previous weapon | back on the wheels, repair |
| D-pad left, right | next ammunition (closer, while looking through a scope), next throwable | use the mine, shield or such that is chosen (or press the right stick), choose another |
| left trigger and D-pad right | the turret, bomb car or such used last | |
| Options, Menu | inventory, pause menu; the same button closes them | |

A accepts a job that is offered, B declines it.

## Trying something beside the game

"Try something" in the menu starts a race, the show or the card game at once, without playing up to it
(`engine/game/play/tryout.h`). Each is a campaign of its own that has no save file and cannot be given one, so the saved games
stay as they are, whatever is played or tapped in it; achievements do not count either. The game under way is saved before,
and stays the one that "Continue" and "Back to my game" lead to, also after the app was closed in between.

## When something goes wrong

The app keeps a small text file, `Rage log.txt`, next to the game folder (Files app: On My iPhone > Serenity Now). The
menu makes a report of it with the version, the device, its heat, the place, the difficulty, what the player did in the last half
minute, and how the app ended last time: closed, crashed, stuck, or most likely ended by iOS for its memory. "Copy a report" under
"Help" puts it on the clipboard, with three questions at its top; "Send a report" makes a file of it with what the player
writes, for them to send wherever they like. After a bad end the first page offers a report too, once for each kind of end. The
last half minute is also kept if iOS ends the app, and goes into the log at the next start. At the top of the menu's page is
the version, as "Help" shows it: the number of commits, the date of the last one, and its name. The file
has the device model, the iOS version, level names, load phases, memory,
frame times, every ten minutes and at the end of a level how it ran (frames per second, the slowest frames, processor and
graphics chip, heat, battery, low power mode, size of the picture; "Send a report" says it in plain words), positions in the level, warnings and crash addresses. It has nothing personal: of the paths of files only the name
of a file is written, and only of the game's and the app's own, so that no name of a folder, drive, computer or zip gets in. The app has no network code. To turn crash addresses (`app + 0x...`) into function names, use the same build:
`atos -o Rage.app/Rage -arch arm64 -l 0x100000000 0x1000ABCDE`, with the address
added to 0x100000000.

The same page switches a display of frame times, memory, draws and texture pages on and off. With the resolution on
"Automatic" the picture gets coarser by itself while the GPU takes longer than a frame, and texture pages make room when memory runs low.

Launch arguments used by CI (`scripts/simulator_check.sh`):

| Argument | Effect |
| --- | --- |
| `-RageAutoStart YES` | skip the folder panel |
| `-RagePose x,y,z,yaw,pitch` | start flying at an eye position, degrees |
| `-RageWalk SECONDS` | hold the stick forward |
| `-RageCapture YES` | write one 640x360 frame to `Documents/capture.png` |
| `-RageStatus YES` | keep `Documents/status.json` up to date |
| `-RageEffects YES` | smoke, blood, fire and a pond in the test level |
| `-RageScreen YES` | in the test level, all that can lie on the finished picture: red edges, marks of hits, blood and water on the lens, blur |
| `-RageBlasts YES`, `-RageAir YES` | in the test level, explosions, or dust and haze in the air |
| `-RageTestDocuments PATH` | this folder takes the place of the app's own in the Files app |
| `-RageTestRoom BYTES` | as if the device had only so much free space; a path instead of a number is a file with the number in it |
| `-RageTestBreak YES` | copying breaks off half way, as if the drive were pulled out |
| `-RageTestWatch YES` | with a test folder, still look by itself for a game that is copied in by hand |
| `-RageTestStuck YES`, `-RageTestNotHere FILE` | show the panel for somebody who is stuck, or the one for a place whose file is missing |
| `-RageTestSound WHAT` | play a test sound, for the checks of what interrupts it |
| `-RageTestFolder PATH` | "Choose the game's folder" takes this one without asking |
| `-RageTestGame PATH` | this is the game's folder on the device |
| `-RageTestLoads 20` | with it, begins so many new games one after the other and notes the memory in use after each |
| `-RageTestVoiceOver YES` | the button for skipping a film stays, as with VoiceOver or Switch Control |
| `-RageEndTold nothing` | a bad end of the last time is told as if it were the first of its kind |
| `-RageTestSlow YES` or `0.03` | copying takes three seconds, or so many, for each file or megabyte |
| `-RageTestDrawing fail`, `late` or `die` | pretend that the first frame drawn in one pass failed, or a later one, or end while it is tried |
| `-RageTestCrash signal` or `exception` | crash after three seconds |
| `-RageSettings "left_handed 100"` | these settings instead of those that are kept; hundredths, see `settings.cpp` |
| `-AppleLocale en_US` | the system's own: this region, so miles instead of kilometers unless `units` says otherwise |
| `-UIPreferredContentSizeCategoryName UICTContentSizeCategoryAccessibilityL` | the system's own: it writes this large, and what is said and hinted while playing follows |
| `-RageHudPreview YES` | show the controls of a mission over the test level |
| `-RageTestFilm PATH` | show this film first |
| `-RageTestFilmReset SECONDS` | so long after the first "Continue" the system's part for sound and films starts again, and the film has to be picked up |
| `-RageTestHappens call,memory` | what can come between while a level is played, one each time that a thumb was on the stick for a second: `call`, `alarm`, `unplugged`, `plugged`, `memory` (a warning), `plenty` (of memory, a minute later and later still), `scarce` (hardly any left), `controller`; see `watchForThumb` |
| `-RageTestRings YES` | somebody is calling as the first level starts: the system refuses the sound once, and the game waits in its menu |
| `-RageTestLoadTakes 6` | every level of a game takes so many seconds longer to load, before it is copied to the GPU |
| `-RageTestInLoad again,memory` | what comes in the middle of the first load of a level of a game: `again` (the same game once more), `slot`, `new`, `try`, `stuck`, `menu`, `controller` (it is unplugged), `memory` (a warning); see `meddle` |
| `-RagePadKind DualSense` | pretend that a controller of this kind is in use: its buttons are named |
| `-RagePadKeys down,accept` | press its keys, one after the other; see `playScript` |
| `-RageHudScene drive`, `hint`, `walk`, `long`, `gun`, `talk`, `offer`, `round` or `rise` | with it, what that shows in a vehicle, with a hint on foot, with one while somebody speaks, with a long message, at a mounted gun, in a conversation, for a job, after a round of a show, or to get up again |
| `-RageLeftHanded YES` | with it, the buttons on the left, whatever the settings say |
