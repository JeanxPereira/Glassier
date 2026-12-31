# ReadmeBackdrops.py <folder of the photographs> <folder to write to>: what is behind the README's controls. The photographs are in the public domain
# (CC0), of Wikimedia Commons, and are not kept here:
#   Sunset.jpg   "Golden Gate Sunset. (Unsplash).jpg", Chris Brignola
#   Night.jpg    "Joseph Barrientos 2015-01-27 (Unsplash fqmrAEiye1M).jpg", Joseph Barrientos
#   Purple.jpg   "Golden Gate Bridge at Purple sunset.jpg", Umer Sayyam
#   Beach.jpg    "Golden Gate Reflection (8379705330).jpg", Romain Guy
#   Water.jpg    "Long Golden Sunset (Unsplash).jpg", Ben Harritt
import sys

import numpy as np
from PIL import Image

source, out = sys.argv[1], sys.argv[2]


# `middle` of the photograph's width comes to `at` of the picture's, whose width is `wide` of the photograph's; `top` is of its height.
def cut(name, to, ratio, middle, at, wide, top):
    photo = Image.open(f"{source}/{name}.jpg").convert("RGB")
    width = photo.width * wide
    left, up = min(max(middle * photo.width - at * width, 0.0), photo.width - width), top * photo.height
    if up + width * ratio > photo.height:
        up = photo.height - width * ratio
    photo.crop((round(left), round(up), round(left + width), round(up + width * ratio))).resize((2880, round(2880 * ratio)), Image.LANCZOS).save(f"{out}/{to}.png")


# Sheets one over the other, each lit along its edge and falling into the dark behind it.
def waves(width, height):
    x, y = np.meshgrid(np.linspace(0.0, width / height, width), np.linspace(0.0, 1.0, height))
    picture = np.ones((height, width, 3)) * (0.045, 0.05, 0.10)
    sheets = ((0.10, 0.20, 1.9, 0.4, (0.20, 0.17, 0.42)), (0.36, 0.17, 1.6, 1.7, (0.13, 0.20, 0.46)), (0.60, 0.15, 2.1, 2.9, (0.24, 0.16, 0.44)), (0.84, 0.13, 1.7, 4.3, (0.10, 0.24, 0.46)))
    for base, swing, pace, start, colour in sheets:
        edge = base + swing * np.sin(pace * x + start) + 0.05 * np.sin(2.7 * pace * x + 2.0 * start)
        slope = np.gradient(edge, axis=1) * height
        depth = (y - edge) / np.sqrt(1.0 + slope**2)
        shade = np.exp(-np.maximum(depth, 0.0) * 5.5)[..., None]
        sheet = np.array(colour) * (0.16 + 1.0 * shade)
        inside = np.clip(depth * height / 1.5 + 0.5, 0.0, 1.0)[..., None]
        shadow = 1.0 - 0.55 * np.exp(-np.maximum(-depth, 0.0) * 16.0)[..., None]
        picture = picture * shadow * (1.0 - inside) + sheet * inside
        picture += np.exp(-((depth * 260.0) ** 2))[..., None] * np.array((0.42, 0.46, 0.80))
    noise = np.random.default_rng(27).normal(0.0, 0.7 / 255.0, picture.shape)
    return Image.fromarray((np.clip(picture + noise, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8))


HERO, BOARD, COVER = 460 / 800, 552 / 1152, 0.55
cut("Sunset", "HeroLight", HERO, 0.69, 0.5, 0.60, 0.10)
cut("Night", "HeroDark", HERO, 0.28, 0.5, 0.56, 0.16)
cut("Sunset", "BoardLight", BOARD, 0.69, 0.658, 0.95, 0.10)
waves(2304, 1104).save(f"{out}/BoardDark.png")
cut("Sunset", "Day", COVER, 0.5, 0.5, 1.0, 0.10)
cut("Night", "Night", COVER, 0.5, 0.5, 1.0, 0.14)
for number, name in enumerate(("Purple", "Beach", "Water"), 1):
    cut(name, str(number), COVER, 0.5, 0.5, 1.0, 0.10)
