# The iOS app

Build on a Mac with Xcode and CMake 3.22 or newer:

    cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
    open build-ios/rage_ios.xcodeproj

Set your team on the `RageApp` target to run it on a device. CI (`.github/workflows/ios.yml`)
produces an unsigned `.ipa` to sign yourself.

The app looks for a folder named `Rage` in its Documents (Files app: On My iPhone > Rage).
Uncompressed zips named `rage-*.zip` next to it are unpacked into it at launch and then deleted.
Level readers plug in through `engine/scene/level_provider.h`.

Controls: drag on the left half to move, on the right half to look. The buttons switch between
walking and flying, jump or go up and down, and open the level list. Game controller: left stick
moves, right stick looks, A jumps (or rises), B descends, Y switches walking and flying, right
trigger runs, Menu opens the level list.

"New game" plays the story from its first settlement on: people to talk to, jobs, driving, and ways from level to
level. The game saves by itself, whenever something worth keeping has happened and it is quiet, and when the app
goes to the background, into `Rage saved game.dat` next to the game folder. "Continue" goes on from there, and the
round arrow at the top goes back to it. A saved game that this version cannot read is never overwritten: it stays as
`Rage saved game (old).dat`. If a file is missing the app names it. "Choose a level" still opens any level
directly, without the story: a level with a mission of its own is played (one so far), the others are for looking
around. That does not touch the saved game.

While playing, the right thumb has buttons to fire (drag on it to look at the same time), aim, reload, jump, crouch
and strike and, when they do something, to use, bandage, throw, and change the weapon, the ammunition and what is
thrown. Holding the button for the next weapon shows all of them with their ammunition, to tap the one wanted. A
rifle with a scope has another button while aiming that looks closer. The stick pushed all the way forward sprints. Aiming and crouching stay on until the next press. The bag at
the top lists what is carried and the jobs under way; tap something to take it in hand. In a vehicle the stick points
where to go, with buttons for boost, handbrake and getting out, and one that puts it back on its wheels when it is
stuck. The offer of a job has buttons to accept and decline. The arrow at the top points to the objective.

| Game controller | On foot | In a vehicle |
| --- | --- | --- |
| left stick, right stick | move (press: sprint), look (press: strike) | steer, look |
| right trigger, left trigger | fire, aim | accelerate, brake and reverse |
| A, B, X, Y | jump, crouch, reload, use | boost, handbrake, handbrake, get out |
| right shoulder, left shoulder | next weapon, throw | |
| D-pad up, down | bandage, previous weapon | back on the wheels (up) |
| D-pad left, right | next ammunition (closer, while looking through a scope), next throwable | |
| Options, Menu | inventory, level list; the same button or B closes them | |

A accepts a job that is offered, B declines it.

## When something goes wrong

The app keeps a small text file, `Rage log.txt`, next to the game folder (Files app: On My iPhone > Rage). The
info button at the top shares it and shows how the app ended last time: closed, crashed, stuck, or most likely
ended by iOS for its memory. The file has the device model, the iOS version, level names, load phases, memory,
frame times, positions in the level, warnings and crash addresses. It has nothing personal, and the app has no
network code. To turn crash addresses (`app + 0x...`) into function names, use the same build:
`atos -o Rage.app/Rage -arch arm64 -l 0x100000000 0x1000ABCDE`, with the address
added to 0x100000000.

The same button switches a display of frame times, memory, draws and texture pages on and off. The picture gets
coarser by itself while the GPU takes longer than a frame, and texture pages make room when memory runs low.

Launch arguments used by CI (`scripts/simulator_check.sh`):

| Argument | Effect |
| --- | --- |
| `-RageAutoStart YES` | skip the folder panel |
| `-RagePose x,y,z,yaw,pitch` | start flying at an eye position, degrees |
| `-RageWalk SECONDS` | hold the stick forward |
| `-RageCapture YES` | write one 640x360 frame to `Documents/capture.png` |
| `-RageStatus YES` | keep `Documents/status.json` up to date |
| `-RageEffects YES` | smoke, blood, fire and a pond in the test level |
| `-RageTestCrash signal` or `exception` | crash after three seconds |
| `-RageHudPreview YES` | show the controls of a mission over the test level |
| `-RageHudScene drive`, `talk` or `offer` | with it, what that shows in a vehicle, in a conversation, or for a job |
