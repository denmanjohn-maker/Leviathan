#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Leviathan Audio
"""Builds the pictures of the README and of the web page (docs/) from the screenshots the test suite renders.

    LeviathanSmokeTest --ui shots          # renders every page of the plug-in into shots/
    python3 Tools/make_web_images.py shots

Use screenshots rendered on a Mac (the Build workflow uploads them as "Leviathan-screenshots"): the lettering
is drawn with the system's fonts, so a render made on Linux is not what a player sees.

Writes docs/front.png and the README's other screenshots, and docs/img/: each picture of the page as WebP at
two widths and as a JPEG for browsers without WebP (Safari on macOS 10.15), the social card and the icons.
Every screenshot is read and checked first and the pictures are built in a folder of their own, which takes the
place of docs/img only once they are all there: a render that does not fit leaves the published ones alone.
Needs Pillow (pip install pillow).
"""
import os
import shutil
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "docs")
IMG = os.path.join(DOCS, "img")

PAGES = ["front", "rear", "cab", "pedals", "pedals2", "tuner"]   # the README's screenshots, 2000 x 1120
# The amp inside the full-screen render (3456 x 2234, a 16-inch MacBook Pro), without the two corner buttons.
HERO_BOX = (112, 193, 3343, 2047)


def publish(picture, name, folder):
    """Saves one picture of the page at 2000 and 1000 pixels wide."""
    width, height = picture.size
    big = picture if width == 2000 else picture.resize((2000, round(height * 2000 / width)), Image.LANCZOS)
    small = picture.resize((1000, round(height * 1000 / width)), Image.LANCZOS)
    big.save(os.path.join(folder, name + "-2000.webp"), "WEBP", quality=80, method=6)
    small.save(os.path.join(folder, name + "-1000.webp"), "WEBP", quality=84, method=6)
    big.save(os.path.join(folder, name + "-2000.jpg"), "JPEG", quality=78, optimize=True, progressive=True)
    return big


def on_black(picture, box):
    """True if nothing but black lies on the edge of the box: the amp is inside it, whole."""
    left, top, right, bottom = box
    edge = [picture.crop((left, top, right, top + 1)), picture.crop((left, bottom - 1, right, bottom)),
            picture.crop((left, top, left + 1, bottom)), picture.crop((right - 1, top, right, bottom))]
    return all(max(high for _, high in strip.getextrema()) <= 2 for strip in edge)


def main():
    shots = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "shots")
    wanted = PAGES + ["tooltip", "fullscreen"]
    missing = [name for name in wanted if not os.path.isfile(os.path.join(shots, name + ".png"))]
    if missing:
        sys.exit("no %s in %s: render them with LeviathanSmokeTest --ui <folder>" % (", ".join(n + ".png" for n in missing), shots))

    def shot(name):
        return Image.open(os.path.join(shots, name + ".png")).convert("RGB")

    # Read and check everything before anything is written.
    pages = {name: shot(name) for name in PAGES}
    for name, page in pages.items():
        if page.size != (2000, 1120):
            sys.exit("%s.png is %d x %d, not 2000 x 1120" % ((name,) + page.size))
    tooltip = shot("tooltip")
    full = shot("fullscreen")
    if full.size != (3456, 2234) or not on_black(full, HERO_BOX):
        sys.exit("fullscreen.png no longer has the amp inside HERO_BOX: look at it and set the box again")
    icon = Image.open(os.path.join(ROOT, "Resources", "icon.png")).convert("RGBA")

    # Build the new pictures beside the old ones: fresh/img becomes docs/img, the rest of fresh the README's.
    fresh = tempfile.mkdtemp(prefix=".img-", dir=DOCS)
    try:
        folder = os.path.join(fresh, "img")
        os.mkdir(folder)
        for name, page in pages.items():
            page.save(os.path.join(fresh, name + ".png"), optimize=True)
            if name != "front":
                publish(page, name, folder)
        publish(tooltip, "amp", folder)   # the AMP page as the tour shows it, with a tooltip up
        hero = publish(full.crop(HERO_BOX), "hero", folder)

        # The card shown where the page is linked, 1200 x 630.
        card = Image.new("RGB", (1200, 630), (0, 0, 0))
        fit = hero.resize((round(hero.size[0] * 590 / hero.size[1]), 590), Image.LANCZOS)
        card.paste(fit, ((1200 - fit.size[0]) // 2, 20))
        card.save(os.path.join(folder, "og.jpg"), "JPEG", quality=86, optimize=True, progressive=True)

        for size in (32, 192):
            icon.resize((size, size), Image.LANCZOS).save(os.path.join(folder, "favicon-%d.png" % size), optimize=True)
        touch = Image.new("RGBA", (180, 180), (14, 14, 15, 255))   # iOS shows this one on whatever is behind it
        touch.alpha_composite(icon.resize((180, 180), Image.LANCZOS))
        touch.convert("RGB").save(os.path.join(folder, "apple-touch-icon.png"), optimize=True)

        # They are all there: put them in place.
        old = os.path.join(fresh, "img-before")
        if os.path.isdir(IMG):
            os.rename(IMG, old)
        os.rename(folder, IMG)
        for name in PAGES:
            os.replace(os.path.join(fresh, name + ".png"), os.path.join(DOCS, name + ".png"))
    finally:
        shutil.rmtree(fresh, ignore_errors=True)

    total = 0
    for name in sorted(os.listdir(IMG)):
        size = os.path.getsize(os.path.join(IMG, name))
        total += size
        print("%-26s %7.1f KB" % (name, size / 1024))
    print("docs/img: %.1f MB" % (total / 1048576))


if __name__ == "__main__":
    main()
