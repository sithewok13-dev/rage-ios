#!/usr/bin/env python3
"""Whether every system symbol that the app names is there on the oldest iOS it runs on; a missing one is an empty button.
Only on a Mac, which has the list. usage: check_symbols.py 15.0 FOLDER..."""
import os
import plistlib
import re
import sys

LIST = "/System/Library/CoreServices/CoreGlyphs.bundle/Contents/Resources/name_availability.plist"


def number(version):
    return tuple(int(x) for x in version.split("."))


def main():
    oldest = number(sys.argv[1])
    with open(LIST, "rb") as f:
        known = plistlib.load(f)
    since = {name: known["year_to_release"][str(year)]["iOS"] for name, year in known["symbols"].items()}
    found, late = set(), []
    for top in sys.argv[2:]:
        for folder, _, files in os.walk(top):
            for file in files:
                if not file.endswith((".mm", ".cpp", ".h")):
                    continue
                with open(os.path.join(folder, file), encoding="utf-8") as f:
                    for name in re.findall(r'"([a-z0-9]+(?:\.[a-z0-9]+)*)"', f.read()):
                        if name not in since:
                            continue
                        found.add(name)
                        # A single word may be about something else.
                        if "." in name and number(since[name]) > oldest:
                            late.append(f"{file}: {name} is only there since iOS {since[name]}")
    print(f"{len(found)} names of symbols: " + ", ".join(f"{n} ({since[n]})" for n in sorted(found)))
    if len(found) < 20:
        sys.exit("There should be more of them.")
    if late:
        sys.exit("\n".join(late))


if __name__ == "__main__":
    main()
