"""The value language of .prt files.

    12.5              a number
    <a,b,c,d>         a random number (a, b: its ends; c, d: kept as written, see docs)
    (x,y,z)           a vector; each part is a value
    #r,g,b,a          a colour, 0 to 1 and more; a part may be a random number
    [t:value:M]...T   a curve over 0..1: keys with a mode letter M, then a tail T kept as written ("O", "O;2" ...)
    p[t:value:M]...   the same with a number in front
    ~SINE(min=..,..)  a sine wave (rare)
    P(n)<a,b,..>      a numbered random value whose later parts may be X(k), Y(k), Z(k) or T(k) (rare; meaning not known)

parse() is strict. It raises ValueSyntax with the position instead of guessing.
A parsed value is a tuple: ("num", x) ("rand", (a, b, c, d)) ("vec", (v, v, v)) ("color", (r, g, b, a))
("curve", prefix or None, ((t, value, mode), ...), tail) ("sine", ((name, x), ...)) ("pick", n, (x or (letter, k), ...)).
A colour part is a number or a ("rand", ...) value.
"""

from __future__ import annotations

import re

_NUM = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")
MAX_KEYS = 256
MAX_NEST = 6


class ValueSyntax(ValueError):
    pass


class _Reader:
    def __init__(self, s: str):
        self.s, self.i = s, 0

    def fail(self, why: str):
        raise ValueSyntax(f"{why} at {self.i} in {self.s[:120]!r}")

    def peek(self) -> str:
        return self.s[self.i] if self.i < len(self.s) else ""

    def space(self):
        while self.peek() in (" ", "\t"):
            self.i += 1

    def take(self, ch: str):
        self.space()
        if self.peek() != ch:
            self.fail(f"expected {ch!r}")
        self.i += 1

    def number(self) -> float:
        self.space()
        m = _NUM.match(self.s, self.i)
        if not m:
            self.fail("expected a number")
        self.i = m.end()
        return float(m.group())

    def value(self, depth: int = 0):
        if depth > MAX_NEST:
            self.fail("nested too deep")
        self.space()
        c = self.peek()
        if c == "<":
            self.i += 1
            xs = [self.number()]
            while self._more():
                xs.append(self.number())
            self.take(">")
            return ("rand", tuple(xs))
        if c == "(":
            self.i += 1
            vs = [self.value(depth + 1)]
            while self._more():
                vs.append(self.value(depth + 1))
            self.take(")")
            return ("vec", tuple(vs))
        if c == "#":
            self.i += 1
            xs = [self._part(depth)]
            while self._more():
                xs.append(self._part(depth))
            return ("color", tuple(xs))
        if c == "~":
            return self._sine()
        if c == "P" and self.s[self.i + 1:self.i + 2] == "(":
            return self._pick()
        if c == "[":
            return self.curve(None, depth)
        x = self.number()
        if self.peek() == "[":
            return self.curve(x, depth)
        return ("num", x)

    def _part(self, depth: int):
        self.space()
        return self.value(depth + 1) if self.peek() == "<" else self.number()

    def _sine(self):
        m = re.compile(r"~SINE\(([^()]*)\)").match(self.s, self.i)
        if not m:
            self.fail("unknown function")
        out = []
        for kv in m.group(1).split(","):
            k, eq, v = kv.strip().partition("=")
            if not eq or not _NUM.fullmatch(v.strip()):
                self.fail("bad ~SINE argument")
            out.append((k, float(v)))
        self.i = m.end()
        return ("sine", tuple(out))

    def _pick(self):
        self.i += 2
        n = self.number()
        self.take(")")
        self.take("<")
        xs = []
        while True:
            self.space()
            if self.peek() in ("X", "Y", "Z", "T"):
                letter = self.peek()
                self.i += 1
                self.take("(")
                xs.append((letter, self.number()))
                self.take(")")
            else:
                xs.append(self.number())
            if not self._more():
                break
        self.take(">")
        return ("pick", n, tuple(xs))

    def _more(self) -> bool:
        self.space()
        if self.peek() == ",":
            self.i += 1
            return True
        return False

    def curve(self, prefix, depth: int):
        keys = []
        while self.peek() == "[":
            self.i += 1
            t = self.number()
            self.take(":")
            v = self.value(depth + 1)
            self.take(":")
            self.space()
            mode = self.peek()
            if not mode.isalpha():
                self.fail("expected a mode letter")
            self.i += 1
            self.take("]")
            keys.append((t, v, mode))
            if len(keys) > MAX_KEYS:
                self.fail("too many keys")
        j = self.i
        while self.i < len(self.s) and (self.s[self.i].isalnum() or self.s[self.i] in ";.-+"):
            self.i += 1
        return ("curve", prefix, tuple(keys), self.s[j:self.i])


def parse(raw: str):
    """A value, or None for an empty one."""
    s = raw.strip()
    if not s:
        return None
    r = _Reader(s)
    v = r.value()
    r.space()
    if r.i != len(s):
        r.fail("unread text")
    return v


def shape(v) -> str:
    """The form of a value, for statistics: "curve(color)", "vec(rand,num,num)" ..."""
    if v is None:
        return "empty"
    k = v[0]
    if k == "vec":
        return "vec(" + ",".join(shape(x) for x in v[1]) + ")"
    if k == "curve":
        return "curve(" + "|".join(sorted({shape(x[1]) for x in v[2]})) + ")"
    if k in ("rand", "color"):
        return f"{k}{len(v[1])}"
    return k
