#!/usr/bin/env python3
"""What a person would notice about the sound of a game that was played by the bot.

    heard.py FILE...            outputs of `rage_play ... --heard FILE`
    heard.py --all FILE...      every line of each list, not only the first 25
    heard.py --against OLD NEW  only the sums of both, side by side

The lists, what is noticed most first:
  1 words that never sound, are cut off, or that two say at once near the player
  2 words that all else is louder than
  3 loops
  4 what our data lacks, we refuse, or had no room for
  5 what is too loud all together
  6 subtitles that are shorter or longer than the voice
Without arguments: tests itself. The lists have words of the game in them: they are for nobody else."""
import collections
import re
import sys

LIFE = "level asked began ended name group flags owner channel end length done heard crowded away loudest distance words clear beside power under others sample lost".split()
NUMBERS = {"asked", "began", "ended", "length", "done", "heard", "crowded", "away", "loudest", "distance", "words", "clear", "beside", "power", "lost"}
Life = collections.namedtuple("Life", LIFE)
Shown = collections.namedtuple("Shown", "level start end speaker text sample")

CUT = 0.3        # seconds with words in them that may be missing at the end of a line
CLEAR = 0.6      # this much of the words has to be above all else
SHORT, LONG = 0.6, 2.5  # seconds that a subtitle may be gone before, or stay after, the voice


def read(lines):
    lives, shown, sums, left = [], [], [], []
    for line in lines:
        kind, *rest = line.rstrip("\n").split("\t")
        if kind == "LIFE" and len(rest) == len(LIFE):
            lives.append(Life(*(float(v) if k in NUMBERS else v for k, v in zip(LIFE, rest))))
        elif kind == "SHOWN" and len(rest) == 6:
            shown.append(Shown(rest[0], float(rest[1]), float(rest[2]), *rest[3:]))
        elif kind == "LOOP" and len(rest) == 5:
            left.append(rest)
        elif kind == "SUM" and len(rest) == 5:
            sums.append((rest[0], *map(float, rest[1:])))
    return lives, shown, sums, left


def is_line(l):
    """Words for the player, not what enemies shout."""
    return l.group == "voice" and "S" not in l.flags


def next_line(l, lives_of):
    """Who took the word from it: the line of the same person that began in that moment."""
    for o in lives_of.get(l.owner, []):
        if o is not l and abs(o.asked - l.ended) < 0.04 and o.name != l.name:
            return o.name
    return ""


def study(lives, shown, sums, left):
    out = collections.OrderedDict((k, []) for k in ("never", "cut", "at once", "drowned", "loops", "lacking", "refused", "crowded out", "too loud", "subtitles"))
    lines = [l for l in lives if is_line(l)]
    of = collections.defaultdict(list)
    for l in lines:
        of[l.owner].append(l)
    for l in lives:
        spoken = is_line(l) or "/vo/" in l.name or l.name.startswith("vo/")
        if l.end in ("no such sound", "no recordings", "cannot be read"):
            out["lacking"].append((2 if spoken else 1, l.name, f"{l.end}, asked for by {l.owner}", l))
        elif l.end == "too many sounds":
            out["refused"].append((1, l.name, l.end, l))
        elif not is_line(l) and l.group != "ambient" and l.crowded > 0.1 and l.heard == 0:
            out["crowded out"].append((1, l.name, "others were louder", l))
        elif is_line(l) and l.heard == 0:
            # Out of reach is nothing to be noticed. Only what began within it was meant to be heard.
            if l.end not in ("too far", "pressed", "walked away") and l.away < 0.5 * max(l.ended - l.asked, 0.1):
                out["never"].append((l.length or 1, l.name, f"{l.end}, crowded {l.crowded:.1f} s, too quiet {l.away:.1f} s", l))
        elif is_line(l):
            if l.end not in ("over", "pressed", "walked away") and l.lost > CUT:
                after = next_line(l, of)
                out["cut"].append((l.lost, l.name, f"{l.end}{' ' + after if after else ''}: {l.done:.1f} of {l.length:.1f} s, {l.lost:.1f} s of words lost", l))
            if l.beside > 0.5:
                out["at once"].append((l.beside, l.name, f"{l.beside:.1f} s with {l.others}", l))
            if l.words > 0.5 and l.clear < CLEAR * l.words:
                out["drowned"].append((l.words - l.clear, l.name, f"{l.clear / l.words:.0%} of {l.words:.1f} s of words are over the rest, {l.power:.0f} dB, under {l.under}", l))
    # Loops that somebody asks for again and again, which begin anew each time.
    again = collections.Counter((l.level, l.owner, l.name) for l in lives if "L" in l.flags and l.end in ("again", "channel") and l.heard < 0.5 and l.heard > 0)
    for (level, owner, name), n in again.items():
        if n > 5:
            out["loops"].append((n, name, f"begun anew {n} times by {owner} in {level}", None))
    for level, when, name, owner, state in left:
        out["loops"].append((4, name, f"goes on though {owner} is {state} in {level}", None))
    for level, seconds, pressed3, pressed6, most in sums:
        if pressed3 > 0:
            out["too loud"].append((pressed3, level, f"{pressed3:.1f} s of {seconds:.0f} pressed down by more than 3 dB, {pressed6:.1f} by more than 6; {most:.1f} dB at most", None))
    # What is shown while a voice speaks: all that begins with it or follows until it is over.
    starts = sorted(shown, key=lambda s: s.start)
    for l in lines:
        if l.began < 0 or l.words < 0.5 or l.end == "all stopped":
            continue
        names = {l.sample, f"sound/{l.name}.wav", "-"}  # those of a film belong to nobody
        mine = lambda s: s.sample in names
        own = [s for s in starts if l.asked - 0.2 <= s.start < l.began + max(l.heard, 0.1) and s.end > l.asked and mine(s)]
        if not own:
            out["subtitles"].append((l.words, l.name, "none", l))
            continue
        over = l.began + l.heard
        covered = sum(min(s.end, over) - max(s.start, l.began) for s in own if min(s.end, over) > max(s.start, l.began))
        last = max(s.end for s in own)
        for s in starts:
            if s.sample in names - {"-"} and s.start < last + 0.1 and s.start >= own[-1].start:
                last = max(last, s.end)
        if l.heard - covered > SHORT:
            out["subtitles"].append((l.heard - covered, l.name, f"{l.heard - covered:.1f} s of {l.heard:.1f} without", l))
        elif last - over > LONG:
            out["subtitles"].append((last - over, l.name, f"{last - over:.1f} s after the end of {l.heard:.1f}", l))
    for k in out:
        out[k].sort(key=lambda x: -x[0])
    return out


