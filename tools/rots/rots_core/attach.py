"""Attachment points (.xbl_gat), body capsules (.xbl_cap) and collision shapes (.xbl_gin). All three start with u32 0x18."""
from .common import Reader


class Attachment:
    __slots__ = ('name', 'bone', 'position', 'quaternion')


class Capsule:
    __slots__ = ('name', 'bone', 'radius', 'numbers')


def _start(data, name):
    r = Reader(data, 0, name)
    if r.value('I') != 0x18:
        r.fail('no attachment file')
    return r


def _end(r, out):
    if r.left():
        r.fail('%d bytes too many' % r.left())
    return out


def attachments(data, name='attachments'):
    r, out = _start(data, name), []
    for _ in range(r.value('I')):
        a = Attachment()
        a.name, a.bone, a.position, a.quaternion = r.text(), r.text(), r.values('3f'), r.values('4f')
        out.append(a)
    return _end(r, out)


def capsules(data, name='capsules'):
    r, out = _start(data, name), []
    for _ in range(r.value('I')):
        c = Capsule()
        c.name, c.bone, c.radius, c.numbers = r.text(), r.text(), r.value('f'), r.values('8f')
        out.append(c)
    return _end(r, out)


def collision_shapes(data, name='collision shapes'):
    """{'sphere': [...], 'cylinder': [...], 'box': [...], 'capsule': [...]}, each entry (name, numbers):

    sphere    radius, x, y, z                       cylinder  radius, height, x, y, z, quaternion x y z w
    box       x, y, z, size x y z, quaternion       capsule   radius, from x y z, to x y z   (the blade of a saber)"""
    r, out = _start(data, name), {}
    for kind, count in (('sphere', 4), ('cylinder', 9), ('box', 10), ('capsule', 7)):
        out[kind] = []
        for _ in range(r.value('I')):
            text = r.text()
            r.value('I')
            out[kind].append((text, r.values('%df' % count)))
    return _end(r, out)
