# ReadmePictures.py <folder of the dumps> <Docs/Images>: the pictures of the README from what ReadmePictures drew, <name>-light.png and <name>-dark.png:
# glass-hue and glass-switch are --view glass --scale 3 with --do "down 581 201" and "down 493 259", a knob held in each; controls is --view controls
# --scale 2 --do "down 705 121"; photos and counter are --view photos|counter --framed --scale 2. Each has --settle 1 --language en, and
# --photo and --pictures from what ReadmeBackdrops.py wrote.
import sys

from PIL import Image, ImageDraw

source, out = sys.argv[1], sys.argv[2]


def drawn(view, look):
    return Image.open(f"{source}/{view}-{look}.png").convert("RGBA")


def shape(size, draw):
    mask = Image.new("L", (size[0] * 2, size[1] * 2), 0)
    draw(ImageDraw.Draw(mask), size[0] * 2, size[1] * 2)
    return mask.resize(size, Image.LANCZOS)


def rounded(picture, radius):
    picture.putalpha(shape(picture.size, lambda d, w, h: d.rounded_rectangle((0, 0, w - 1, h - 1), radius * 2, fill=255)))
    return picture


def save(picture, name):
    picture.save(f"{out}/{name}.webp", quality=92, method=6)


for look in ("light", "dark"):
    # One pointer holds one knob: the switch's row comes from the drawing where it is the one held.
    hero, held = drawn("glass-hue", look), drawn("glass-switch", look)
    row = (0, hero.height * 230 // 460, hero.width, hero.height * 288 // 460)
    hero.paste(held.crop(row), row[:2])
    save(rounded(hero, 72), f"Hero{look.title()}")
    save(rounded(drawn("controls", look), 48), f"Controls{look.title()}")
    save(drawn("photos", look), f"Photos{look.title()}")
    save(drawn("counter", look), f"Counter{look.title()}")
