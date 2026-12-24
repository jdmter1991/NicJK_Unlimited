"""Collections and saved views."""
import concurrent.futures
import json
import os
import unittest
from unittest import mock

import test_workspace_data as data
from swtorfx.workspace import Refused


class Library(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.world = data.World()
        cls.app = cls.world.app()

    @classmethod
    def tearDownClass(cls):
        cls.app.close()
        cls.world.close()

    def setUp(self):
        self.lib = self.app.library

    def refused(self, code, f, *a):
        with self.assertRaises(Refused) as e:
            f(*a)
        self.assertEqual(e.exception.code, code, str(e.exception))

    def test_choices(self):
        paths = lambda *c: [i.get("path") or i["id"] for i in self.lib.choose(list(c))]
        self.assertEqual(paths({"search": "class:sorcerer"}), [data.BLAST, data.STORM])
        self.assertEqual(paths({"search": "spark"}), [])
        self.assertEqual(paths({"search": "kind:particle"}), [])                     # only effects can be collected
        self.assertEqual(sorted(paths({"abilities": "storm"})), [data.ABILITY, data.SAME])
        self.assertEqual(paths({"effect": data.key(data.DUST)}, {"search": "dust"}), [data.DUST])       # each once
        a = self.lib.choose([{"ability": data.ABILITY}])[0]
        self.assertEqual(sorted(a["effects"]), sorted([data.key(data.STORM), data.key(data.BLAST)]))
        for bad, code in (({"effect": "x"}, "bad-item"), ({"effect": data.key(data.BIT)}, "a-particle"), ({"effect": "0" * 16}, "no-effect"), ({"ability": "x"}, "bad-item"), ({"ability": "5"}, "no-ability"), ({}, "bad-item"), ("x", "bad-item"),
                          ({"collection": "../x"}, "bad-name"), ({"collection": "none"}, "not-found"), ({"search": 5}, "bad-item"), ({"effect": data.key(data.DUST), "alias": "a b"}, "bad-alias")):
            self.refused(code, self.lib.choose, [bad])

    def test_write_add_read_remove(self):
        c = self.lib.write({"name": "mine", "title": "  My\nown ", "items": [{"effect": data.key(data.STORM), "alias": "storm", "note": "good"}]})
        self.assertEqual((c["title"], c["build"], c["items"][0]["state"], c["items"][0]["path"], c["items"][0]["alias"]), ("My own", data.BUILD, "same", data.STORM, "storm"))
        c = self.lib.write({"name": "mine", "add": True, "items": [{"effect": data.key(data.STORM)}, {"ability": data.ABILITY}]})
        self.assertEqual((c["title"], [i.get("alias") for i in c["items"]]), ("My own", ["storm", None]))
        self.assertEqual([(x["name"], x["items"], x["effects"]) for x in self.lib.collections()], [("mine", 2, 2)])
        file = self.world.work / "library/collections/mine.json"
        self.assertNotIn("state", file.read_text(encoding="utf-8"))
        self.refused("bad-alias", self.lib.write, {"name": "mine", "replace": True, "items": [{"effect": data.key(p), "alias": "one"} for p in (data.STORM, data.DUST)]})
        self.assertEqual(len(self.lib.read("mine")["items"]), 2)                      # a refused change changes nothing
        got = self.lib.remove("mine")
        self.assertFalse(file.exists())
        self.assertTrue((self.world.work / got["kept"]).exists())
        self.refused("not-found", self.lib.remove, "mine")

    def test_a_name_that_is_there(self):
        """It is not written over unless the request says so, and what is taken out is kept."""
        one, two = {"effect": data.key(data.STORM), "alias": "storm", "note": "good"}, {"effect": data.key(data.DUST)}
        self.lib.write({"name": "own", "title": "My set", "note": "mine", "items": [one, two]})
        with self.assertRaises(Refused) as e:
            self.lib.write({"name": "own", "title": "My set", "items": [two]})
        self.assertEqual((e.exception.status, e.exception.code), (409, "exists"))
        self.assertIn('"My set"', str(e.exception))
        self.assertEqual([i["alias"] for i in self.lib.read("own")["items"]], ["storm", ""])
        removed = lambda kind: sorted((self.world.work / "library" / kind / "removed").glob("own_*"))
        self.lib.write({"name": "own", "replace": True, "title": "Our set", "items": [one, two]})
        self.assertEqual(removed("collections"), [])                                 # nothing was taken out
        for _ in range(2):                                                           # twice in the same second
            self.lib.write({"name": "own", "replace": True, "items": [two]})
            self.lib.write({"name": "own", "add": True, "items": [one]})
        kept = [json.loads(p.read_text(encoding="utf-8")) for p in removed("collections")]
        self.assertEqual([(len(o["items"]), o["title"]) for o in kept], [(2, "Our set"), (2, "Our set")])
        self.lib.remove("own")
        for more in ("add", "replace"):                                              # a page that is still open does not bring it back
            self.refused("not-found", self.lib.write, {"name": "own", more: True, "items": [one]})
        self.lib.write_view({"name": "own", "address": "#q=a"})
        self.refused("exists", self.lib.write_view, {"name": "own", "address": "#q=b"})
        self.assertEqual([v["address"] for v in self.lib.views()], ["#q=a"])
        self.lib.remove_view("own")

    def test_changes_at_the_same_time(self):
        """Each is made, one after the other."""
        effects = [data.key(p) for p in (data.STORM, data.STRIKE, data.BLAST, data.DUST, data.ALONE, data.LOOP, data.HIDDEN, data.LOOSE)]
        self.lib.write({"name": "many", "items": []})
        with concurrent.futures.ThreadPoolExecutor(8) as ex:
            for turn in range(4):
                list(ex.map(lambda k: (self.lib.write({"name": "many", "add": True, "items": [{"effect": k}]}), self.lib.collections()), effects))
                self.assertEqual({i["key"] for i in self.lib.read("many")["items"]}, set(effects))
                self.lib.write({"name": "many", "replace": True, "items": []})
        self.assertEqual([p.name for p in (self.world.work / "library/collections").iterdir() if p.suffix != ".json"], ["removed"])
        self.lib.remove("many")

    def test_a_disk_that_is_full(self):
        self.lib.write({"name": "small", "items": []})
        with mock.patch.object(os, "replace", side_effect=OSError(28, "No space left on device")):
            self.refused("not-written", self.lib.write, {"name": "small", "add": True, "items": [{"effect": data.key(data.STORM)}]})
        self.assertEqual(self.lib.read("small")["items"], [])
        self.assertEqual(list((self.world.work / "library/collections").glob("*.part")), [])
        self.lib.remove("small")

    def test_names(self):
        for bad in ("con", "nul", "lpt1", "", "A", "1a", "a/b", "..", "a" * 49, "a\n", None, 5):
            self.refused("bad-name", self.lib.write, {"name": bad, "items": []})

    def test_a_file_somebody_changed(self):
        self.lib.write({"name": "other", "items": [{"effect": data.key(data.STORM)}, {"ability": data.ABILITY}]})
        file = self.world.work / "library/collections/other.json"
        good = json.loads(file.read_text(encoding="utf-8"))

        def with_(**change):
            o = json.loads(json.dumps(good))
            o["items"][0].update(change)
            file.write_text(json.dumps(o), encoding="utf-8")
        with_(sha256="0" * 64)
        self.assertEqual(self.lib.read("other")["items"][0]["state"], "changed")
        with_(path=data.FX + "gone.fxspec", key=data.key(data.FX + "gone.fxspec"))
        self.assertEqual(self.lib.read("other")["items"][0]["state"], "gone")
        with_(key="0" * 16)                                                          # key and path belong together
        self.refused("bad-collection", self.lib.read, "other")
        with_(type="thing")
        self.refused("bad-collection", self.lib.read, "other")
        file.write_text("{", encoding="utf-8")
        self.refused("bad-collection", self.lib.read, "other")
        self.assertTrue(next(x for x in self.lib.collections() if x["name"] == "other")["error"])
        self.lib.remove("other")

    def test_views(self):
        self.lib.write_view({"name": "look", "title": "A look", "address": "#area=effects&q=dark_blast"})
        self.assertEqual([(v["name"], v["address"]) for v in self.lib.views()], [("look", "#area=effects&q=dark_blast")])
        for bad in ("javascript:alert(1)", "http://evil.example/#", "", "#a b", '#"><script>', "#" + "x" * 2001, None):
            self.refused("bad-view", self.lib.write_view, {"name": "bad", "address": bad})
        (self.world.work / "library/views/evil.json").write_text(json.dumps({"format": "swfx-view", "address": "javascript:alert(1)"}), encoding="utf-8")
        self.assertEqual(len(self.lib.views()), 1)                                   # nor from a file
        self.lib.remove_view("look")
        self.assertEqual(self.lib.views(), [])


if __name__ == "__main__":
    unittest.main()
