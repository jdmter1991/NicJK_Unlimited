"""The catalogue: every filter, who uses what and why, and when it is old. All data is made up."""
import json
import os
import sqlite3
import unittest
from contextlib import closing
from unittest import mock

import numpy as np

import test_workspace_data as data
from test_workspace_data import ALONE, BACK, BIT, BLAST, BROKEN, DUST, HIDDEN, LOOP, LOOSE, PARENT, STORM, STRIKE, SUB
from swtorfx.workspace import Refused, catalog


class Search(data.Case):
    def find(self, q, kind=""):
        rows = self.app.catalog.search(q, kind)["rows"]
        return [r[2] or r[0] for r in rows]

    def same(self, q, *paths, kind=""):
        self.assertEqual(sorted(self.find(q, kind)), sorted(paths), q)

    def test_words(self):
        self.same("storm", STORM, PARENT, SUB)
        self.same("STORM", STORM, PARENT, SUB)
        self.same("storm inquisitor", STORM)
        self.same("si_ -strike", STORM)
        self.same("some_other_name", BLAST)                      # the name inside the file
        self.same("name:some_other", BLAST)
        self.same("path:some_other")
        self.same(data.key(STORM)[:9], STORM)
        self.same("id:" + data.key(STORM)[:4], STORM)
        self.same('"ex/dust"', DUST)
        self.same("dust", DUST, kind="fxspec")
        self.same("dust", kind="prt")
        self.same("kind:particle", PARENT, SUB, BIT, BACK)
        self.same("kind:effect storm", STORM)
        for odd in ("%", "_storm%", "'", "'; DROP TABLE item;--", '"', "\\", "storm\0", "((", "[a-z]*", "\u017ftorm"):
            self.assertIsInstance(self.find(odd), list, odd)
        self.assertEqual(self.find("%"), [])

    def test_what_a_search_may_not_be(self):
        for q in ("nokey:x", "use:king", "only:shared", "status:fine", "kind:prt", " ".join("a" * 21), "a" * 201):
            with self.assertRaises(Refused) as e:
                self.find(q)
            self.assertEqual((e.exception.status, e.exception.code), (400, "bad-search"), q)
        self.assertEqual(len(self.find(" ".join("-a" for _ in range(20)))), 0)

    def test_things_in_it(self):
        self.same("bone:vfx_aim01", STORM, BLAST)
        self.same("bone:vfx_aim01 -storm", BLAST)
        self.same("bone:VFX_", STORM, BLAST, DUST)
        self.same("sound:made_up_roar", STORM)
        self.same("part:light", STORM)
        self.same("part:zap", STRIKE)
        self.same("type:billboard", BIT)
        self.same("condition:trails", STORM)
        self.same('condition:"trails=true"', STORM)
        self.same("owner:caster", STORM)
        self.same("problem:bad-time", DUST)

    def test_textures_reach_up_to_the_effects(self):
        self.same("material:spark", BIT, STRIKE, SUB, PARENT, STORM, BLAST, DUST, HIDDEN, LOOSE)
        self.same("material:gone", STRIKE, SUB, PARENT, STORM)       # only the arc has it
        self.same("uses:si_strike", SUB, PARENT, STORM)
        self.same("by:si_storm", PARENT, SUB, STRIKE, BIT)
        self.same("uses:test/loop", LOOP, BACK)                       # it starts itself: no end without a mark
        self.same("by:test/loop", LOOP, BACK)

    def test_who_plays_it(self):
        self.same("ability:sith_inquisitor.storm", STORM, BLAST)
        self.same("ability:made", STORM, BLAST)                       # by the shown name
        self.same(data.ABILITY, STORM, BLAST)
        self.same("id:" + data.NPC_ONE, DUST)
        self.same("class:sorcerer", STORM, BLAST)
        self.same('discipline:"lightning (sorcerer)"', STORM, BLAST)
        self.same("class:sith_inquisitor", STORM, BLAST)
        self.same("npc:example", STORM, BLAST, DUST)
        self.same("npc:nobody")
        self.same("appearance:made.cast", STORM, BLAST)
        self.same("appearance:made.nobody", LOOP)
        self.same("animation:made_up", STORM, BLAST)
        self.same("scene:cnv.ex", BLAST)
        self.same("object:crate", BLAST)
        self.same("map:tomb", DUST, HIDDEN)
        self.same('map:"old tomb"', DUST, HIDDEN)

    def test_use(self):
        self.same("use:cinematic storm")
        self.same("only:environment", HIDDEN)                         # a place in a map gave its path away
        self.same("use:environment", DUST, HIDDEN, BIT, BLAST)         # (an object of the world names the last one)
        self.same("use:boss", STORM, BLAST, DUST, PARENT, SUB, STRIKE, BIT)
        self.same("use:unknown", ALONE, LOOP, BROKEN, LOOSE, BACK)
        self.same("use:player", STORM, BLAST, PARENT, SUB, STRIKE, BIT)
        self.same("use:companion -use:player")

    def test_status(self):
        self.same("status:damaged", BROKEN)
        self.same("status:missing", STRIKE, SUB, PARENT, STORM)       # lost.prt and gone.dds, passed on to who starts it
        self.same("status:nothing", LOOP)                             # not the one that only sounds
        self.same("status:limit", DUST)
        self.same("status:problem", DUST)
        self.same("status:unplayed", ALONE)                           # a sound that is no event
        self.same("status:unlinked", ALONE, BROKEN, LOOSE)
        self.same("status:nopath")
        self.same("status:compiles", STORM, STRIKE, BLAST, DUST, ALONE, LOOP, HIDDEN)

    def test_reading_ahead(self):
        a = self.app.catalog
        a.memory = None
        a.warm()
        self.assertIsNotNone(a.memory)
        with mock.patch.object(a, "file", a.file + ".none"):
            a.warm()                                                                 # nothing there: nothing happens

    def test_order_and_pages(self):
        self.assertEqual(self.find("dust", "all")[0], DUST)
        first = self.find("", "fxspec")
        self.assertEqual(first, sorted(first, key=lambda p: (len(p), p)))
        self.assertEqual(self.find("si_strike")[0], STRIKE)
        self.assertEqual(self.find("loose", "all")[0], LOOSE)                        # a whole word of the name before a word of the folder
        self.assertEqual(self.find("par", "all")[0], PARENT)
        self.assertEqual(self.find("storm", "all")[:3], [data.PRT + "storm_sub.prt", PARENT, STORM])
        a = self.app.catalog
        self.assertEqual([r[0] for r in a.search("", "", "", 3, 2)["rows"]], [r[0] for r in a.search("")["rows"]][3:5])
        self.assertEqual(a.search("", "", "", 100, 5)["rows"], [])
        sizes = {data.key(p): len(d) for p, d in data.FILES.items()}
        got = [sizes[r[0]] for r in a.search("kind:particle", "", "size")["rows"]]
        self.assertEqual(got, sorted(got, reverse=True))
        self.assertEqual(a.search("kind:particle", "", "uses")["rows"][0][2], BIT)

    def test_lists_to_choose_from(self):
        f = self.app.catalog.facets("class", "", 100)
        self.assertEqual([r[1] for r in f["rows"]], ["Sith Inquisitor", "Sorcerer"])
        self.assertEqual(self.app.catalog.facets("bone", "aim", 100)["rows"], [("vfx_aim01", "vfx_aim01", 2)])
        self.assertEqual(self.app.catalog.facets("bone", "", 1)["total"], 2)
        self.assertEqual(self.app.catalog.facets("map", "tomb", 9)["rows"][0][1:], ("Old Tomb", 2))

    def test_abilities(self):
        ids = lambda q: [r[0] for r in self.app.catalog.abilities(q)["rows"]]
        self.assertEqual(ids("storm"), [data.ABILITY, data.SAME])     # the players' one first
        self.assertEqual(ids(data.SAME), [data.SAME])
        self.assertEqual(ids("name:made -use:player"), [data.SAME])
        self.assertEqual(ids("class:sorcerer"), [data.ABILITY])
        self.assertEqual(ids("only:companion"), [])
        self.assertEqual(sorted(ids("use:companion")), [data.SAME])
        self.assertEqual(sorted(ids("npc:lord")), [data.SAME, data.NPC_ONE])
        self.assertEqual(ids("effect:ex/dust"), [data.NPC_ONE])
        self.assertEqual(sorted(ids("animation:made_up")), [data.ABILITY, data.SAME])
        self.assertEqual(sorted(ids("appearance:tick")), [data.ABILITY, data.SAME])
        self.assertEqual(len(ids("")), 4)
        with self.assertRaises(Refused):
            ids("bone:x")
        row = self.app.catalog.abilities(data.ABILITY)["rows"][0]
        self.assertEqual((row[5], row[6]), (2, {"cooldown": 6.0, "range": 3.0, "target": "tgtRuleAttackable"}))

    def test_who_has_it_needs_no_file(self):
        """All that these filters need was read at the start: single pages of a slow disk would take a minute."""
        a = self.app.catalog
        a.warm()

        class Closed:
            def execute(self, *a):
                raise AssertionError("asks the file: " + a[0])
        for q in ("npc:example", "ability:storm", "fqn:abl"):
            self.assertEqual(sorted(a.find(Closed(), q)[0].tolist()), sorted(a.memory.of[r[0]] for r in a.search(q)["rows"]), q)
        self.assertEqual(len(a.find_abilities(Closed(), "npc:lord")), 2)

    def test_what_the_archives_do_not_have(self):
        a = self.app.catalog
        with closing(a.open()) as db:
            self.assertEqual([a.gone_of(db, n) for n in (data.ABILITY, data.NPC_ONE, data.LOST, "5")], [[data.FX + "test/never_there.fxspec"], [], [], []])
            self.assertEqual(a.sums_of(db, [data.key(STORM), "0" * 16]), {data.key(p): data.hashlib.sha256(data.FILES[p]).hexdigest() for p in (STORM, STRIKE)})
        self.assertEqual(a.there(["cinematics/ex/cine_blast", "test/never_there", "", "a b"]), {"cinematics/ex/cine_blast"})

    def test_reasons(self):
        a = self.app.catalog
        with closing(a.open()) as db:
            why = {u["use"]: u for u in a.reasons(db, a.item(db, data.key(STORM)))}
            self.assertEqual((why["player"]["sure"], why["player"]["reason"], why["player"]["from"]), (True, "record", ["abl.sith_inquisitor.storm in apc.sith_inquisitor.sorcerer.lightning"]))
            self.assertEqual((why["npc"]["sure"], why["companion"]["sure"]), (True, True))
            self.assertEqual((why["boss"]["sure"], why["boss"]["reason"]), (False, "words of a name"))
            why = {u["use"]: u for u in a.reasons(db, a.item(db, data.key(BLAST)))}
            self.assertEqual((why["cinematic"]["reason"], why["cinematic"]["from"]), ("named by an object", ["cnv.ex.talk", "stg.ex.stage"]))
            why = {u["use"]: u for u in a.reasons(db, a.item(db, data.key(STRIKE)))}
            self.assertEqual((why["player"]["reason"], why["player"]["from"], why["player"]["through"]), ("through a file that starts it", [SUB], data.key(SUB)))
            why = {u["use"]: u for u in a.reasons(db, a.item(db, data.key(DUST)))}
            self.assertEqual((why["environment"]["sure"], why["environment"]["reason"], why["environment"]["from"]), (True, "placed in a map", ["Old Tomb"]))

    def test_callers(self):
        c = self.app.catalog.callers(data.key(BLAST), 10)
        self.assertEqual(sorted((r[0], r[1], r[3], r[4], r[5]) for r in c["abilities"]["rows"]),
                         sorted((i, f, "epp.made.cast", 2, "proj") for i, f in ((data.ABILITY, "abl.sith_inquisitor.storm"), (data.SAME, "abl.npc.ability.storm"))))
        self.assertEqual(([r[0] for r in c["scenes"]["rows"]], c["objects_all"]), (["cnv.ex.talk", "stg.ex.stage"], 4))
        c = self.app.catalog.callers(data.key(BIT), 2)
        self.assertEqual((c["effects"]["total"], len(c["effects"]["rows"]), c["particles"]["total"]), (5, 2, 0))
        c = self.app.catalog.callers(data.key(BLAST), 1)
        self.assertEqual((c["abilities"]["total"], c["abilities"]["abilities"], len(c["abilities"]["rows"])), (2, 2, 1))
        with closing(sqlite3.connect(self.app.catalog.file)) as db:                  # and played in a second place by one of them
            db.execute("INSERT INTO play SELECT look, ability, 9, kind, name, item FROM play WHERE kind='proj'")
            db.commit()
            c = self.app.catalog.callers(data.key(BLAST), 10)
            db.execute("DELETE FROM play WHERE stage=9")
            db.commit()
        self.assertEqual((c["abilities"]["total"], c["abilities"]["abilities"], len(c["abilities"]["rows"])), (4, 2, 4))
        self.assertEqual([r[1] for r in self.app.catalog.callers(data.key(LOOP), 9)["appearances"]["rows"]], ["epp.made.nobody"])
        self.assertIsNone(self.app.catalog.callers(data.key(DUST), 9)["abilities"]["rows"][0][3])         # named by the ability itself
        self.assertEqual([r[1] for r in self.app.catalog.callers(data.key(STRIKE), 9)["particles"]["rows"]], [SUB])


