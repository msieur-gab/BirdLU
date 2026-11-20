"""Gab's bird picture as the e-paper's bird face: 200×200, pure black and white, black background (Gab, 20 Nov).
Gab's picture has the bird in a tall capsule; he asked for a round shape ("a round shape is fitting better in a
square"), so the bird is redrawn in a white circle: the circle sits on the capsule's bottom, centred on it, and is
just big enough to hold the bird's head. Where the circle goes beyond the capsule, the drawing is continued: the
branch's two rails along their slope (to the left), the tail straight down (at the bottom), white elsewhere.
Edges are traced at 4× and then reduced, so they stay smooth at 200×200.
Run:  .venv/bin/python device/make_bird.py <picture> [circle diameter in pixels, default 184]
Writes device/birdlu_epaper/bird_image.h and device/out/bird-preview.png (3× larger, to look at).
"""
import os, sys
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.abspath(__file__))
src = sys.argv[1]
D = int(sys.argv[2]) if len(sys.argv) > 2 else 184
SS = 4                                             # supersampling
RAIL_SLOPE = 0.5                                   # the branch's rails go down 1 for 2 across (measured on the trace)

g = np.asarray(Image.open(src).convert("L"), dtype=float)
light = g > 90                                     # background and bird are below 40, the capsule above 120
ys, xs = np.where(light)
cx0, cx1, cy0, cy1 = xs.min(), xs.max(), ys.min(), ys.max()
cw = cx1 - cx0 + 1
r_cap = cw / 2                                     # the capsule: two half circles joined by straight sides
top_c, bot_c, mid_x = cy0 + r_cap, cy1 - r_cap, (cx0 + cx1) / 2


def in_capsule(x, y, shrink=2.0):
    yy = np.clip(y, top_c, bot_c)
    return np.hypot(x - mid_x, y - yy) <= r_cap - shrink


# the bird's head: the highest dark pixel inside the capsule
GX, GY = np.meshgrid(np.arange(g.shape[1]), np.arange(g.shape[0]))
inside = in_capsule(GX, GY)
dark_in = inside & ~light
head = np.where(dark_in.any(axis=1))[0].min()
bottom = cy1                                       # the circle sits on the capsule's bottom
R = (bottom - head) / 2 / 0.88                     # head a little below the circle's top
ccx, ccy = mid_x, bottom - R


def sample(x, y):
    """The picture's lightness at (x, y) in its own pixels, bilinear."""
    x = np.clip(x, 0, g.shape[1] - 1.001); y = np.clip(y, 0, g.shape[0] - 1.001)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - x0, y - y0
    return (g[y0, x0] * (1 - fx) * (1 - fy) + g[y0, x0 + 1] * fx * (1 - fy) +
            g[y0 + 1, x0] * (1 - fx) * fy + g[y0 + 1, x0 + 1] * fx * fy)


# every supersampled screen pixel, in the picture's coordinates
N = 200 * SS
scale = (2 * R) / (D * SS)
u = (np.arange(N) + 0.5 - N / 2) * scale
X, Y = np.meshgrid(ccx + u, ccy + u)
in_circle = np.hypot(X - ccx, Y - ccy) <= R
# outside the capsule: walk back into it along the drawing's direction there
SX, SY = X.copy(), Y.copy()
todo = in_circle & ~in_capsule(X, Y)


def walk(mask, step):
    """Move the masked points by step() until they are inside the capsule; returns those that got there."""
    x, y = X[mask].copy(), Y[mask].copy()
    for _ in range(500):
        still = ~in_capsule(x, y, 3.0)
        if not still.any():
            break
        dx, dy = step(x[still], y[still])
        x[still] += dx; y[still] += dy
    ok = in_capsule(x, y, 3.0)
    idx = np.flatnonzero(mask)[ok]
    SX.flat[idx], SY.flat[idx] = x[ok], y[ok]
    done = np.zeros_like(mask); done.flat[idx] = True
    return done


towards_middle = lambda x, y: ((mid_x - x) / (np.hypot(mid_x - x, np.clip(y, top_c, bot_c) - y) + 1e-9),
                               (np.clip(y, top_c, bot_c) - y) / (np.hypot(mid_x - x, np.clip(y, top_c, bot_c) - y) + 1e-9))
# beside the branch (left of the capsule, low down): follow the rails' slope
todo &= ~walk(todo & (X < cx0 + 2) & (Y > (top_c + bot_c) / 2), lambda x, y: (np.ones_like(x), np.full_like(y, RAIL_SLOPE)))
# under the capsule: straight up (the tail, and the white under the branch)
todo &= ~walk(todo & (Y > bot_c) & (X > cx0) & (X < cx1), lambda x, y: (np.zeros_like(x), -np.ones_like(y)))
# everything else (the top, the right, what the first two missed): towards the middle
walk(todo, towards_middle)
white_ss = in_circle & (sample(SX, SY) > 90)
screen = white_ss.reshape(200, SS, 200, SS).mean(axis=(1, 3)) > 0.5    # True = white

# the driver's layout: 25 bytes a row, first pixel in the high bit, 1 = white
bits = np.packbits(screen, axis=1)
os.makedirs(os.path.join(ROOT, "out"), exist_ok=True)
Image.fromarray((screen * 255).astype(np.uint8)).resize((600, 600), Image.NEAREST).save(os.path.join(ROOT, "out", "bird-preview.png"))
with open(os.path.join(ROOT, "birdlu_epaper", "bird_image.h"), "w") as f:
    f.write(f"// Made by device/make_bird.py from {os.path.basename(src)} (Gab's bird, redrawn in a circle). 200x200,\n")
    f.write("// 1 = white, rows of 25 bytes, first pixel in the high bit.\n#pragma once\n#include <stdint.h>\n")
    f.write("static const uint8_t BIRD_IMAGE[5000] = {\n")
    flat = bits.flatten()
    for i in range(0, 5000, 25):
        f.write("  " + ",".join(f"0x{b:02x}" for b in flat[i:i + 25]) + ",\n")
    f.write("};\n")
print(f"circle {D} px on screen; picture: capsule {cw}x{cy1 - cy0 + 1}, head at y {head}, circle radius {R:.0f}")
