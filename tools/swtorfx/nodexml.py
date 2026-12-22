"""The nodeWClasses XML of SWTOR's effect files, read without losing anything.

Elements: <f name='...'> a field (text, nested fields or repeated <e> entries), <e> an entry. Order, repeated fields,
empty fields and the white space inside values are kept, and write() gives the source bytes back.

The reader is bounded and refuses document types and entities.
"""

from __future__ import annotations

import re
from typing import Iterator, List, Optional, Tuple
from xml.parsers import expat

MAX_BYTES = 16 * 1024 * 1024
MAX_NODES = 400_000
MAX_DEPTH = 32


class FormatError(ValueError):
    pass


class Node:
    __slots__ = ("tag", "attrs", "text", "kids", "tail")

    def __init__(self, tag: str, attrs: List[Tuple[str, str]]):
        self.tag, self.attrs = tag, attrs
        self.text = ""
        self.kids: List["Node"] = []
        self.tail = ""

    @property
    def name(self) -> str:
        for k, v in self.attrs:
            if k == "name":
                return v
        return ""

    # ---- fields ----
    def fields(self) -> Iterator["Node"]:
        return (k for k in self.kids if k.tag == "f")

    def field(self, name: str) -> Optional["Node"]:
        """The first field with this name, or None when the field is absent (an empty field is a Node)."""
        for k in self.kids:
            if k.tag == "f" and k.name == name:
                return k
        return None

    def raw(self, name: str) -> Optional[str]:
        """A field's text exactly as written; "" for an empty field, None for an absent one."""
        f = self.field(name)
        return None if f is None else f.text

    def entries(self) -> List["Node"]:
        return [k for k in self.kids if k.tag == "e"]

    def repeated(self) -> List[str]:
        seen, twice = set(), []
        for f in self.fields():
            if f.name in seen and f.name not in twice:
                twice.append(f.name)
            seen.add(f.name)
        return twice


class Encoding:
    """How the bytes were stored, so that they can be written back."""

    def __init__(self, codec: str, bom: bytes):
        self.codec, self.bom = codec, bom
        self.before = self.after = ""            # white space around the root element
        self.double = frozenset()                # tags whose attributes stand in double quotes

    def __repr__(self):
        return f"{self.codec}{'+bom' if self.bom else ''}"


def sniff(data: bytes) -> Encoding:
    if data[:2] == b"\xff\xfe":
        return Encoding("utf-16-le", b"\xff\xfe")
    if data[:2] == b"\xfe\xff":
        return Encoding("utf-16-be", b"\xfe\xff")
    if data[:3] == b"\xef\xbb\xbf":
        return Encoding("utf-8", b"\xef\xbb\xbf")
    if data[:4] == b"<\0n\0" or (data[:1] == b"<" and data[1:2] == b"\0"):
        return Encoding("utf-16-le", b"")
    if data[:2] == b"\0<":
        return Encoding("utf-16-be", b"")
    return Encoding("utf-8", b"")


def read(data: bytes) -> Tuple[Node, Encoding]:
    if len(data) > MAX_BYTES:
        raise FormatError(f"file larger than {MAX_BYTES} bytes")
    enc = sniff(data)
    try:
        text = data[len(enc.bom):].decode(enc.codec)
    except UnicodeDecodeError as e:
        raise FormatError(f"bad {enc.codec} text: {e}") from None
    # XML readers turn CR LF into LF; a character reference keeps the CR (values hold several lines of @settings)
    a, b = text.find("<"), text.rfind(">")
    enc.before, enc.after = text[:max(a, 0)], text[b + 1:]
    if '="' in text:
        enc.double = frozenset(re.findall(r'<([A-Za-z_]\w*)\s[^<>]*="', text))
    if "\r" in text and 0 <= a < b:
        text = text[:a] + text[a:b].replace("\r", "&#13;") + text[b:]
    p = expat.ParserCreate("utf-8")
    p.ordered_attributes = True
    p.buffer_text = True
    stack: List[Node] = []
    root: List[Node] = []
    count = [0]

    def start(tag, attrs):
        count[0] += 1
        if count[0] > MAX_NODES or len(stack) >= MAX_DEPTH:
            raise FormatError("document too large or too deep")
        n = Node(tag, [(attrs[i], attrs[i + 1]) for i in range(0, len(attrs), 2)])
        if stack:
            stack[-1].kids.append(n)
        elif root:
            raise FormatError("more than one root element")
        else:
            root.append(n)
        stack.append(n)

    def end(_tag):
        stack.pop()

    def chars(s):
        if not stack:
            return
        top = stack[-1]
        if top.kids:
            top.kids[-1].tail += s
        else:
            top.text += s

    def refuse(*_a):
        raise FormatError("document types and entities are not allowed")

    p.StartElementHandler, p.EndElementHandler, p.CharacterDataHandler = start, end, chars
    p.StartDoctypeDeclHandler = refuse
    p.EntityDeclHandler = refuse
    p.ExternalEntityRefHandler = refuse
    try:
        p.Parse(text.encode("utf-8"), True)
    except expat.ExpatError as e:
        raise FormatError(f"bad XML: {e}") from None
    if not root:
        raise FormatError("no root element")
    return root[0], enc


def _esc(s: str) -> str:
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def text(node: Node, double=frozenset()) -> str:
    out: List[str] = []

    def put(n: Node):
        q = '"' if n.tag in double else "'"
        attrs = "".join(f" {k}={q}{_esc(v)}{q}" for k, v in n.attrs)
        out.append(f"<{n.tag}{attrs}>{_esc(n.text)}")
        for k in n.kids:
            put(k)
            out.append(_esc(k.tail))
        out.append(f"</{n.tag}>")

    put(node)
    return "".join(out)


def write(node: Node, enc: Encoding) -> bytes:
    return enc.bom + (enc.before + text(node, enc.double) + enc.after).encode(enc.codec)