class Build(unittest.TestCase):
    def setUp(self):
        self.world = data.World()
        self.addCleanup(self.world.close)
        self.cat = catalog.Catalog(self.world.config())
        os.makedirs(self.cat.config.cache)

    def dump(self):
        with closing(sqlite3.connect(self.cat.file)) as db:
            return [r for t in ("item", "value", "facet", "uses", "ability", "play", "problem", "has", "holds") for r in db.execute(f"SELECT * FROM {t}")]

    def test_not_made_ready_and_old(self):
        self.assertEqual((self.cat.state(), self.cat.status()), ("none", {"state": "none"}))
        with self.assertRaises(Refused) as e:
            self.cat.search("x")
        self.assertEqual(e.exception.status, 503)
        self.cat.build(data.Quiet())
        first = self.dump()
        s = self.cat.status()
        self.assertEqual((s["state"], s["counts"], s["installed"]), ("ready", {"fxspec": 9, "prt": 4, "abilities": 4}, ""))
        f = self.world.work / "abilities.jsonl"
        f.write_text("".join(json.dumps(o) + "\n" for o in data.lines()[:1]), encoding="utf-8")
        self.assertEqual((self.cat.state(), self.cat.status()["changed"]), ("old", ["abilities"]))
        self.assertTrue(self.cat.search("ability:storm")["total"])                    # the old one can still be used
        self.cat.build(data.Quiet())
        self.assertEqual((self.cat.state(), self.cat.search("ability:storm")["total"]), ("ready", 0))
        f.write_text("".join(json.dumps(o) + "\n" for o in data.lines()), encoding="utf-8")
        self.cat.build(data.Quiet())
        self.assertEqual(self.dump(), first)                                          # the same sources make the same catalogue

    def test_a_file_that_is_no_catalogue(self):
        with open(self.cat.file, "wb") as f:
            f.write(b"something else, long enough to be read as a page of a file" * 40)
        self.assertEqual(self.cat.state(), "none")
        self.cat.build(data.Quiet())
        self.assertEqual(self.cat.state(), "ready")

    def test_only_the_index(self):
        self.world.values = {"format": 1, "index": "fx.sqlite"}
        self.world.save()
        self.cat = catalog.Catalog(self.world.config())
        self.cat.build(data.Quiet())
        find = lambda q: {r[2] or r[0] for r in self.cat.search(q)["rows"]}
        self.assertEqual(find("bone:vfx_aim01"), {STORM, BLAST})
        self.assertEqual(find("status:nopath"), {data.key(HIDDEN)})
        self.assertEqual(find("status:unlinked"), set())             # nobody can say that without the lists
        self.assertEqual(find("only:cinematic"), {BLAST})
        self.assertNotIn(LOOSE, find(""))

    def test_the_archives_are_asked(self):
        class Fake:
            names = ["a.tor"]

            def __init__(self, folder):
                pass

            def build(self):
                return "another build"

            def has(self, ks):
                return np.array([int(k) == data.tor.key(data.GONE) for k in ks])
        assets = self.world.work / "assets"
        assets.mkdir()
        self.world.save(assets="assets")
        self.cat = catalog.Catalog(self.world.config())
        with mock.patch.object(catalog.tor, "Archives", Fake):
            self.cat.build(data.Quiet())
        got = {(p["value"]) for r in self.cat.search("status:missing", "prt")["rows"] for p in self.problems(r[0])}
        self.assertEqual(got, {data.SPARK, })
        self.assertIn(DUST, {r[2] for r in self.cat.search("status:missing")["rows"]})

    def problems(self, key):
        with closing(self.cat.open()) as db:
            return self.cat.problems(db, self.cat.item(db, key)["id"])

    def test_use_from_names(self):
        names = lambda fqn, packs=(): {(b, r) for b, r, _ in catalog.ability_use(fqn, packs)}
        self.assertEqual(names("abl.trooper.x"), {(1, 4)})
        self.assertEqual(names("abl.x.bosses.y"), {(8, 4)})
        self.assertEqual(names("abl.x.embossed.y"), set())
        self.assertEqual(names("abl.x", [("apn.x.boss_y", False)]), set())               # a list that nobody has
        self.assertEqual(names("abl.x", [("apn.x.boss_y", True)]), {(2, 1), (8, 4)})
        self.assertEqual(names("abl.x", [("apc.test.y", True)]), set())


if __name__ == "__main__":
    unittest.main()
