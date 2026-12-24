"""Runs CheckAbility of the game's source (codemp/game/bg_expforce.c) on the values of a draft, so that a new rule is known here at once.

It reads the small part of C in which such a check is written: if, else, return, constants of a function, and expressions without a side effect.
Nothing is compiled and nothing else of the file is run. What it cannot read is an Unread, with the place.
"""

from __future__ import annotations

import re
from typing import Any, Callable, Dict, List, Tuple

_TOKEN = re.compile(r'\s+|//[^\n]*|/\*.*?\*/|(?P<text>"(?:[^"\\\n]|\\.)*")|(?P<number>\d+(?:\.\d*)?f?)|(?P<name>[A-Za-z_]\w*)|(?P<sign>->|\|\||&&|[=!<>]=|[-+*/%<>=!?:;,.(){}\[\]&])', re.S)
_ORDER = {"||": 1, "&&": 2, "==": 3, "!=": 3, "<": 4, ">": 4, "<=": 4, ">=": 4, "+": 5, "-": 5, "*": 6, "/": 6, "%": 6}
_TYPES = {"int", "float", "double", "qboolean", "char", "const", "unsigned", "static"}
_DEEP = 40


class Unread(Exception):
    pass


class _Return(Exception):
    def __init__(self, value):
        self.value = value


def tokens(text: str) -> List[Tuple[str, str]]:
    out, at = [], 0
    while at < len(text):
        m = _TOKEN.match(text, at)
        if not m:
            raise Unread(f"{text[at:at + 20]!r}")
        if m.lastgroup:
            out.append((m.lastgroup, m[m.lastgroup]))
        at = m.end()
    return out


def _whole(a, b):                       # as in C, towards zero
    if not b:
        raise Unread("a division by zero")
    return a / b if isinstance(a, float) or isinstance(b, float) else int(abs(a) // abs(b)) * (1 if (a < 0) == (b < 0) else -1)


_DO = {"==": lambda a, b: int(a == b), "!=": lambda a, b: int(a != b), "<": lambda a, b: int(a < b), ">": lambda a, b: int(a > b), "<=": lambda a, b: int(a <= b), ">=": lambda a, b: int(a >= b),
       "+": lambda a, b: a + b, "-": lambda a, b: a - b, "*": lambda a, b: a * b, "/": _whole, "%": lambda a, b: a - _whole(a, b) * b}
Expr = Callable[[Dict[str, Any]], Any]


class _Reader:
    """Makes functions out of the tokens. Everything gets the variables of its call; a struct is a dict in there."""

    def __init__(self, text: str, program: "Program"):
        self.t, self.at, self.program, self.deep = tokens(text), 0, program, 0

    def see(self, *signs: str) -> bool:
        return self.at < len(self.t) and self.t[self.at][0] in ("sign", "name") and self.t[self.at][1] in signs

    def take(self, *signs: str) -> str:
        if signs and not self.see(*signs) or self.at >= len(self.t):
            raise Unread(f"{' or '.join(signs) or 'more'} expected at {' '.join(x for _, x in self.t[self.at:self.at + 6])!r}")
        self.at += 1
        return self.t[self.at - 1][1]

    # ---- what has a value ----
    def expression(self) -> Expr:
        self.deep += 1
        if self.deep > _DEEP:
            raise Unread("too deep")
        test = self.binary(1)
        if self.see("?"):
            self.take()
            a = self.expression()
            self.take(":")
            b, inner = self.expression(), test
            test = lambda v: a(v) if inner(v) else b(v)
        self.deep -= 1
        return test

    def binary(self, least: int) -> Expr:
        left = self.unary()
        while self.at < len(self.t) and self.t[self.at][0] == "sign" and _ORDER.get(self.t[self.at][1], 0) >= least:
            sign = self.take()
            left = self._joined(sign, left, self.binary(_ORDER[sign] + 1))
        return left

    @staticmethod
    def _joined(sign: str, a: Expr, b: Expr) -> Expr:
        if sign == "||":
            return lambda v: int(bool(a(v)) or bool(b(v)))
        if sign == "&&":
            return lambda v: int(bool(a(v)) and bool(b(v)))
        return lambda v: _DO[sign](a(v), b(v))

    def unary(self) -> Expr:
        if self.see("!"):
            self.take()
            a = self.unary()
            return lambda v: int(not a(v))
        if self.see("-"):
            self.take()
            a = self.unary()
            return lambda v: -a(v)
        if self.see("("):
            self.take()
            if self.see(*_TYPES):
                kind = [self.take()]
                while not self.see(")"):
                    kind.append(self.take())
                self.take(")")
                a, to = self.unary(), float if {"float", "double"} & set(kind) else int
                return lambda v: to(a(v))
            a = self.expression()
            self.take(")")
            return a
        return self.value()

    def value(self) -> Expr:
        if self.at >= len(self.t) or self.t[self.at][0] == "sign":
            raise Unread(f"a value expected at {' '.join(x for _, x in self.t[self.at:self.at + 6])!r}")
        kind, word = self.t[self.at]
        self.at += 1
        if kind == "number":
            n = float(word.rstrip("f")) if "." in word or word.endswith("f") else int(word)
            return lambda v: n
        if kind == "text":
            s = re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m[1], m[1]), word[1:-1])
            return lambda v: s
        if self.see("("):
            return self.call(word)
        get = self.program.constants.get(word)
        out = (lambda v: get) if get is not None else (lambda v: _known(v, word))
        while self.see("->", ".", "["):
            inner = out
            if self.take() == "[":
                i = self.expression()
                self.take("]")
                out = lambda v, inner=inner, i=i: _part(inner(v), i(v))
            else:
                name = self.take()
                out = lambda v, inner=inner, name=name: _known(inner(v), name)
        return out

    def arguments(self) -> List[Expr]:
        self.take("(")
        out = []
        while not self.see(")"):
            out.append(self.expression())
            if not self.see(")"):
                self.take(",")
        self.take(")")
        return out

    def call(self, name: str) -> Expr:
        args = self.arguments()
        if name == "Q_stricmp" and len(args) == 2:
            return lambda v: int(args[0](v).lower() != args[1](v).lower())
        self.program.function(name)                                         # (found now, not when it is asked)
        return lambda v: self.program.run(name, [a(v) for a in args], v["*said"])

    # ---- what is done ----
    def statements(self) -> List[Expr]:
        out = []
        while self.at < len(self.t) and not self.see("}"):
            out.append(self.statement())
        return out

    def statement(self) -> Expr:
        if self.see("{"):
            self.take()
            inside = self.statements()
            self.take("}")
            return lambda v: [s(v) for s in inside] and None
        if self.see("if"):
            self.take()
            self.take("(")
            test = self.expression()
            self.take(")")
            yes, no = self.statement(), None
            if self.see("else"):
                self.take()
                no = self.statement()
            return lambda v: yes(v) if test(v) else no(v) if no else None
        if self.see("return"):
            self.take()
            value = None if self.see(";") else self.expression()
            self.take(";")

            def leave(v):
                raise _Return(value(v) if value else None)
            return leave
        if self.see(*_TYPES):
            while self.see(*_TYPES):
                self.take()
            made = []
            while True:
                name = self.take()
                self.take("=")
                made.append((name, self.expression()))
                if self.take(",", ";") == ";":
                    return lambda v: [v.__setitem__(n, e(v)) for n, e in made] and None
        if self.see("ParseMsg"):
            self.take()
            args = self.arguments()
            self.take(";")
            if len(args) < 3:
                raise Unread("ParseMsg")
            return lambda v: v["*said"].append((bool(args[1](v)), _told(*(a(v) for a in args[2:]))))
        raise Unread(f"{' '.join(x for _, x in self.t[self.at:self.at + 6])!r}")


