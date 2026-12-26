"""Draws the app icon: an A in a circle, slapped on a wall with a dry brush. Original artwork, needs Pillow and numpy."""
import sys
import numpy as np
from PIL import Image

S = 2048
RED = (226, 48, 6)
Y, X = np.mgrid[0:S, 0:S].astype(np.float32) / S


def noise(rnd, nx, ny):
    """Smooth noise about 0, on a grid of nx by ny over the unit square."""
    g = Image.fromarray(rnd.random((ny + 1, nx + 1)).astype(np.float32), "F")
    return np.asarray(g.resize((1024, 1024), Image.BICUBIC)) - 0.5


def at(n, u, v):
    """The noise n where its unit square is laid out along a stroke."""
    return n[np.clip(v * 1023, 0, 1023).astype(int), np.clip(u * 1023, 0, 1023).astype(int)]


def stroke(rnd, points, widths, dry_from=0.6, dry=1.0, torn=1.0, closed=False):
    """points: a curve through these; widths at each of them. Paint runs out after dry_from."""
    p, w = np.array(points, float), np.array(widths, float)
    m = len(p)
    n = 500
    k = np.linspace(0, m - 1, n)
    i = np.clip(k.astype(int), 0, m - 2)
    f = (k - i)[:, None]
    a, b, c, d = p[np.clip(i - 1, 0, m - 1)], p[i], p[i + 1], p[np.clip(i + 2, 0, m - 1)]
    q = 0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f**2 + (3 * b - a - 3 * c + d) * f**3)
    width = np.interp(k, np.arange(m), w)
    t = np.gradient(q, axis=0)
    t /= np.linalg.norm(t, axis=1)[:, None]
    best = np.full((S, S), 9.0, np.float32)
    U, V, over = (np.zeros((S, S), np.float32) for _ in range(3))
    for j in range(n):
        r = width[j] * 0.9 + 0.012
        x0, x1 = int(max(0, (q[j, 0] - r) * S)), int(min(S, (q[j, 0] + r) * S))
        y0, y1 = int(max(0, (q[j, 1] - r) * S)), int(min(S, (q[j, 1] + r) * S))
        if x0 >= x1 or y0 >= y1:
            continue
        dx, dy = X[y0:y1, x0:x1] - q[j, 0], Y[y0:y1, x0:x1] - q[j, 1]
        dist = dx * dx + dy * dy
        near = dist < best[y0:y1, x0:x1]
        best[y0:y1, x0:x1][near] = dist[near]
        U[y0:y1, x0:x1][near] = j / (n - 1)
        over[y0:y1, x0:x1][near] = np.abs(dx * t[j, 0] + dy * t[j, 1])[near] if j in (0, n - 1) else 0  # beyond the end
        V[y0:y1, x0:x1][near] = ((dy * t[j, 0] - dx * t[j, 1]) / (width[j] / 2))[near]
    v = (V + 1.4) / 2.8
    length = np.linalg.norm(np.diff(q, axis=0), axis=1).sum()
    big = at(noise(rnd, max(3, int(length * 9)), 2), U, v)
    small = at(noise(rnd, max(4, int(length * 55)), 9), U, v)
    grain = noise(rnd, 330, 330)
    grain = np.asarray(Image.fromarray(grain.astype(np.float32), "F").resize((S, S), Image.BICUBIC))
    hairs = at(noise(rnd, max(3, int(length * 7)), 46), U, v)
    edge = 1 - np.abs(V) + torn * (0.34 * big + 0.26 * small + 0.10 * grain)
    late = np.clip((U - dry_from) / (1 - dry_from), 0, 1) ** 1.5
    paint = edge - dry * late * (0.35 + 2.4 * np.maximum(hairs, 0)) - 0.55 * np.maximum(hairs - 0.16, 0) * (np.abs(V) > 0.35)
    ends = (np.minimum(U, 1 - U) * length - over) / 0.040 + 1.0 * hairs + 0.5 * small  # no straight cut where the brush lands and lifts
    return (best < 8) & (paint > 0.02) & (ends > 0.05)


def arc(start, turn, r, wobble, count=26):
    a = np.radians(np.linspace(start, start + turn, count))
    k = r + wobble * np.sin(2 * a + 0.5) + 0.5 * wobble * np.sin(3 * a + 2)
    return [(0.5 + k_ * np.cos(a_), 0.5 + k_ * np.sin(a_)) for a_, k_ in zip(a, k)]


def main(out):
    rnd = np.random.default_rng(9)
    count = 26
    fat = 0.034 + 0.017 * np.sin(np.linspace(0.3, 5.6, count)) ** 2
    m = stroke(rnd, arc(-38, 338, 0.415, 0.008), fat, 0.72, 0.9, 1.1)
    m |= stroke(rnd, arc(168, 118, 0.437, 0.006), np.full(count, 0.013), 0.3, 1.2, 1.4)
    m |= stroke(rnd, [(0.225, 0.205), (0.335, 0.165), (0.425, 0.125)], [0.055, 0.07, 0.06], 0.9, 0.4)
    m |= stroke(rnd, [(0.395, 0.125), (0.375, 0.36), (0.335, 0.60), (0.300, 0.855)], [0.088, 0.078, 0.082, 0.062], 0.55, 1.0)
    m |= stroke(rnd, [(0.375, 0.095), (0.500, 0.300), (0.640, 0.520), (0.815, 0.745)], [0.070, 0.092, 0.118, 0.105], 0.68, 1.0)
    m |= stroke(rnd, [(0.070, 0.690), (0.270, 0.590), (0.560, 0.450), (0.935, 0.300)], [0.075, 0.098, 0.104, 0.135], 0.70, 1.05)
    for x, y, long, wide in ((0.327, 0.80, 0.085, 0.014), (0.775, 0.73, 0.060, 0.011), (0.148, 0.67, 0.050, 0.009)):
        m |= stroke(rnd, [(x, y), (x + 0.002, y + long * 0.6), (x, y + long)], [wide * 1.3, wide * 0.8, wide * 1.2], 0.99, 0, 0.3)
    # The circle closes, thinner, as the paint runs out.
    last = np.random.default_rng(1)
    m |= stroke(last, arc(-82, 66, 0.417, 0.008), np.linspace(0.046, 0.030, count), 0.45, 0.55, 1.1)
    img = Image.new("RGB", (S, S), (0, 0, 0))
    img.paste(RED, mask=Image.fromarray((m * 255).astype(np.uint8)))
    img.resize((1024, 1024), Image.LANCZOS).save(out, optimize=True)


if __name__ == "__main__":
    main(sys.argv[1])
