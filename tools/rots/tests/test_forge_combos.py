"""Synthetic tests for recorded move ordering and mirror proposals."""
import unittest
from rots_core.forge_combos import attacks, timeline
from rots_core.forge_plans import plans


class ReplayTests(unittest.TestCase):
    def test_chain_boundaries(self):
        hits = {("hero","hit"),("hero","cut")}
        self.assertEqual(list(attacks("hero",["idle","hit","cut","idle","hit"],hits)),
                         [("hit","cut"),("hit",)])
        self.assertEqual(list(attacks("other",["hit","cut"],hits)), [])

    def test_tick_and_transition(self):
        rows = [dict(tick=i,seq1=seq,anim1="a",frame1=f,blendlen1=2,blend1=w,
                     x1=1,y1=2,z1=3,fx1=0,fz1=1)
                for i,(seq,f,w) in enumerate([("Idle",1,2),("hit",2.5,0),("hit",2.5,1),("cut",6,2)])]
        catalog = {"a":dict(frames=10,path="a",sha256="digest")}
        def make():
            return timeline(rows,"1",("hit","cut"),catalog,"hero",lambda a,s:"native")
        p = make()
        self.assertEqual([r["sequence"] for r in p],["Idle","hit","cut"])
        self.assertEqual(p[1]["samples"][1][:2],[2.5,.5])
        rows[-1]["tick"]=99
        self.assertIsNone(make())

    def test_proposal(self):
        clip=dict(path="replay/a",sha256="b",clip="run",seconds=2,frames=121,paired=False,
                  family="hero",recording="demo",moves=["run"],parts=[{"samples":[]}])
        slot=dict(name="slot",ms=200,fingerprint="test")
        choice=dict(slot="slot",target="nicjk_humanoid",fingerprint="test",jaMs=200,
                    kind="full",note="",path="replay/a",sha256="b",source="run",first=0,last=120,
                    mode="raw",adjust=1,rate=1,durationMs=2000,mirror="legs")
        data=dict(version=1,stage="proposals",picks={"nicjk_humanoid/slot":choice})
        def make():
            return plans(data,["nicjk_humanoid"],[slot],[clip])["nicjk_humanoid"]["choices"][0]
        self.assertEqual(make()["mirror"],"legs")
        self.assertEqual(make()["duration_ms"],2000)
        choice["mirror"]="bad"
        with self.assertRaises(ValueError):
            make()
