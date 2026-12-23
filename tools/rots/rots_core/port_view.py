"""Pictures of a model without a game or a graphics card: a small renderer in numpy.

Space of a Jedi Academy model: +X its left, -Y forward, +Z up. Pillow is used where it is installed, for textures in .jpg and
.tga and for the lettering; without it everything is grey."""
import io

import numpy as np

from . import stx

BACK = np.array([52, 56, 64], float)
SUN = np.array([0.35, -0.75, 0.56]) / np.linalg.norm([0.35, -0.75, 0.56])       # as seen from the camera: right, towards it, up
GREY = np.full((1, 1, 4), 190, np.uint8)
_FONT = {}


# ------------------------------------------------------------------------------------------------------------ pictures
def picture(data):
    """Bytes of a .jpg, .png or .tga -> [h, w, 4] u8, or None."""
    try:
        from PIL import Image
        with Image.open(io.BytesIO(data)) as image:
            image.thumbnail((512, 512))
            return np.asarray(image.convert('RGBA'))
    except Exception:                                   # no Pillow or a picture it does not know: the part stays grey
        return None


def label(image, text, x=6, y=4, colour=(235, 235, 235)):
    """Writes a line onto [h, w, 3] u8 in place. Without Pillow nothing happens."""
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        return
    if 14 not in _FONT:
        _FONT[14] = ImageFont.load_default(14) if hasattr(ImageFont, 'FreeTypeFont') else ImageFont.load_default()
    canvas = Image.fromarray(image)
    ImageDraw.Draw(canvas).text((x, y), text, fill=colour, font=_FONT[14])
    image[:] = np.asarray(canvas)


def sheet(rows, gap=4):
    """Lists of equally high pictures below each other -> one picture."""
    lines = [np.concatenate(sum(([p, np.full((p.shape[0], gap, 3), 20, np.uint8)] for p in row), []), 1) for row in rows]
    width = max(line.shape[1] for line in lines)
    out = []
    for line in lines:
        out += [np.pad(line, ((0, gap), (0, width - line.shape[1]), (0, 0)), constant_values=20)]
    return np.concatenate(out, 0)


def png(image):
    if image.shape[2] == 3:
        image = np.concatenate([image, np.full(image.shape[:2] + (1,), 255, np.uint8)], 2)
    return stx.png(image)


# ------------------------------------------------------------------------------------------------------------- drawing
class Piece:
    """What is drawn with one texture: places [n, 3], normals [n, 3], uvs [n, 2], triangles, texture [h, w, 4] or None, cut
    (alpha has holes), two_sided, colour (r, g, b factors)"""

    def __init__(self, places, normals, uvs, triangles, texture=None, cut=False, two_sided=False, colour=(1, 1, 1)):
        self.places, self.normals, self.uvs = np.asarray(places, float), np.asarray(normals, float), np.asarray(uvs, float)
        self.triangles, self.texture, self.cut = np.asarray(triangles, int).reshape(-1, 3), texture, cut
        self.two_sided, self.colour = two_sided, np.asarray(colour, float)

    def moved(self, places, normals):
        return Piece(places, normals, self.uvs, self.triangles, self.texture, self.cut, self.two_sided, self.colour)


class Camera:
    """turn: degrees round the model, 0 = in front of it, 90 = its left side. centre and height: what the picture shows."""

    def __init__(self, turn=0, tilt=6, centre=(0, 0, 32), height=76.0, size=(300, 420)):
        a, b = np.radians(turn), np.radians(tilt)
        right = np.array([np.cos(a), np.sin(a), 0])
        away = np.array([-np.sin(a) * np.cos(b), np.cos(a) * np.cos(b), -np.sin(b)])
        self.axes = np.stack([right, away, np.cross(right, away)])       # rows: right, into the picture, up
        self.centre, self.size, self.zoom = np.asarray(centre, float), size, size[1] / height

    def project(self, places):
        """[n, 3]: column, row, depth"""
        p = (places - self.centre) @ self.axes.T
        width, height = self.size
        return np.stack([width / 2 + p[:, 0] * self.zoom, height / 2 - p[:, 2] * self.zoom, p[:, 1]], 1)


