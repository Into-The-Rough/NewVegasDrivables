"""Loading pinwheel art: a car wheel in grey and white over transparency, tinted by the menu colour in game."""
import math
import sys

from PIL import Image, ImageDraw

S = 2048
C = S / 2


def grey(level):
    return (level, level, level, 255)


def disc(draw, radius, colour):
    draw.ellipse((C - radius, C - radius, C + radius, C + radius), fill=colour)


def ring(draw, radius, width, colour):
    draw.ellipse((C - radius, C - radius, C + radius, C + radius), outline=colour, width=int(width))


def polar(radius, angle):
    return C + radius * math.cos(angle), C + radius * math.sin(angle)


def main(out, size=512):
    image = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    lugs, tread_out, tyre = 44, 995, 965
    # knobbly tyre silhouette so the spin reads at small sizes
    outline = []
    for i in range(lugs):
        for k in range(6):
            a = (i + k / 6) * 2 * math.pi / lugs
            outline.append(polar(tread_out if k < 3 else tyre, a))
    draw.polygon(outline, fill=grey(150))
    disc(draw, tyre - 18, grey(62))
    ring(draw, 845, 14, grey(118))
    ring(draw, 770, 10, grey(96))
    # chrome rim
    ring(draw, 720, 44, grey(255))
    disc(draw, 676, grey(20))
    ring(draw, 650, 18, grey(210))
    # cross-laced wire spokes
    spokes = 32
    for i in range(spokes):
        angle = i * 2 * math.pi / spokes
        lean = math.radians(22) * (1 if i % 2 else -1)
        draw.line([polar(170, angle + lean), polar(640, angle)], fill=grey(235), width=18)
    # hub and domed cap
    disc(draw, 190, grey(235))
    disc(draw, 150, grey(90))
    disc(draw, 118, grey(255))
    ring(draw, 118, 10, grey(150))
    image.resize((size, size), Image.LANCZOS).save(out)


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 512)
