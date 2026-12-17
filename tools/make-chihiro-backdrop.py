#!/usr/bin/env python3
"""ChihiroStation's shelf background for its default theme, Xbox (src/ui/theme.c): a green glow on black, as the
console's jewel lights its case, over a dark reflecting floor. Drawn, no picture of anyone's.

  python3 tools/make-chihiro-backdrop.py   -> systems/chihiro/assets/xbox_bg.jpg (1920x1080)

SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path

import numpy as np
from PIL import Image

W, H = 1920, 1080
out = Path(__file__).resolve().parent.parent / "systems/chihiro/assets/xbox_bg.jpg"

y, x = np.mgrid[0:H, 0:W].astype(np.float32)
green = np.array([0.36, 0.86, 0.06], np.float32)  # the jewel's lime
deep = np.array([0.05, 0.22, 0.03], np.float32)

# the ground: near-black, a little green
img = np.zeros((H, W, 3), np.float32) + np.array([0.012, 0.02, 0.012], np.float32)

# the glow: a wide soft pool above the shelf, and a brighter core
cx, cy = W * 0.5, H * 0.40
d = np.sqrt(((x - cx) / (W * 0.55)) ** 2 + ((y - cy) / (H * 0.55)) ** 2)
img += deep[None, None, :] * np.exp(-d * d * 2.2)[..., None] * 0.85
d2 = np.sqrt(((x - cx) / (W * 0.20)) ** 2 + ((y - cy) / (H * 0.22)) ** 2)
img += green[None, None, :] * np.exp(-d2 * d2 * 1.8)[..., None] * 0.22

# rings of light around it, faint, as through the jewel's dome
r = np.sqrt(((x - cx) / 1.0) ** 2 + ((y - cy) * 1.35) ** 2)
rings = (0.5 + 0.5 * np.cos(r / 46.0)) ** 8 * np.exp(-r / 520.0)
img += green[None, None, :] * rings[..., None] * 0.10

# the floor: from 68% down, darker, with a band of the glow reflected
floor = y > H * 0.68
t = np.clip((y - H * 0.68) / (H * 0.32), 0, 1)
img[floor] *= (0.35 + 0.15 * (1 - t[floor]))[..., None]
refl = np.exp(-((x - cx) / (W * 0.28)) ** 2) * np.exp(-((y - H * 0.70) / (H * 0.06)) ** 2)
img += green[None, None, :] * (refl * 0.10)[..., None]
# the horizon: a thin line of light
img += green[None, None, :] * (np.exp(-((y - H * 0.68) / 2.0) ** 2) * np.exp(-((x - cx) / (W * 0.33)) ** 2) * 0.25)[..., None]

# a vignette, and a little grain so the gradients don't band
v = np.sqrt(((x - W / 2) / (W * 0.62)) ** 2 + ((y - H / 2) / (H * 0.62)) ** 2)
img *= np.clip(1.15 - 0.55 * v * v, 0.2, 1)[..., None]
img += np.random.default_rng(7).normal(0, 0.004, (H, W, 1)).astype(np.float32)

Image.fromarray((np.clip(img, 0, 1) ** (1 / 1.1) * 255 + 0.5).astype(np.uint8)).save(out, quality=90)
print(out)