def _fragments(corners, width, height):
    """All pixels of the triangles [t, 3, 3]: triangle, pixel, weights of the three corners."""
    low = np.floor(corners[..., :2].min(1)).astype(int).clip(0)
    high = np.ceil(corners[..., :2].max(1)).astype(int)
    high = np.minimum(high, [width - 1, height - 1])
    span = (high - low).max(1) + 1
    a, b, c = corners[:, 0, :2], corners[:, 1, :2], corners[:, 2, :2]
    area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    usable = (high >= low).all(1) & (np.abs(area) > 1e-9)
    out, size = [], 1
    while size < 2 * max(width, height):
        chosen = np.flatnonzero(usable & (span <= size) & (span > size // 2))
        step = max(1, 400000 // (size * size))
        for start in range(0, len(chosen), step):
            tri = chosen[start:start + step]
            grid = np.stack(np.meshgrid(np.arange(size), np.arange(size)), -1).reshape(-1, 2)
            pixel = low[tri][:, None] + grid[None]
            at = pixel + 0.5
            ab, ac = (b - a)[tri][:, None], (c - a)[tri][:, None]
            ap = at - a[tri][:, None]
            v = (ap[..., 0] * ac[..., 1] - ap[..., 1] * ac[..., 0]) / area[tri][:, None]
            w = (ab[..., 0] * ap[..., 1] - ab[..., 1] * ap[..., 0]) / area[tri][:, None]
            inside = (v >= -1e-6) & (w >= -1e-6) & (v + w <= 1 + 1e-6) & (pixel <= high[tri][:, None]).all(-1)
            t, k = np.nonzero(inside)
            out.append((tri[t], pixel[t, k, 1] * width + pixel[t, k, 0], np.stack([1 - v - w, v, w], -1)[t, k]))
        size *= 2
    if not out:
        return np.zeros(0, int), np.zeros(0, int), np.zeros((0, 3))
    return tuple(np.concatenate(part) for part in zip(*out))


def draw(pieces, camera, floor=None, lines=(), over=()):
    """-> [h, w, 3] u8. floor: height of a line for the ground. lines: (from, to, colour, half width) in the space of the model;
    over: lines that nothing hides."""
    width, height = camera.size
    colour, depth = np.tile(BACK, (width * height, 1)), np.full(width * height, np.inf)
    if floor is not None:
        row = int(camera.project(np.array([[0, 0, floor]]))[0, 1])
        colour.reshape(height, width, 3)[min(max(row, 0), height):] = BACK * 0.72
    solid = list(pieces) + [_line(*line, camera) for line in lines]
    for number, piece in enumerate(solid + [_line(*line, camera) for line in over]):
        if number == len(solid):
            depth[:] = np.inf
        if not len(piece.triangles):
            continue
        seen = camera.project(piece.places)
        corners = seen[piece.triangles]
        a, b, c = corners[:, 0], corners[:, 1], corners[:, 2]
        back = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        triangles = piece.triangles if piece.two_sided else piece.triangles[back > 0]     # clockwise is the front
        tri, pixel, weights = _fragments(seen[triangles], width, height)
        far = (seen[triangles][tri, :, 2] * weights).sum(1)
        near = far < depth[pixel]
        tri, pixel, weights, far = tri[near], pixel[near], weights[near], far[near]
        mix = lambda values: (values[triangles][tri] * weights[..., None]).sum(1)
        texel = _sample(piece, mix(piece.uvs))
        if piece.cut:
            solid = texel[:, 3] >= 128
            tri, pixel, weights, far, texel = tri[solid], pixel[solid], weights[solid], far[solid], texel[solid]
        normal = mix(piece.normals) @ camera.axes.T
        normal /= np.linalg.norm(normal, axis=1, keepdims=True) + 1e-9
        light = normal @ SUN
        light = np.abs(light) if piece.two_sided else light.clip(0)
        shade = (0.42 + 0.75 * light)[:, None] * piece.colour
        order = np.argsort(-far, kind='stable')                         # the nearest is written last
        pixel, far = pixel[order], far[order]
        colour[pixel] = (texel[:, :3] * shade)[order]
        depth[pixel] = far
    return colour.reshape(height, width, 3).clip(0, 255).astype(np.uint8)


def _sample(piece, uvs):
    texture = GREY if piece.texture is None else piece.texture
    height, width = texture.shape[:2]
    x = np.floor(np.nan_to_num(uvs[:, 0]).clip(-1e6, 1e6) * width).astype(int) % width
    y = np.floor(np.nan_to_num(uvs[:, 1]).clip(-1e6, 1e6) * height).astype(int) % height
    return texture[y, x].astype(float)


def _line(start, end, colour, half, camera):
    """A flat strip that faces the camera."""
    start, end = np.asarray(start, float), np.asarray(end, float)
    side = np.cross(end - start, camera.axes[1])
    side *= half / (np.linalg.norm(side) + 1e-9)
    places = np.stack([start - side, start + side, end + side, end - side])
    return Piece(places, [-camera.axes[1]] * 4, np.zeros((4, 2)), [[0, 1, 2], [0, 2, 3]], two_sided=True, colour=np.asarray(colour) * 1.4)
