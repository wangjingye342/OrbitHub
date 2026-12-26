"""OrbitHub artwork from the shared Arc SVG. Pillow is the only dependency."""

from math import cos, pi, radians, sin
from pathlib import Path
import re
from xml.etree import ElementTree

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps


ART = Path(__file__).resolve().parent / "art"


def _load_mark():
    """The master has three closed paths, each an M and absolute cubic curves."""
    root = ElementTree.parse(ART / "orbit-arc.svg").getroot()
    group, = root
    transform = re.fullmatch(r"translate\(16 16\) rotate\((-?[\d.]+)\)", group.attrib["transform"])
    if not transform or root.attrib["viewBox"] != "0 0 32 32":
        raise ValueError("Expected a centred 32-unit mark")
    paths = []
    for path in group:
        cmd, x, y, *rest = path.attrib["d"].split()
        if cmd != "M" or rest.pop() != "Z" or len(rest) % 7:
            raise ValueError("Expected an absolute, closed cubic path")
        points = [(float(x), float(y))]
        for i in range(0, len(rest), 7):
            if rest[i] != "C":
                raise ValueError("Only C curves supported")
            points.extend((float(rest[j]), float(rest[j+1])) for j in (i+1, i+3, i+5))
        paths.append(points)
    return float(transform.group(1)), paths


ANGLE, CURVES = _load_mark()


def _contour(points):
    for start in range(0, len(points)-1, 3):
        for step in range(65):
            t = step / 64
            u = 1 - t
            coeffs = (u**3, 3*u*u*t, 3*u*t*t, t**3)
            yield tuple(sum(k * points[start+i][axis] for i, k in enumerate(coeffs))
                        for axis in (0, 1))


def _mark_mask(n, size):
    path = Image.new("L", (n, n))
    pen = ImageDraw.Draw(path)
    center = (n-1) / 2
    a = cos(radians(ANGLE)) * size / 32
    b = sin(radians(ANGLE)) * size / 32
    for curve in CURVES:
        pen.polygon([(round(center+a*x-b*y), round(center+b*x+a*y))
                     for x, y in _contour(curve)], fill=255)
    return path


def mark_image(size, color):
    """Transparent, single-ink art for the menu bar, tray and Hub."""
    result = Image.new("RGBA", (size, size), color)
    mask = _mark_mask(size*8, size*8)
    result.putalpha(mask.resize((size, size), Image.Resampling.LANCZOS))
    return result


def orbit_icon(size, *, mac):
    """Rasterize the mark at each native size, with optical cuts for small icons."""
    scale = 8 if size <= 64 else 4 if size <= 256 else 3
    n = size * scale
    margin = round(size * (100 / 1024 if mac else 0.04))
    if size == 16:
        margin = 1
    side = (size - 2 * margin) * scale

    # Coordinates below use the side of the rounded tile as one unit.
    def point(x, y):
        half = (n - 1) / 2
        return round(half + (side - 1) * x), round(half + (side - 1) * y)

    def mask():
        return Image.new("L", (n, n))

    def tile(inset=0, dy=0):
        alpha = mask()
        # A superelliptic corner joins the two straight edges tangentially.
        extent, radius = .5 - inset, .315 - inset
        points = []
        for quarter in range(4):
            for i in range(97):
                t = pi * i / 192
                x = extent - radius * (1 - cos(t) ** .76)
                y = extent - radius * (1 - sin(t) ** .76)
                for _ in range(quarter):
                    x, y = -y, x
                points.append(point(x, y + dy))
        ImageDraw.Draw(alpha).polygon(points, fill=255)
        return alpha

    def field(fn):
        # Only the smooth lighting fields need sampling. Keep edges at full
        # supersampling resolution even at the 1024 px Finder size.
        width = min(256, n)
        coords = [((i + .5) / width - .5) * n / side for i in range(width)]
        plane = Image.new("L", (width, width))
        plane.putdata([round(255 * fn(x, y)) for y in coords for x in coords])
        return plane.resize((n, n), Image.Resampling.BICUBIC)

    def shade(fn, first, middle, last):
        return ImageOps.colorize(field(fn), first, last, mid=middle)

    # A single light mark on graphite. The two desktop icon masks have
    # different system margins, but share the same visual weight.
    face = tile()
    base = shade(lambda x, y: .52 + .78 * y + .22 * x,
                 "#343e4e", "#202630", "#151a21")
    if size >= 48:
        rim = ImageChops.subtract(face, tile(.004))
        light = field(lambda x, y: .11 - .10 * x - .14 * y)
        base.paste("#deeaff", mask=ImageChops.multiply(rim, light))

    # Reserve more of the tile for the silhouette at small shell sizes.
    small = min(1, max(0, (48 - size) / 32))
    arc = _mark_mask(n, side * (.815 + .12 * small))
    base.paste("#edf3fc", mask=arc)

    # Sample RGB and coverage independently. A box filter keeps the small
    # pixel-aligned outer edges opaque with no Lanczos fringe in the margin.
    dims = (size, size)
    image = base.resize(dims, Image.Resampling.LANCZOS)
    aa = Image.Resampling.BOX if scale == 8 else Image.Resampling.BICUBIC
    image.putalpha(face.resize(dims, aa))
    if mac and size >= 32:
        shadow = tile(.008, .024).filter(ImageFilter.GaussianBlur(side * .027))
        layer = Image.new("RGBA", dims, (0, 6, 15, 0))
        layer.putalpha(shadow.resize(dims).point(lambda p: p * .22))
        image = Image.alpha_composite(layer, image)
    image.paste((0, 0, 0, 0), mask=image.getchannel("A").point(lambda a: 0 if a else 255))
    return image
