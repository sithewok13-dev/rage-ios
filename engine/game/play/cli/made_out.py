#!/usr/bin/env python3
"""What got harder to see from one build to another.

    made_out.py BEFORE.txt AFTER.txt    outputs of `rage_play ... madeout NAME PLACES.txt [foes]`, any number of levels in each

Lists what lost more than a quarter of its brightness, or of how it stands out from what is around it. Ends with 1 if
there is any. Without arguments: tests itself."""
import re
import sys

LINE = re.compile(r"MADE OUT (\S+) (\S+) (\d+) (\S+) (\S+) pixels (\d+) own ([\d.]+) around ([\d.]+) against ([\d.]+) stands ([\d.]+)")
LEAST = 0.75
FAINT = 4  # of 255; below that a share of it says nothing


def read(lines):
    found = {}
    for m in filter(None, map(LINE.match, lines)):
        found[m[1], m[2], m[3]] = (m[4], m[5], int(m[6]), *map(float, m.groups()[6:]))
    return found


def compare(before, after):
    """(how many could be compared, how many are clearer now, [(key, why, before, after)])"""
    compared, clearer, worse = 0, 0, []
    for key in sorted(before.keys() & after.keys()):
        b, a = before[key], after[key]
        # It moved, or something else is in front of it.
        if min(a[2], b[2]) < 20 or abs(a[2] - b[2]) > 0.35 * max(a[2], b[2]):
            continue
        compared += 1
        darker = b[3] > FAINT and a[3] < b[3] * LEAST
        # By both measures: one alone also changes with what is behind it.
        harder = b[5] > FAINT and a[5] < b[5] * LEAST and a[6] < b[6] * 0.9
        clearer += a[5] > b[5] / LEAST
        if darker or harder:
            worse.append((key, " ".join(["darker"] * darker + ["harder to see"] * harder), b, a))
    return compared, clearer, worse


def test():
    line = "MADE OUT level {} 0 class item pixels {} own {} around 20 against {} stands {} at 0 0 0"
    before = read(line.format(*x) for x in [("same", 90, 40, 20, 20), ("dark", 90, 40, 20, 20), ("lost", 90, 40, 20, 20), ("moved", 90, 40, 20, 20), ("black", 90, 2, 3, 3)])
    after = read(line.format(*x) for x in [("same", 90, 38, 19, 21), ("dark", 90, 25, 16, 16), ("lost", 90, 35, 9, 9), ("moved", 30, 1, 1, 1), ("black", 90, 1, 1, 1)])
    compared, clearer, worse = compare(before, after)
    assert (compared, clearer) == (4, 0), (compared, clearer)
    assert [(w[0][1], w[1]) for w in worse] == [("dark", "darker"), ("lost", "harder to see")], worse
    print("made_out.py: fine")


def main():
    if len(sys.argv) != 3:
        return test()
    before, after = (read(open(p, errors="replace")) for p in sys.argv[1:])
    compared, clearer, worse = compare(before, after)
    for (level, name, number), why, b, a in worse:
        print(f"{level} {name} {number} ({b[0]}, {b[1]}): {why}. Own {b[3]:.0f} -> {a[3]:.0f}, around {b[4]:.0f} -> {a[4]:.0f}, against it {b[5]:.0f} -> {a[5]:.0f}, stands out {b[6]:.0f} -> {a[6]:.0f}")
    print(f"{len(before)} before, {len(after)} after, {compared} compared: {len(worse)} harder to see, {clearer} clearer")
    sys.exit(bool(worse))


if __name__ == "__main__":
    main()
