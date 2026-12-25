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

Levels with a mission are played instead of explored (`engine/game/play`, one level so far). There the
right thumb has buttons to fire (drag on it to look at the same time), aim, reload, jump, crouch and, when
they do something, use and bandage; the stick pushed all the way forward sprints. Aiming and crouching stay
on until the next press. The round arrow at the top starts over. Game controller: right trigger fires, left
trigger aims, A jumps, B crouches, X reloads, Y uses, D-pad up bandages, pressing the left stick sprints.

Launch arguments used by CI (`scripts/simulator_check.sh`):

| Argument | Effect |
| --- | --- |
| `-RageAutoStart YES` | skip the folder panel |
| `-RagePose x,y,z,yaw,pitch` | start flying at an eye position, degrees |
| `-RageWalk SECONDS` | hold the stick forward |
| `-RageCapture YES` | write one 640x360 frame to `Documents/capture.png` |
| `-RageStatus YES` | keep `Documents/status.json` up to date |
| `-RageHudPreview YES` | show the controls of a mission over the test level |
