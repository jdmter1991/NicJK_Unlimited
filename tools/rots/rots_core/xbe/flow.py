"""Follows a function over all its ways at once and notes what it does.

The result is a graph of blocks without loops. A block holds what the program does there in order (calls, writes) and
ends with one way out, or two and a condition. Where two ways meet, a value that differs becomes a 'phi' node that knows
which way brings which value. Nothing is guessed and no condition is shortened: code.py turns the graph into a list.

Every value that can change carries a version number. A place in the code knows the present versions; so code.py sees
whether an expression that was worked out earlier would still give the same there."""
import heapq

from . import values as v
from .machine import Choice, EAX, ESP, JumpTable, RETURN, Stuck
from .values import Node, known

MOST_BLOCKS = 4000
MOST_VISITS = 40
FIRST_VALUE, LAST_VALUE = -64, 2048       # a jump table is asked for these values of its variable


class Place:
    """Versions of all that can change, and which variable holds which value, at one point of the code."""
    __slots__ = ('versions', 'stored')

    def __init__(self, versions, stored):
        self.versions, self.stored = versions, stored


class Item:
    """kind: call, store, unknown. at: addresses, outermost call first. changes: what the item gives a new version."""
    __slots__ = ('kind', 'at', 'data', 'place', 'changes', 'number')

    def __init__(self, kind, at, data, place, changes, number):
        self.kind, self.at, self.data, self.place, self.changes, self.number = kind, at, data, place, changes, number


class Edge:
    __slots__ = ('source', 'target', 'order', 'place')

    def __init__(self, source, place):
        self.source, self.place, self.target, self.order = source, place, None, 0


class Block:
    """end: 'goto', 'choice' (condition: edges[0] if true, else edges[1]), 'return' (value) or 'stuck' (value = the reason).
    seen: {value: number of items before the place where the code has read it}"""
    __slots__ = ('number', 'at', 'items', 'end', 'condition', 'value', 'edges', 'incoming', 'start', 'place', 'seen')

    def __init__(self, number, at):
        self.number, self.at, self.items, self.end, self.condition, self.value = number, at, [], None, None, None
        self.edges, self.incoming, self.start, self.place, self.seen = [], [], None, None, {}


class State:
    """Everything that differs between two ways through a function."""
    __slots__ = ('at', 'registers', 'lanes', 'floats', 'cells', 'flags', 'truncates', 'versions', 'stored', 'chain', 'facts', 'edge')


class Shape:
    """Jump targets of one function and their order: a block comes after everything that leads to it."""

    def __init__(self, decode, memory, entry, stops):
        self.order, following, starts = {}, {}, [entry]
        while starts:
            at = starts.pop()
            if at not in following:
                following[at] = self._ways(decode, memory, at, stops)
                starts.extend(following[at])
        for at in following:                            # now it is known where a block runs on into the next one
            following[at] = self._ways(decode, memory, at, stops, following)
        self._number(entry, following)
        self.leaders = sorted(self.order)

    @staticmethod
    def _ways(decode, memory, start, stops, starts=()):
        at = start
        while True:
            if at != start and at in starts:
                return [at]
            i = decode(at)
            if i.op == 'jcc':
                return [i.x[1], at + i.length]
            if i.op == 'jmp':
                if i.x[0] == 'i':
                    return [] if i.x[1] in stops else [i.x[1]]
                if i.x[0] == 'm' and i.x[1] is None and i.x[2] is not None:
                    return Shape._table(memory, i.x[4], at)
                return []
            if i.op in ('ret', 'int3', 'bad'):
                return []
            at += i.length

    @staticmethod
    def _table(memory, table, near):
        targets = []
        for i in range(512):
            target = int.from_bytes(memory[table + 4 * i:table + 4 * i + 4], 'little')
            if not near - 0x8000 < target < near + 0x8000:
                break
            targets.append(target)
        return list(dict.fromkeys(targets))

    def _number(self, entry, following):
        done, seen, stack = [], {entry}, [(entry, iter(following[entry]))]
        while stack:
            at, ways = stack[-1]
            for way in ways:
                if way not in seen:
                    seen.add(way)
                    stack.append((way, iter(following[way])))
                    break
            else:
                stack.pop()
                done.append(at)
        self.order = {at: number for number, at in enumerate(reversed(done))}

    def place(self, at):
        """Sorts any address of the function: number of its block, then the address."""
        if at in self.order:
            return self.order[at], at
        below = [leader for leader in self.leaders if leader <= at]
        return self.order[below[-1]] if below else -1, at


