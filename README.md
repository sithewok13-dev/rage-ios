# rage-ios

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
