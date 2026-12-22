"""The graph compiler and the engine's core on made-up effects (no game data).

The core's part runs when SWFX_TOOL names its test program (codemp/swtorfx/swfx_tool.cpp).
"""
import os, pathlib, subprocess, sys, tempfile, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from swtorfx import fxspec, graph  # noqa: E402

TOOL = os.environ.get("SWFX_TOOL")


def item(name, owner="", start="ONFXSTART", of="M", sdelay="", stop="ONFXSTOP", sof=None, xdelay="", extra="", **kw):
    f = dict(_fxName=name, _fxOwnerName=owner, _fxWhenToStart=start, _fxStartFxName=of, _fxStartDelay=sdelay,
             _fxWhenToStop=stop, _fxStopFxName=of if sof is None else sof, _fxStopDelay=xdelay, **kw)
    return "".join(f"<f name='{k}'>{v}</f>" for k, v in f.items()) + extra


def effect(master="", groups=(), emitters=(), top=""):
    e = lambda xs: "".join(f"<e>{x}</e>" for x in xs)
    return ("<nodeWClasses><classes><class>_FxSpec</class></classes><marshalData><node id='0'>" + top +
            f"<f name='_fxMasterGroup'>{item('M', **(master or {}))}</f><f name='_fxList'>{e(groups)}</f>"
            f"<f name='_fxEmitterList'>{e(emitters)}</f></node></marshalData></nodeWClasses>").encode("utf-16-le")


def table(**kw):
    return "<f name='_fxStartIF'>" + "".join(f"<k>{k.replace('AT_', '@')}</k><e>{v}</e>" for k, v in kw.items()) + "</f>"


