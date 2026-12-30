# rage-ios

An engine written from nothing in C++17 that plays the story of RAGE (2011) from your own copy of the game, on iPhone and iPad. Nothing of the game
is in here, and nothing works without a copy.

- How it is built, where to begin reading, and how to build and test it on Linux: [docs/architecture.md](docs/architecture.md)
- The app, and how to build it on a Mac: [apple/README.md](apple/README.md)
- Which files of the game are needed, and how they get onto a device: [docs/own-copy.md](docs/own-copy.md)
- The two films: [docs/films.md](docs/films.md). Flashing light: [docs/flashing.md](docs/flashing.md). Textures: [docs/textures.md](docs/textures.md)
- The checks before a new version, for whoever has a copy: [docs/checks.md](docs/checks.md). All texts of ours: [docs/texts.md](docs/texts.md)

## The pictures of menus and maps without the big page file

The card table, the maps and the menus take their pictures from `virtualtextures/_vmtr.pages`, which is large. On a device
without the room for it, a file of about a hundredth of its size does as well. `rage_pages` makes it from your own copy of
the game:

    cmake -B build && cmake --build build --target rage_pages
    build/engine/formats/rage_pages ROOT _vmtr_small.pages

`ROOT` is the folder that holds `base/`. Copy the result to `virtualtextures/_vmtr_small.pages` in the game's folder on
the device (Files app: On My iPhone > Serenity Now, which is the app, > `Rage`). It is
read only when `_vmtr.pages` is not there; whoever has that needs nothing else. Without either, the screens work but show no
pictures. Do not pass the file on: it holds the game's own pictures.
