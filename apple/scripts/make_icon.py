"""Draws the app icon: a plain corridor in one-point perspective. Original artwork, needs Pillow."""
import sys
from PIL import Image, ImageDraw

S = 2048  # drawn at twice the size, then reduced


def main(out):
    img = Image.new("RGB", (S, S))
    d = ImageDraw.Draw(img)
    c, near, far = S / 2, S * 0.75, S * 0.13

    def ring(t):  # square cross-section of the corridor, t = 0 (viewer) .. 1 (far end)
        r = near * (far / near) ** t
        return (c - r, c - r, c + r, c + r)

    steps = 7
    walls = {"top": (74, 62, 58), "bottom": (150, 84, 48), "left": (104, 74, 60), "right": (120, 82, 62)}
    for i in range(steps):
        a, b = ring(i / steps), ring((i + 1) / steps)
        k = 1.0 - 0.10 * i - (0.10 if i % 2 else 0)
        quads = {
            "top": [(a[0], a[1]), (a[2], a[1]), (b[2], b[1]), (b[0], b[1])],
            "bottom": [(a[0], a[3]), (a[2], a[3]), (b[2], b[3]), (b[0], b[3])],
            "left": [(a[0], a[1]), (a[0], a[3]), (b[0], b[3]), (b[0], b[1])],
            "right": [(a[2], a[1]), (a[2], a[3]), (b[2], b[3]), (b[2], b[1])],
        }
        for side, q in quads.items():
            d.polygon(q, fill=tuple(int(v * k) for v in walls[side]))
    d.rectangle(ring(1), fill=(255, 214, 150))
    img.resize((S // 2, S // 2), Image.LANCZOS).save(out, optimize=True)


if __name__ == "__main__":
    main(sys.argv[1])