class Compile(unittest.TestCase):
    def test_names_become_nodes(self):
        g = graph.build(fxspec.FxSpec(effect(groups=[item("G")], emitters=[
            item("a", "G", of="G"), item("b", "G", of="A"), item("c", "G", of="gone", _fxAttachTo="a"),
            item("d", _fxAttachTo="nobody"), item("e", _fxAttachTo="CASTER")])))
        n = {x.name: x for x in g.nodes}
        self.assertEqual((n["a"].owner, n["a"].start.nodes), ((1,), (1,)))
        self.assertEqual(n["b"].start.nodes, (2,))                       # letter case only
        self.assertEqual((n["c"].start.nodes, n["c"].unresolved), ((), [("_fxStartFxName", "gone"), ("_fxStopFxName", "gone")]))
        self.assertEqual((n["c"].ref("_fxAttachTo"), n["d"].ref("_fxAttachTo"), n["e"].ref("_fxAttachTo")),
                         (("", (2,)), ("?", ()), ("CASTER", ())))
        self.assertIn("letter-case", [p.code for p in g.problems])

    def test_text_round_trip(self):
        d = effect(top="<f name='DisplayDescription'>say \"hi\"\r\n@fxTimeOut=0:00:03.000 \\o/</f>", emitters=[
            item("a \"b\"", extra=table(AT_x="_fxScale", TRAILS="TRUE"), _fxCheckDynData="false", _fxTimeOut="oops")])
        g = graph.build(fxspec.FxSpec(d))
        t = graph.to_text(g)
        h = graph.from_text(t)
        self.assertEqual(graph.to_text(h), t)
        self.assertEqual(h.doc, "say \"hi\"\r\n@fxTimeOut=0:00:03.000 \\o/")
        self.assertEqual((h.nodes[1].params_off, h.nodes[1].params), (True, [("@x", "_fxScale"), ("TRAILS", "TRUE")]))
        self.assertEqual([p.code for p in g.problems], ["bad-time"])

    def test_run_state_is_left_out(self):
        g = graph.build(fxspec.FxSpec(effect(emitters=[item("a", _fxRunState="RUNNING", _fxStartTick="7", _fxNew="1")])))
        self.assertEqual(g.nodes[1].fields, [("_fxNew", "1")])


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Run(unittest.TestCase):
    def tool(self, mode, data, *args):
        with tempfile.TemporaryDirectory() as d:
            p = pathlib.Path(d) / "x"
            p.write_bytes(data)
            r = subprocess.run([TOOL, mode, str(p), *args], capture_output=True, timeout=20)
        return r.stdout

    def trace(self, data, *args):
        """(seconds, name, what) of every start and stop, the same from the source and from the compiled text."""
        a, b = self.tool("trace", data, *args), self.tool("trace", graph.to_text(graph.build(fxspec.FxSpec(data))), *args)
        self.assertEqual(a, b)
        self.assertIn(a.split(b"\n")[-2], (b"done", b"done\r"))
        out = []
        for ln in a.decode().splitlines()[:-1]:
            head, name, what = ln.split('"')
            if what.strip() in ("start", "stop", "not started"):
                out.append((round(float(head.split()[0]), 4), name, what.strip()))
        return out

    def of(self, tr, name):
        return [(t, w) for t, n, w in tr if n == name]

    def test_same_text_as_python(self):
        d = effect(top="<f name='DisplayDescription'>&#233;\t\"</f>", groups=[item("G", _fxTimeOut="0:120:00.12345678")], emitters=[
            item("a", "g", of="G", extra=table(AT_x="_fxScale", ON="1"), _fxScale="1 2 3", _fxAttachTo="G")])
        self.assertEqual(self.tool("compile", d).replace(b"\r\n", b"\n"), graph.to_text(graph.build(fxspec.FxSpec(d))))

    def test_stop_does_not_cancel_a_waiting_start(self):
        t = self.trace(effect(emitters=[item("late", sdelay="0:00:00.750", stop="ONFXSTART")]), "stop=2")
        self.assertEqual(self.of(t, "late"), [(0.75, "start"), (2.0, "stop")])

    def test_timers(self):
        g = [item("ten", _fxTimeOut="0:00:10.000"), item("chosen", _fxTimeOut="0:00:01.500"),
             item("heard", _fxTimeOut="0:00:01.000"), item("shot", _fxTimerType="ONESHOT", _fxFireRate="0:00:00.500"),
             item("leftover", _fxTimerType="NEVERFIRE", _fxFireRate="0:00:00.500")]
        t = self.trace(effect(groups=g, emitters=[item("beam", "heard", of="heard", stop="ONFXTIMEOUT")]), "stop=20", "seconds=30")
        ends = {n: self.of(t, n)[-1][0] for n in ("ten", "chosen", "heard", "shot", "leftover", "beam")}
        self.assertEqual(ends, {"ten": 20.0, "chosen": 1.5, "heard": 20.0, "shot": 0.5, "leftover": 20.0, "beam": 1.0})

    def test_master_timeout_ends_the_effect(self):
        t = self.trace(effect(master=dict(_fxTimeOut="0:00:04.000"), emitters=[item("a"), item("b", stop="NEVER")]))
        self.assertEqual((self.of(t, "a")[-1], self.of(t, "b")[-1]), ((4.0, "stop"), (4.0, "stop")))

    def test_ticker(self):
        g = [item("clock", _fxTimerType="TICKER", _fxFireRate="0:00:01.000")]
        t = self.trace(effect(groups=g, emitters=[item("puff", "clock", start="ONFXTICK", of="clock")]), "stop=3.5")
        self.assertEqual([x for x, w in self.of(t, "puff") if w == "start"], [1.0, 2.0, 3.0])

    def test_mover_arrives_on_time_at_any_frame_rate(self):
        e = [item("mover", _fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="7",
                  stop="ONTARGETACHIEVED", sof="mover"),
             item("hit", start="ONTARGETACHIEVED", of="mover", sof="M")]
        for step in ("0.05", "0.0081", "0.33"):
            t = self.trace(effect(emitters=e), "distance=1.4", f"step={step}", "stop=2")
            self.assertEqual((self.of(t, "mover"), self.of(t, "hit")), ([(0.0, "start"), (0.2, "stop")], [(0.2, "start"), (2.0, "stop")]))

    def test_conditions(self):
        e = [item("right", extra=table(WEAPONHAND="RIGHT"), _fxCheckDynData="true"),
             item("off", extra=table(WEAPONHAND="RIGHT"), _fxCheckDynData="false"),
             item("override", extra=table(AT_fxScale="_fxScale"), _fxCheckDynData="true")]
        first = lambda *a: {n: self.of(self.trace(effect(emitters=e), *a), n)[0][1] for n in ("right", "off", "override")}
        self.assertEqual(first(), {"right": "not started", "off": "start", "override": "start"})
        self.assertEqual(first("WEAPONHAND=RIGHT")["right"], "start")
        self.assertEqual(first("WEAPONHAND=LEFT")["right"], "not started")

    def test_parts_that_start_each_other_end(self):
        t = self.trace(effect(emitters=[item("a", of="b"), item("b", of="a"), item("c", of="c"), item("d")]), "stop=1")
        self.assertEqual(self.of(t, "a") + self.of(t, "c"), [])

    def test_damaged_input_is_refused(self):
        d = effect(emitters=[item("a")])
        for bad in (d[:-30], d[:101], b"", b"swfx 1 1\n", b"swfx 2 1\nn master \"M\"\ns ONFXSTART 0 9\n", b"swfx 2 1\no 1\n"):
            self.assertEqual(self.tool("trace", bad), b"")


if __name__ == "__main__":
    unittest.main()
