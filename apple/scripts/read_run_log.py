#!/usr/bin/env python3
"""Says from the app's "Rage log.txt" how warm the device got, what the app gave up for that, and what to turn down.

    python3 -I read_run_log.py "Rage log.txt" [--all]
    python3 -I read_run_log.py --self-test

It reads the line of every 30 s ("LEVEL: 58 of 60 fps, worst frame ..."), "Heat: ...", "Effects down/up ...",
"Low power mode: ..." and "How it ran in ..." (GameViewController.mm, engine/render/run_report.cpp). --all prints
every line of 30 s, not only a table of the parts between two changes.

What the app gives up, in this order (engine/render/resolution_scaler.h):
  1. glare, reflections, lights on walls, soft smoke: at heat "serious", or when the GPU needs more than its time
  2. the size of the picture, 100, 85, 72, 60, 50%: only when the GPU needs more than its time, whatever the heat;
     from 72% on fewer sprites as well ("effects 80%", 60, 40)
  3. shadows, most smoke and marks ("down to the least"): after 10 s of 1 that did not help, so 10 s of "serious"
Nothing goes at heat "fair", and a picture size set by hand stays.
"""
import argparse
import os
import re
import sys

NUMBER = r"(-?[\d.]+)"
FRAMES = re.compile(
    rf"^\s*{NUMBER}  (.*?): {NUMBER} of (\d+) fps, worst frame {NUMBER} ms, cpu {NUMBER} to {NUMBER} ms, gpu {NUMBER} to {NUMBER} ms, "
    rf"picture {NUMBER}%( as set)?, effects {NUMBER}%.*?, glare (\w+), reflections (\w+), lights on walls (\w+), heat ([\w ]+?), (.*)$")
EVENT = re.compile(rf"^\s*{NUMBER}  (Heat: .*|Effects (?:up|down).*|Low power mode: .*|How it ran in .*|Room for pages (?:cut|back) .*|Copying the pages took .*|Picture: .*|GPU error: .*)$")
REST = {"draws": r"(\d+) draws, \d+k", "triangles": r"(\d+)k triangles", "sprites": r"(\d+) sprites", "waiting": r"\+ (\d+) waiting",
        "used": r"(\d+) MB used", "free": r"(\d+) free, at", "at": r"free, at (-?\d+ -?\d+ -?\d+)"}


def read(lines):
    """(lines of 30 s, events); the clock starts again with each start of the app: the last start counts."""
    frames, events, last = [], [], 0.0
    for line in lines:
        clock = re.match(rf"^\s*{NUMBER}  ", line)
        if not clock:
            continue
        try:
            now = float(clock[1])
        except ValueError:
            continue
        if now + 5 < last:
            frames, events = [], []
        last = now
        m = FRAMES.match(line)
        if m:
            try:
                f = dict(zip(("time", "level", "fps", "wanted", "worst", "cpu", "cpu_worst", "gpu", "gpu_worst", "picture", "set", "effects"), m.groups()))
                f = {k: v if k == "level" else bool(v) if k == "set" else float(v) for k, v in f.items()}
            except ValueError:
                continue
            if f["wanted"] <= 0:
                continue
            f.update(glare=m[13] == "on", reflections=m[14] == "on", lights=m[15] == "on", heat=m[16])
            for key, what in REST.items():
                r = re.search(what, m[17])
                f[key] = (r[1] if key == "at" else float(r[1])) if r else None
            frames.append(f)
            continue
        m = EVENT.match(line)
        if m:
            events.append((float(m[1]), m[2]))
    return frames, events


def kind(f):
    """What holds this part up. The app's cpu time holds waiting for the GPU too, so the GPU is asked first."""
    budget = 1000 / f["wanted"]
    if f["gpu"] > 0.95 * budget:
        return "gpu"
    if f["fps"] >= 0.95 * f["wanted"]:
        return "keeps up"
    if f["cpu"] > 0.9 * budget:
        return "cpu"
    return "hitches" if f["worst"] > 100 else "neither"


HOT = ("serious", "critical")