def _part(cells, address, size):
    """What one way has at this address, not more bytes than its cell holds."""
    cell = cells.get(address)
    if cell:
        return cell[1] if cell[0] == size else v.low(cell[1], 8 * size)
    for back in (1, 2, 3):
        cell = cells.get(address - back)
        if cell and cell[0] > back:
            return cell[1] >> 8 * back & (1 << 8 * size) - 1 if known(cell[1]) else v.node('junk', 'part', address)
    return v.NEVER


class Flow:
    """explore() runs one function. After it: blocks (entry first), problems [text]."""

    def __init__(self, machine, world):
        self.machine, self.world, self.shapes = machine, world, {}
        world.flow = self

    # ---------------------------------------------------------------------------------------------------- states

    def _snapshot(self, at, edge):
        s, m, w = State(), self.machine, self.world
        s.at, s.registers, s.lanes, s.floats, s.cells = at, list(m.registers), [list(x) for x in m.lanes], list(m.floats), dict(m.cells)
        s.flags, s.truncates, s.versions, s.stored, s.chain, s.facts, s.edge = \
            m.flags, m.truncates, w.versions, w.stored, self.chain, dict(self.facts), edge
        return s

    def _restore(self, s):
        m, w = self.machine, self.world
        m.registers, m.lanes, m.floats, m.cells, m.flags, m.truncates = s.registers, s.lanes, s.floats, s.cells, s.flags, s.truncates
        w.versions, w.stored, self.chain, self.facts = s.versions, s.stored, s.chain, s.facts

    def _merge(self, block, states):
        """One state out of several that meet at the same address."""
        first = states[0]
        if len(states) == 1:
            return first

        def meet(values):
            return v.phi(block.number, values)
        first.registers = [meet(values) for values in zip(*(s.registers for s in states))]
        first.lanes = [[meet(values) for values in zip(*lanes)] for lanes in zip(*(s.lanes for s in states))]
        depth = min(len(s.floats) for s in states)
        first.floats = [meet(values) for values in zip(*(s.floats[len(s.floats) - depth:] for s in states))]
        first.cells = self._merge_cells(first.registers[ESP], [s.cells for s in states], meet)
        if any(s.truncates != first.truncates for s in states):
            raise Stuck('two ways with different rounding')
        if any(not _same_flags(s.flags, first.flags) for s in states):
            first.flags = None
        first.versions = self._merge_versions(block, [s.versions for s in states])
        first.stored = {key: value for key, value in first.stored.items()
                        if first.versions.get(key, 0) == value[0] and all(s.stored.get(key) == value for s in states)}
        first.facts = {key: value for key, value in first.facts.items() if all(s.facts.get(key) is value for s in states)}
        return first

    @staticmethod
    def _merge_cells(stack, all_cells, meet):
        """Cells below the stack pointer are left over from calls and forgotten. Where the ways have cells of different sizes, the
        smallest one counts and the rest becomes single bytes."""
        merged = {}
        waiting = list(dict.fromkeys(address for cells in all_cells for address in cells))
        for address in waiting:
            if stack - 0x10000 < address < stack or address in merged:
                continue
            sizes = {cells[address][0] for cells in all_cells if address in cells} or {1}
            size = min(sizes)
            merged[address] = size, meet([_part(cells, address, size) for cells in all_cells])
            waiting.extend(range(address + size, address + max(sizes)))
        return merged

    @staticmethod
    def _merge_versions(block, all_versions):
        first = all_versions[0]
        if all(versions is first for versions in all_versions):
            return first
        merged = {}
        for key in set().union(*all_versions):
            found = {versions.get(key, 0) for versions in all_versions}
            merged[key] = found.pop() if len(found) == 1 else ('meet', block.number)
        return merged

    # ------------------------------------------------------------------------------------------------- exploring

    def shape(self, entry):
        found = self.shapes.get(entry)
        if found is None:
            found = self.shapes[entry] = Shape(self.machine.decode, self.world.program.memory, entry, self.world.functions)
        return found

    def enter(self, function, back):
        """A call that is followed into the function. Its ways meet again behind the call."""
        self.chain = self.chain + ((function, back),)
        if len(self.chain) > 12:
            raise Stuck('functions inside functions without end')

    def replace(self, function):
        """A jump into another function instead of a call: that one returns to our caller."""
        self.chain = self.chain[:-1] + ((function, self.chain[-1][1]),)

    def seen(self, value):
        """The code reads or asks for this value here; code.py may keep it at this place."""
        self.block.seen.setdefault(value, len(self.block.items))

    def at(self, last):
        """The present place as a list of addresses, outermost call first."""
        return [back - 5 for _, back in self.chain[1:]] + [last]

    def _rank(self, state):
        rank = []
        for (function, _), at in zip(state.chain, [back for _, back in state.chain[1:]] + [state.at]):
            rank.extend(self.shape(function).place(at if at is state.at and len(rank) // 2 == len(state.chain) - 1 else at - 1))
        return tuple(rank)

    def _key(self, state):
        """States with equal keys are merged."""
        i, extra = self.machine.decode(state.at), None
        if i.op == 'jmp' and i.x[0] == 'm' and i.x[1] is None and i.x[2] is not None and known(state.registers[i.x[2]]):
            extra = state.registers[i.x[2]]
        flags = _flag_key(state.flags) if self._needs_flags(state.at) else None
        return state.at, state.registers[ESP], state.chain, extra, flags

    def _needs_flags(self, at):
        for _ in range(12):
            i = self.machine.decode(at)
            if i.op in ('jcc', 'setcc', 'cmovcc', 'adc', 'sbb', 'lahf') or i.op == 'fpu' and i.x in (0xDA, 0xDB) and i.y >> 3 & 7 < 4:
                return True
            if i.op in ('add', 'or', 'and', 'sub', 'xor', 'cmp', 'test', 'call', 'ret', 'neg', 'jmp', 'fpu', 'sse') and \
                    (i.op not in ('fpu', 'sse') or i.op == 'fpu' and i.x in (0xDB, 0xDF) and i.y >> 3 & 7 in (5, 6) or i.x in (0x2E, 0x2F)):
                return False
            at += i.length
        return False

    def explore(self, entry, arguments=(), this=0, cells=None):
        machine, world = self.machine, self.world
        machine.clear()
        machine.cells.update(cells or {})
        world.clear()
        self.blocks, self.facts, self.chain, self.serial = [], {}, ((entry, 0),), 0
        for value in reversed(arguments):
            machine.push(value)
        machine.registers[1] = this
        machine.push(RETURN)
        self._waiting, self._queue, visits = {}, [], {}
        self._add(self._snapshot(entry, None))
        while self._queue:
            key = heapq.heappop(self._queue)[2]
            states = self._waiting.pop(key)
            visits[key] = visits.get(key, 0) + 1
            block = Block(len(self.blocks), states[0].at)
            self.blocks.append(block)
            for number, state in enumerate(states):
                if state.edge:
                    state.edge.target, state.edge.order = block, number
                    block.incoming.append(state.edge)
            self.block = block
            try:
                if visits[key] > MOST_VISITS or len(self.blocks) > MOST_BLOCKS:
                    raise Stuck('a loop without a known end at %X' % block.at)
                self._restore(self._merge(block, states))
                block.start = Place(world.versions, world.stored)
                self._run_block(block)
            except Stuck as why:
                block.start = block.start or Place(world.versions, world.stored)
                block.end, block.value = 'stuck', str(why)
            block.place = Place(world.versions, world.stored)
        return self.blocks

    def _add(self, state):
        key = self._key(state)
        if key in self._waiting:
            self._waiting[key].append(state)
            return
        self._waiting[key] = [state]
        self.serial += 1
        heapq.heappush(self._queue, (self._rank(state), self.serial, key))

    def _leave(self, block, at):
        edge = Edge(block, Place(self.world.versions, self.world.stored))
        block.edges.append(edge)
        self._add(self._snapshot(at, edge))

    def _run_block(self, block):
        machine, decode, at = self.machine, self.machine.decode, block.at
        while True:
            if at == RETURN:
                block.end, block.value = 'return', machine.registers[EAX]
                return
            if at != block.at and (at in self.shape(self.chain[-1][0]).order or at in self.meeting):
                block.end = 'goto'
                self._leave(block, at)
                return
            self.now = at
            instruction = decode(at)
            following = machine.step(instruction)
            if instruction.op in ('ret', 'jmp') and len(self.chain) > 1 and following == self.chain[-1][1]:
                self.chain = self.chain[:-1]
                self.meeting.add(following)
            if following.__class__ is Choice:
                self._choose(block, following)
                return
            if following.__class__ is JumpTable:
                self._choose_target(block, following)
                return
            at = following

    meeting = set()                     # addresses behind calls that were followed

    def _choose(self, block, choice):
        condition = choice.condition
        fact = self.facts.get(condition)
        if fact is not None:
            block.end = 'goto'
            self._leave(block, choice.yes if fact else choice.no)
            return
        block.end, block.condition = 'choice', condition
        facts, machine = self.facts, self.machine
        registers, cells = machine.registers, machine.cells
        for value, at in ((True, choice.yes), (False, choice.no)):
            self.facts = dict(facts)
            machine.registers, machine.cells = list(registers), dict(cells)
            self._learn(condition, value)
            self._leave(block, at)

    def _learn(self, condition, value):
        self.facts[condition] = value
        self.facts[v.opposite(condition)] = not value
        if condition.op == ('and' if value else 'or'):
            for part in condition.args:
                self._learn(part, value)
        elif condition.op == ('==' if value else '!=') and known(condition.args[1]):
            self._replace(condition.args[0], condition.args[1])
        elif condition.kind == 'b':
            self._replace(condition, int(value))

    def _replace(self, node, number):
        """From here on the node is this number: compilers use a register that was found to be 0 as the constant 0."""
        machine = self.machine
        for i, value in enumerate(machine.registers):
            if value is node:
                machine.registers[i] = number
            elif value.__class__ is Node and value.op == 'low' and value.args[1] is node:
                machine.registers[i] = v.only_low(number, value.args[0])
        for address, (size, value) in machine.cells.items():
            if value is node:
                machine.cells[address] = size, number

    def _choose_target(self, block, jump):
        """A jump table as a row of questions about the variable behind its index."""
        variable, domain = self._domain(jump.index)
        targets, memory = {}, self.world.program.memory
        for x in domain:
            index = evaluate(jump.index, variable, x)
            target = int.from_bytes(memory[jump.table + 4 * index:jump.table + 4 * index + 4], 'little')
            targets.setdefault(target, []).append(x)
        ordered = sorted(targets.items(), key=lambda entry: (len(_runs(entry[1])), entry[1][0]))
        facts = self.facts
        for target, numbers in ordered[:-1]:
            condition = in_runs(variable, _runs(numbers))
            block.end, block.condition = 'choice', condition
            self.facts = dict(facts)
            self._learn(condition, True)
            self._leave(block, target)
            following = Block(len(self.blocks), block.at)
            self.blocks.append(following)
            following.start = following.place = block.place = Place(self.world.versions, self.world.stored)
            edge = Edge(block, following.place)
            edge.target = following
            block.edges.append(edge)
            following.incoming.append(edge)
            facts = dict(facts)
            self.facts = facts
            self._learn(condition, False)
            block = following
        block.end, self.facts = 'goto', facts
        self._leave(block, ordered[-1][0])

    def _domain(self, index):
        """The variable an index depends on, and the values it can have here."""
        found = set(v.leaves(index))
        if len(found) != 1:
            raise Stuck('jump table that depends on several values')
        variable = found.pop()
        facts = [(fact, value) for fact, value in self.facts.items() if set(v.leaves(fact)) == {variable}]
        domain = [x for x in range(FIRST_VALUE, LAST_VALUE) if all(evaluate(fact, variable, x) == value for fact, value in facts)]
        if not domain or domain[0] == FIRST_VALUE or domain[-1] == LAST_VALUE - 1:
            raise Stuck('jump table without limits')
        return variable, domain


def _same_flags(a, b):
    return _flag_key(a) == _flag_key(b)


def _flag_key(flags):
    if flags is None:
        return None
    return tuple(_flag_key(part) if part.__class__ is tuple else (id(part),) if part.__class__ is Node else (0, type(part), part) for part in flags)


def _runs(numbers):
    runs = []
    for x in numbers:
        if runs and runs[-1][1] == x - 1:
            runs[-1][1] = x
        else:
            runs.append([x, x])
    return runs


def in_runs(variable, runs):
    """variable lies in one of the runs [first, last], as a condition."""
    condition = False
    for first, last in runs:
        if first == last:
            part = v.compare('==', variable, first & v.MASK)
        else:
            part = v.both(v.compare('>=', variable, first & v.MASK), v.compare('<=', variable, last & v.MASK))
        condition = v.either(condition, part)
    return condition


def evaluate(value, variable, x):
    """The value of an expression of whole numbers when its only variable is x."""
    if known(value):
        return value
    if value is variable:
        return x & v.MASK
    if value.op == 'table':
        base, size, index, memory = value.args
        at = base + v.signed(evaluate(index, variable, x))
        return int.from_bytes(memory.data[at:at + size], 'little')
    parts = [evaluate(part, variable, x) if part.__class__ is Node else part for part in value.args]
    if value.op in _EVALUATE:
        return _EVALUATE[value.op](*parts)
    return v.compare(value.op, *parts)


_EVALUATE = {'+': v.add, '-': v.subtract, 'neg': v.negative, '*': v.multiply, '&': v.bit_and, 'not': lambda a: not a, '?': v.choose,
             'and': lambda *parts: all(parts), 'or': lambda *parts: any(parts), 'low': lambda bits, a: v.low(a, bits),
             '|': lambda a, b: a | b, '<<': lambda a, b: v.bit_op('<<', a, b), '>>': lambda a, b: v.bit_op('>>', a, b),
             '>>>': lambda a, b: v.bit_op('>>>', a, b), '~': v.bit_not, '/': v.divide, '%': lambda a, b: v.divide(a, b, rest=True)}