def _known(v, name: str):
    if not isinstance(v, dict) or name not in v:
        raise Unread(f"{name} is not known")
    return v[name]


def _part(v, i: int):
    return (v[i] if i < len(v) else 0) if isinstance(v, (str, list, tuple)) else _known({}, "[ ]")


def _told(form: str, *values) -> str:
    left = list(values)
    return re.sub(r"%[sdi]", lambda m: str(left.pop(0)) if left else m[0], form)


class Program:
    """The functions of a source, read when they are needed."""

    def __init__(self, source: str, header: str):
        self.source = source
        self.constants: Dict[str, Any] = {"qtrue": 1, "qfalse": 0}
        self.constants.update({a: int(b) for a, b in re.findall(r"^[ \t]*#define[ \t]+(\w+)[ \t]+(\d+)\b", header + "\n" + source, re.M)})
        for body in re.findall(r"typedef\s+enum\s*\w*\s*\{(.*?)\}", re.sub(r"//[^\n]*|/\*.*?\*/", "", header, flags=re.S), re.S):
            n = 0
            for one in filter(None, (x.strip() for x in body.split(","))):
                m = re.fullmatch(r"(\w+)(?:\s*=\s*(\d+))?", one)
                if not m:
                    break
                n = int(m[2]) if m[2] else n
                self.constants[m[1]] = n
                n += 1
        self.functions: Dict[str, Tuple[List[str], List[Expr]]] = {}

    def function(self, name: str) -> Tuple[List[str], List[Expr]]:
        if name not in self.functions:
            m = re.search(rf"^[\w \t*]+\b{name}\s*\(([^)]*)\)\s*\{{(.*?)^\}}", self.source, re.M | re.S)
            if not m:
                raise Unread(f"the function {name} is not found")
            self.functions[name] = ([], [])                                 # (one that calls itself)
            reader = _Reader(m[2], self)
            body = reader.statements()
            if reader.at < len(reader.t):
                raise Unread(f"{name} goes on after its end")
            self.functions[name] = ([a.split()[-1].strip("*") for a in m[1].split(",")], body)
        return self.functions[name]

    def run(self, name: str, args: list, said: list) -> Any:
        names, body = self.function(name)
        v = {**dict(zip(names, args)), "*said": said}
        try:
            for s in body:
                s(v)
        except _Return as r:
            return r.value
        return None