def advice(frames, events):
    out = []
    if not frames:
        return ['No line of 30 s in it ("... of 60 fps, worst frame ..."): played for less than that, or not the right file.']
    kinds = [kind(f) for f in frames]
    share = lambda k: kinds.count(k) / len(kinds)
    hot = [f for f in frames if f["heat"] in HOT]
    smallest = min(f["picture"] for f in frames)
    if share("gpu") >= 0.2:
        few = [f for f, k in zip(frames, kinds) if k == "gpu"]
        text = f"The GPU is the limit in {len(few)} of {len(frames)} parts. "
        if any(f["set"] for f in few):
            text += "The picture size is set by hand, so the app may not make it smaller: Automatic, or a smaller one."
        elif smallest > 50:
            text += f"The app made the picture smaller, to {smallest:.0f}% at the least, and has room left; look at how long it took."
        else:
            text += "The picture is already at its smallest (50%): Effects to Low, then 30 frames a second."
        out.append(text)
        sprites = sorted(f["sprites"] or 0 for f in few)[len(few) // 2]
        if sprites > 1500:
            out.append(f"There, {sprites:.0f} sprites in the middle one: smoke and dust are the first to turn down.")
    if share("cpu") >= 0.2:
        few = [f for f, k in zip(frames, kinds) if k == "cpu"]
        worst = max(few, key=lambda f: f["cpu"])
        out.append(f"The processor is the limit in {len(few)} of {len(frames)} parts, worst {worst['cpu']:.1f} ms at {worst['at']} with {worst['draws'] or 0:.0f} draws and "
                   f"{worst['triangles'] or 0:.0f}k triangles. A smaller picture or less effects do not help: 30 frames a second does, and less to do in that place.")
    if hot and all(kind(f) == "keeps up" for f in hot):
        out.append(f"Hot ({hot[0]['heat']} from {hot[0]['time'] / 60:.1f} min) but it keeps up: beyond the effects the app gives up nothing by itself then. "
                   "30 frames a second is what cools it most; after that a smaller picture.")
    jerks = [f for f in frames if f["worst"] > 100]
    if jerks:
        waits = sum(1 for f in jerks if (f["waiting"] or 0) > 0)
        out.append(f"A frame of over 100 ms in {len(jerks)} parts (longest {max(f['worst'] for f in jerks):.0f} ms), {waits} of them with pages waiting: that is loading or saving, not heat.")
    low = [f for f in frames if f["free"] and f["free"] < 300]
    if low:
        out.append(f"Little memory left: {min(f['free'] for f in low):.0f} MB at the least.")
    if any(what == "Low power mode: on" for _, what in events):
        out.append("Low power mode was on: the device itself runs slower then.")
    early = [w for _, w in events if w.startswith("Effects down") and "heat normal" in w]
    if early and share("gpu") < 0.2:
        out.append(f"The effects went down {len(early)} times while cool: single slow frames, as after loading, and not heat. They come back after a minute.")
    return out or ["Nothing to turn down: it kept up and did not get hot."]


def table(frames):
    """One line for each stretch with the same heat, picture and effects."""
    parts = []
    for f in frames:
        same = (f["level"], f["heat"], f["picture"], f["effects"], f["glare"], f["reflections"], f["lights"])
        if parts and parts[-1][0] == same:
            parts[-1][1].append(f)
        else:
            parts.append((same, [f]))
    yield "   from min  parts     fps   gpu ms   cpu ms  picture  effects  extras  heat      limit     level"
    for _, few in parts:
        mean = lambda key: sum(f[key] for f in few) / len(few)
        kinds = [kind(f) for f in few]
        f = few[0]
        extras = "".join(c if f[k] else "-" for c, k in (("g", "glare"), ("r", "reflections"), ("l", "lights")))
        yield (f"{f['time'] / 60:11.1f} {len(few):6d} {mean('fps'):7.1f} {mean('gpu'):8.1f} {mean('cpu'):8.1f} {f['picture']:7.0f}% {f['effects']:7.0f}%  {extras:6}  "
               f"{f['heat']:8}  {max(set(kinds), key=kinds.count):8}  {f['level']}")


def report(lines, every=False):
    frames, events = read(lines)
    yield "What changed:"
    for time, what in events:
        yield f"  {time / 60:6.1f} min  {what}"
    if not events:
        yield "  nothing"
    yield ""
    yield from table(frames) if not every else (f"{f['time']:8.1f} {kind(f):8} {f}" for f in frames)
    yield ""
    yield "What to turn down:"
    for text in advice(frames, events):
        yield "  - " + text


def example(time, fps=60, wanted=60, worst=20, cpu=6, gpu=9, picture=100, chosen="", effects=100, extras="on", heat="normal", sprites=100, waiting=0, free=900):
    return (f"{time:8.2f}  Test level: {fps} of {wanted} fps, worst frame {worst} ms, cpu {cpu:.1f} to 9 ms, gpu {gpu:.1f} to 12 ms, picture {picture}%{chosen}, effects {effects}%, "
            f"glare {extras}, reflections {extras}, lights on walls {extras}, heat {heat}, walls on 0.5 to 1.0 ms in 1800 of 1800 pictures, 40 draws left out, 200 draws, 300k triangles, "
            f"{sprites} sprites, pages 900 + {waiting} waiting, 0 of them in view, in 256 MB, 1.0 pixels for each texel or better, 1200 MB used, {free} free, at 10 -20 30")


def self_test():
    def said(lines):
        return " ".join(advice(*read(lines)))

    calm = [example(30 * i) for i in range(1, 5)]
    assert len(read(calm)[0]) == 4 and read(calm)[0][0]["at"] == "10 -20 30"
    assert said(calm).startswith("Nothing")
    hot = calm + [" 130.00  Heat: serious"] + [example(150 + 30 * i, extras="off", heat="serious") for i in range(4)]
    assert "keeps up" in said(hot) and "30 frames" in said(hot) and len(read(hot)[1]) == 1
    assert "already at its smallest" in said([example(30, fps=40, gpu=24, picture=50, effects=40)])
    assert "has room left" in said([example(30, fps=50, gpu=19, picture=72, effects=80)])
    assert "set by hand" in said([example(30, fps=50, gpu=19, chosen=" as set")])
    assert "smoke" in said([example(30, fps=40, gpu=24, sprites=4000)])
    assert "processor" in said([example(30, fps=40, gpu=8, cpu=24)]) and "GPU" not in said([example(30, fps=40, gpu=8, cpu=24)])
    assert "GPU" in said([example(30, fps=40, gpu=24, cpu=25)]) and "processor" not in said([example(30, fps=40, gpu=24, cpu=25)])
    assert "loading" in said([example(30, worst=400, waiting=12)]) and "memory" in said([example(30, free=120)])
    assert "single slow frames" in said(calm + [" 121.00  Effects down: no glare, heat normal, gpu 0.2 ms of 16.7"])
    assert "Low power" in said(calm + [" 121.00  Low power mode: on"])
    assert len(read(hot + calm)[0]) == 4  # started again
    assert said([]).startswith("No line") and said(["rubbish", "  1.2.3  x: y", ""]).startswith("No line")
    assert sum(1 for _ in report(hot)) > 8
    # The line as the app writes it today.
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Sources", "GameViewController.mm")
    if os.path.exists(source):
        with open(source, encoding="utf-8") as f:
            written = re.search(r'runlog::line\(((?:\s*"[^"\n]*fps, worst[^"\n]*"|\s*"[^"\n]*")+)', f.read()[0:].split("- (void)logFrames:")[-1])
        text = "".join(re.findall(r'"([^"]*)"', written[1]))
        for what, value in (("%s fps", ""), ("picture %.0f%%%s", "picture 85%"), ("effects %.0f%%%s", "effects 80%"), ("glare %s", "glare on"), ("%.0f of %ld", "58 of 60"), ("heat %s", "heat fair")):
            text = text.replace(what, value)
        text = re.sub(r"%(?:\.\d+f|zu|ld)", "7", text).replace("%s", "off")
        frames = read(["   30.00  " + text])[0]
        assert len(frames) == 1 and all(v is not None for v in frames[0].values()), text
        assert (frames[0]["fps"], frames[0]["picture"], frames[0]["effects"], frames[0]["glare"], frames[0]["heat"]) == (58, 85, 80, True, "fair")
    print("read_run_log: all as it should be")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("log", nargs="?")
    p.add_argument("--all", action="store_true")
    p.add_argument("--self-test", action="store_true")
    a = p.parse_args()
    if a.self_test:
        return self_test()
    if not a.log:
        p.error("which log?")
    try:
        with open(a.log, encoding="utf-8", errors="replace") as f:
            for line in report(f, a.all):
                print(line)
    except OSError as e:
        sys.exit(f"{a.log}: {e.strerror}")


if __name__ == "__main__":
    main()
