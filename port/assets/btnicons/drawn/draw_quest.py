# SPDX-License-Identifier: GPL-3.0-only
"""Quest Touch controller button pictures (XBOX_BUTTON_ICONS=quest, the VR build).

Each picture shows the Touch control that sends that Xbox button to the game
(port/src/quest/ot_vr_input.h):
  A -> A          X (Square: boost / tweak) -> B          Y -> Y (tap)
  Back -> Y held (a ring)        White / Black (L1 / R1) -> left / right grip
  LT / RT -> left / right trigger           Start -> the left Menu button
  D-pad -> the right stick in the air (the virtual D-pad)   sticks -> sticks
  B (Circle: cancel) -> B, in every menu (ot_xr.c: the front end, and the
      in-race menus: pause, record name, points), so a "B" face.
  quest_x_menu: the menus' X (fe_1 only, nv2a_btnicons.c): in the front end
      Touch X sends X, so an "X" face there; the race banks keep "B".
128 x 128 RGBA, the style of the modern Xbox set (dark body, white glyph).

  python draw_quest.py            writes quest_*.png beside this file
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
S = 128
BODY = (42, 42, 42, 255)
EDGE = (24, 24, 24, 255)
WHITE = (255, 255, 255, 255)
DIM = (110, 110, 110, 255)


def font(px):
    for name in ("seguisb.ttf", "segoeuib.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf"):
        for d in ("C:/Windows/Fonts", "/usr/share/fonts/truetype/dejavu"):
            p = os.path.join(d, name)
            if os.path.exists(p):
                return ImageFont.truetype(p, px)
    sys.exit("no bold font found")


def canvas():
    return Image.new("RGBA", (S, S), (0, 0, 0, 0))


def text_c(d, cx, cy, s, px, fill=WHITE):
    f = font(px)
    l, t, r, b = d.textbbox((0, 0), s, font=f)
    d.text((cx - (l + r) / 2, cy - (t + b) / 2), s, font=f, fill=fill)


def face(letter, ring=False, dim=False):
    im = canvas()
    d = ImageDraw.Draw(im)
    if ring:            # held: an arc around the button
        d.ellipse((6, 6, 122, 122), outline=WHITE, width=7)
        d.pieslice((0, 0, 128, 128), -90 + 250, -90 + 360, fill=(0, 0, 0, 0))
        d.ellipse((20, 20, 108, 108), fill=EDGE)
        d.ellipse((23, 23, 105, 105), fill=BODY)
        if letter:
            text_c(d, 64, 64, letter, 50)
    else:
        d.ellipse((16, 16, 112, 112), fill=EDGE)
        d.ellipse((19, 19, 109, 109), fill=BODY)
        if letter:
            text_c(d, 64, 64, letter, 58, DIM if dim else WHITE)
    return im


def grip(side):
    """The grip under the middle finger: a tall rounded shape on the
    controller's inner side, with LG / RG."""
    im = canvas()
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((2, 22, 126, 108), radius=30, fill=EDGE)
    d.rounded_rectangle((5, 25, 123, 105), radius=27, fill=BODY)
    text_c(d, 64, 65, side + "G", 54)
    return im


def trigger(side):
    im = canvas()
    d = ImageDraw.Draw(im)
    pts = [(22, 4), (106, 4), (116, 40), (116, 118), (16, 118), (16, 40)]
    d.polygon(pts, fill=EDGE)
    d.polygon([(25, 8), (103, 8), (112, 41), (112, 114), (20, 114), (20, 41)], fill=BODY)
    text_c(d, 64, 66, side + "T", 52)
    return im


def menu():
    im = face(None)
    d = ImageDraw.Draw(im)
    for y in (46, 64, 82):
        d.rounded_rectangle((38, y - 5, 90, y + 5), radius=5, fill=WHITE)
    return im


def stick(letter, arrows=()):
    """A thumbstick seen from above; arrows = the directions pushed."""
    im = canvas()
    d = ImageDraw.Draw(im)
    d.ellipse((24, 24, 104, 104), fill=EDGE)
    d.ellipse((27, 27, 101, 101), fill=BODY)
    text_c(d, 64, 64, letter, 44)
    tri = {
        "up": [(64, 2), (46, 20), (82, 20)],
        "down": [(64, 126), (46, 108), (82, 108)],
        "left": [(2, 64), (20, 46), (20, 82)],
        "right": [(126, 64), (108, 46), (108, 82)],
    }
    for a in arrows:
        d.polygon(tri[a], fill=WHITE)
    return im


def main():
    out = {
        "A": face("A"),
        "B": face("B"),
        "X_MENU": face("X"),
        "X": face("B"),
        "Y": face("Y"),
        "LG": grip("L"),
        "RG": grip("R"),
        "LT": trigger("L"),
        "RT": trigger("R"),
        "BACK": face("Y", ring=True),
        "MENU": menu(),
        "DLEFT": stick("R", ("left",)),
        "DRIGHT": stick("R", ("right",)),
        "DUP": stick("R", ("up",)),
        "DDOWN": stick("R", ("down",)),
        "DPAD": stick("R", ("up", "down", "left", "right")),
        "LSTICK": stick("L"),
        "RSTICK": stick("R"),
    }
    for k, im in out.items():
        im.save(os.path.join(HERE, "quest_%s.png" % k.lower()))
    print("wrote %d pictures" % len(out))


if __name__ == "__main__":
    main()
