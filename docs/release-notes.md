**An unofficial iOS port of RAGE (2011)**

![A buggy on a dirt road in the wasteland, with the ruined city ahead](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/2-wasteland.jpg)

Pictures from the engine running on a computer, so without the touch buttons. The game and its art are id Software's.

I make these ports for my own phone. I want to play these games on the go when time permits, and adult life doesn't leave me the time for a gaming rig or a console.

It also doesn't leave me the time to sit and compare the port with the original, so **I'm depending on you** to tell me what doesn't work, what feels off, and what you remember being different. Think of this as more of an alpha than a beta. You'll run into bugs.

### What's new since the first alpha
- **Smoother movement:** the feet of enemies and townspeople no longer slide, and they stand properly on stairs.
- **Fewer stutters** in the big levels.
- **Sharper ground** on phones with little memory.
- **Vehicle fights:** rockets hit vehicles as hard as the game's own numbers say, and Viper missiles follow cars.
- **Weapons:** the monocular works as a scope, and you can pick up more of your steel bolts again.
- **Power plant:** white sheets no longer hide the big hall of the boss fight.
- **Story scenes:** people and cars have shadows and no longer seem to float.
- **Aiming:** the scope goes away as soon as you stop aiming.
- **Doors:** you no longer climb up a shut door when you push against it.

### How it was made
This isn't a recomp, a decomp or an emulator. It's a new engine, written from scratch with Claude, Anthropic's AI. It reads the files from your own copy of RAGE and plays them on your phone.

The files hold the levels, missions, voices and weapons. How a car handles or how an enemy thinks was inside the original program, so we had to work that out ourselves, and sometimes guess. That's where things are most likely to feel off.

A test program plays through the game over and over to catch crashes and dead ends. It can't tell whether something is fun, looks right or feels like RAGE. You can.

### What works
- **The story,** from the first drive to the credits, on every difficulty. Test robots have finished it many times. You may be the first person who does.
- **Side content:** side jobs, job boards, sewers, races, the garage, shops, the workbench, Mutant Bash TV, and the card, dice, knife and banjo games. Test robots have done every side job that has an end, in one save, and still reached the credits, three times.
- **All 44 single-player achievements.** A test robot got every one in a single save on Nightmare, and landed all 18 jumps, just by walking, driving and shooting. It reloaded earlier saves along the way.
- **Touch or controller,** automatic saving in three slots, and a "Stuck?" button that takes you back if you can't get any further.
- **Your save is hard to lose.** A test robot closed and reopened the game 1,312 times between the first hour and the credits, and it never got stuck.

### What doesn't, or is different
- **No multiplayer.** Only the single-player story.
- **The Scorchers add-on** hasn't been tried.
- **Tested on one real iPhone,** and otherwise only in simulators. No real iPad, and no real controller yet. If yours gets hot or slow, lower the effects in Settings.
- **The two movies** at the start and the end only play if you convert them on a computer first.
- **Some rules are our best guess,** like how fast your health comes back or how the cars handle.

### Your feedback matters
Please open an **issue** here on GitHub. In the app, **Help > Copy a report** collects the technical details, and nothing about who you are.

"The buggy feels too floaty" is just as useful as a crash report. If you can, tell me:
- Where you were and what you were doing
- What happened, and what you expected
- A screenshot or video, if you have one

### Screenshots

![The square of Wellspring](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/1-wellspring.jpg)

![Three mutants attacking in Dead City](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/3-dead-city-mutants.jpg)

![A giant mutant between the ruins of Dead City](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/4-dead-city-giant.jpg)

![Mutants in the arena of Mutant Bash TV](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/5-mutant-bash-tv.jpg)

![Two buggies crashing into each other on a highway](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/6-car-fight.jpg)

![Three buggies in a race](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/7-race.jpg)

![The entrance to Subway Town](https://raw.githubusercontent.com/sithewok13-dev/serenity-now/main/docs/screenshots/8-subway-town.jpg)

### What you need
- **Your own copy of RAGE** for Windows, for example from Steam (not RAGE 2). **No game files are included.**
- **An iPhone or iPad with iOS 15 or later** and about 15 GB free. If you copy the game over as zips, you need more for a while. Tested from iOS 16.4 on
- **A way to sign the app.** The file below isn't signed. I use Feather.

### How to start
1. Download the `.ipa` below, sign it and install it.
2. Open Serenity Now. **Getting started** walks you through copying the game to your phone. You only need three of its folders: `base`, `virtualtextures` and `dlc`.
3. Play. Headphones help.

### Updating
Install the new version **over** the old one, signed the same way. Don't delete the old app first: your saves and game files are inside it.

### License
The code is free software under the GPL, version 3. That covers this code, not the game.

### Credit
RAGE was made by id Software, and all credit for the game goes to them. This port is a thank-you to the people who made it. It isn't affiliated with or endorsed by id Software, Bethesda or Microsoft.

**Hail Carmack.** 🤘