def merged(found):
    """The same of the same sound only once: how often, and the worst."""
    by = collections.OrderedDict()
    for weight, name, what, life in found:
        key = name, re.sub(r"[\d.:%]+.*", "", what)
        if key not in by:
            by[key] = [0, weight, name, what, life]
        by[key][0] += 1
    return sorted(by.values(), key=lambda b: -b[0] * b[1])


def counts(lives, found):
    lines = [l for l in lives if is_line(l)]
    heard = [l for l in lines if l.heard > 0]
    words, clear = sum(l.words for l in heard), sum(l.clear for l in heard)
    return [("sounds", len(lives)), ("lines", len(lines)), ("lines heard", len(heard)), ("words over the rest, %", round(100 * clear / words, 1) if words else 0)] + [(k, len(v)) for k, v in found.items()]


def test():
    row = "LIFE\tlevel\t{asked}\t{began}\t{ended}\t{name}\t{group}\t{flags}\t{owner}\t-\t{end}\t{length}\t{done}\t{heard}\t0\t0\t-10\t0.1\t{words}\t{clear}\t{beside}\t-20\tnoise:1\tother:1\t{name}\t{lost}"
    usual = dict(asked=10, began=10, ended=14, name="line", group="voice", flags="P", owner="man", end="over", length=4, done=4, heard=4, words=3, clear=3, beside=0, lost=0)
    made = [dict(), dict(name="cut", asked=20, began=20, ended=22, end="next line", done=2, heard=2, lost=1.5), dict(name="breath", asked=70, began=70, end="next line", done=3.5, heard=3.5, lost=0.1), dict(name="taker", asked=22, began=22, ended=26), dict(name="mute", began=-1, heard=0, words=0, clear=0, end="stopped"),
            dict(name="skipped", end="pressed", asked=60, began=60, done=0.1, heard=0.1, words=0), dict(name="faint", asked=30, began=30, clear=1), dict(name="far", began=-1, heard=0, end="too far"), dict(name="gone", group="effects", end="no such sound"), dict(name="shout", flags="PS", clear=0),
            dict(name="both", asked=40, began=40, beside=2)]
    text = [row.format(**{**usual, **m}) for m in made] + [f"SHOWN\tlevel\t{a}\t{b}\tMan\tWords\t{n}" for a, b, n in ((10, 14.2, "line"), (20, 22, "cut"), (22, 23, "taker"), (30, 34, "faint"), (40, 47, "both"), (70, 73.5, "breath"))] + ["LOOP\tlevel\t5\thum\tlamp\tgone"] + ["SUM\tlevel\t100\t2\t1\t6"]
    found = study(*read(text))
    names = {k: [f[1] for f in v] for k, v in found.items()}
    assert names == {"never": ["mute"], "cut": ["cut"], "at once": ["both"], "drowned": ["faint"], "loops": ["hum"], "lacking": ["gone"], "refused": [], "crowded out": [], "too loud": ["level"], "subtitles": ["taker", "both"]}, names
    assert "taker" in found["cut"][0][2], found["cut"]
    print("heard.py: fine")


def main():
    args = sys.argv[1:]
    if not args:
        return test()
    if args[0] == "--against":
        a, b = (counts(r[0], study(*r)) for r in (read(open(p, errors="replace")) for p in args[1:3]))
        for (k, x), (_, y) in zip(a, b):
            print(f"{k:28}{x:>10}{y:>10}")
        return
    most = 25
    if args[0] == "--all":
        most, args = 10**9, args[1:]
    lives, shown, sums, left = [], [], [], []
    for i, p in enumerate(args):
        l, s, u, o = read(open(p, errors="replace"))
        apart = 1e7 * i  # the clocks of several games
        lives += [x._replace(asked=x.asked + apart, began=x.began + apart if x.began >= 0 else -1, ended=x.ended + apart) for x in l]
        shown += [x._replace(start=x.start + apart, end=x.end + apart) for x in s]
        sums += u
        left += o
    found = study(lives, shown, sums, left)
    for k, n in counts(lives, found):
        print(f"{k:28}{n:>10}")
    for k, v in found.items():
        all_ = merged(v)
        print(f"\n== {k}: {len(v)}, {len(all_)} different")
        for n, _, name, what, life in all_[:most]:
            print(f"  {n}x {name}: {what}" + (f"  [{life.level.split('/')[-1]} {life.asked:.0f}, {life.owner}]" if life else ""))


if __name__ == "__main__":
    main()
