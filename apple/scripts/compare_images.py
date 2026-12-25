"""Checks a GPU capture from the app against the software renderer's picture of the same view.

usage: compare_images.py REFERENCE CAPTURE DIFF_OUT
Small differences (texture filtering, edge samples) are expected; wrong winding, flipped
textures, bad matrices, wrong colour space or missing meshes are not.
"""
import sys
from PIL import Image, ImageChops, ImageStat

MAX_MEAN = 3.0  # of 255, averaged over the picture
MAX_BAD = 0.02  # fraction of pixels off by more than BAD
BAD = 40


def main(ref_path, cap_path, diff_path):
    ref, cap = (Image.open(p).convert("RGB") for p in (ref_path, cap_path))
    if ref.size != cap.size:
        sys.exit(f"sizes differ: {ref.size} and {cap.size}")
    diff = ImageChops.difference(ref, cap)
    r, g, b = diff.split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
    worst.point(lambda v: min(255, v * 4)).save(diff_path)
    mean = sum(ImageStat.Stat(diff).mean) / 3
    bad = sum(worst.histogram()[BAD:]) / (ref.width * ref.height)
    spread = max(ImageStat.Stat(cap).stddev)
    print(f"{cap_path}: mean difference {mean:.2f}, {bad:.2%} of pixels off by {BAD}+, contrast {spread:.1f}")
    if spread < 5:
        sys.exit("the capture is blank")
    if mean > MAX_MEAN or bad > MAX_BAD:
        sys.exit("the app's picture does not match the software renderer")


if __name__ == "__main__":
    main(*sys.argv[1:4])
