# The iOS app

Build on a Mac with Xcode and CMake 3.22 or newer:

    cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
    open build-ios/rage_ios.xcodeproj

Set your team on the `RageApp` target to run it on a device. CI (`.github/workflows/ios.yml`)
produces an unsigned `.ipa` to sign yourself.

The app looks for a folder named `Rage` in its Documents (Files app: On My iPhone > Rage).
Level readers plug in through `engine/scene/level_provider.h`.

Controls: drag on the left half to move, on the right half to look. The buttons switch between
walking and flying, jump or go up and down, and open the level list. Game controller: left stick
moves, right stick looks, A jumps (or rises), B descends, Y switches walking and flying, right
trigger runs, Menu opens the level list.

Launch arguments used by CI (`scripts/simulator_check.sh`):

| Argument | Effect |
| --- | --- |
| `-RageAutoStart YES` | skip the folder panel |
| `-RagePose x,y,z,yaw,pitch` | start flying at an eye position, degrees |
| `-RageWalk SECONDS` | hold the stick forward |
| `-RageCapture YES` | write one 640x360 frame to `Documents/capture.png` |
| `-RageStatus YES` | keep `Documents/status.json` up to date |
| `-RageExpandBC YES` | expand block-compressed textures, as on GPUs without BC support |
