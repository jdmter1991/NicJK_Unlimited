"""Drafts of .ability files. The keys and their rules come from the game's own source, which is read here as well."""
import glob
import os
import re
import unittest
from unittest import mock

import test_workspace_data as data
from swtorfx.workspace import Refused, config, draft

SOURCE = config.DEFAULTS["rules"]


def rules() -> draft.Rules:
    with open(SOURCE, encoding="utf-8", errors="replace") as f, open(SOURCE[:-2] + ".h", encoding="utf-8", errors="replace") as h:
        return draft.Rules(f.read(), h.read())


class TheFormat(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rules = rules()

    def wrong(self, text):
        return [what for _, what in draft.read(text, self.rules)[1]]

    def test_every_key_of_the_game_is_read(self):
        with open(SOURCE, encoding="utf-8", errors="replace") as f:
            table = draft._body(f.read(), "static const field_t fields[]")
        keys = re.findall(r'\{\s*"(\w+)"', table)
        self.assertGreater(len(keys), 40)
        self.assertEqual((list(self.rules.fields), self.rules.unread), (keys, 0))
        f = self.rules.fields
        self.assertEqual((f["damage"].type, f["damage"].rule, f["name"].type, f["kind"].type, f["users"].type), ("INT", True, "STRING", "NAME", "BITS"))
        self.assertIn("projectile", f["kind"].names)
        self.assertIn("impact", self.rules.slots)
        self.assertEqual(self.rules.marks[:3], ("src", "calc", "nicjk"))
        self.assertEqual(self.rules.unknown, "")                        # its rules for the values together are read too

    def test_a_new_key_is_known_at_once(self):
        r = draft.Rules('static const char *const newNames[] = { "a", "b" };\nstatic const field_t fields[] = {\n{ "shiny", FT_NAME, OFS( shiny ), 0, 0, newNames, FF_FIXED },\n'
                        '{ "glow_ms", FT_INT, OFS( glowMs ), 1, 50, NULL, FF_RULE },\n{ "part", FT_INT, OFS( part[2] ), 0, 9, NULL, 0 },\n{ "odd", FT_X( 5 ) },\n};', "")
        self.assertEqual((list(r.fields), r.unread, r.fields["shiny"].names), (["shiny", "glow_ms", "part"], 1, ("a", "b")))
        self.assertEqual((r.wrong(r.fields["shiny"], "b"), r.wrong(r.fields["shiny"], "c")), ("", "shiny cannot be 'c'"))
        self.assertEqual((r.wrong(r.fields["glow_ms"], "50"), r.wrong(r.fields["glow_ms"], "51")), ("", "glow_ms is 51, it must be from 1 to 50"))
        with self.assertRaises(Refused):
            draft.Rules("int main;", "")

    def test_a_new_word_in_a_visual(self):
        with open(SOURCE, encoding="utf-8", errors="replace") as f, open(SOURCE[:-2] + ".h", encoding="utf-8", errors="replace") as h:
            source, header = f.read(), h.read()
        look = "static void ParseVisual( parser_t *ps, const char *name )\n{"
        self.assertIn(look, source)
        r = draft.Rules(source.replace(look, look + '\n if ( !Q_stricmp( key, "glitter" ) ) {}'), header)
        self.assertEqual(draft.read("visual x\n{\nglitter much 5\n}\n", r)[1], [])
        self.assertIn("'glitter' in a visual", r.unchecked())
        self.assertIn("unknown key 'glitter'", self.wrong("visual x\n{\nglitter much 5\n}\n"))

    def test_the_hand_of_a_visual(self):
        self.assertEqual(self.wrong("visual x\n{\nhand left\n}\n"), [])
        self.assertIn("hand cannot be 'foot'", self.wrong("visual x\n{\nhand foot\n}\n"))

    def test_the_shipped_files_are_right(self):
        files = glob.glob(os.path.join(config.DEFAULTS["abilities_folder"], "*.ability"))
        self.assertGreaterEqual(len(files), 3)
        for f in files:
            with open(f, encoding="utf-8") as h:
                blocks, errors = draft.read(h.read(), self.rules)
            self.assertEqual(errors, [], f)
            for b in blocks:
                if b.type == "ability":
                    self.assertEqual(draft.check(b, self.rules), [], b.name)

    def test_what_the_game_refuses(self):
        a = lambda body: "ability x\n{\n" + body + "\n}\n"
        for text, said in ((a("damage 5"), "damage does not say where it comes from"), (a("damage 5.5 nicjk"), "needs a whole number"), (a("damage -1 nicjk"), "must be from"),
                           (a("nokey 1"), "unknown key 'nokey'"), (a("kind magic"), "kind cannot be 'magic'"), (a("kind instant src"), "'src' is too much"), (a('name "' + "n" * 60 + '"'), "is the most"),
                           (a('name "open\n'), "a quote does not end on its line"), ("ability x\n{\n", "the file ends inside"), ("ability X\n{\n}\n", "is no id"), ("thing x\n{\n}\n", "expected, not 'thing'"),
                           (a("") + a(""), "a second ability x"), (a("mode 3\n{\n}"), "mode is followed by"), (a("mode 1\n{\nname y\n}"), "name cannot be changed"), (a('source "a" 12b'), "source needs"),
                           ('visual x\n{\nnowhere "a"\n}\n', "unknown key 'nowhere'"), ('visual x\n{\ncaster "a" 70000\n}\n', "only a delay"), ("visual x\n{\nmoves fast\n}\n", "moves cannot be 'fast'"),
                           ("visual x\n{\nagain target 5\n}\n", "again"), ("visual x\n{\nagain hands 3000\n}\n", "again"), ("visual x\n{\nstop nowhere 3000\n}\n", "stop"), ("visual x\n{\nparam target A\n}\n", "param"), ("profile x\n{\nshut \"a\"\n}\n", "unknown key 'shut'"),
                           (a("damage \u0661\u0662 nicjk"), "needs a whole number"), ('visual x\n{\ncaster "a" \u0661\u0662\n}\n', "only a delay"), ("visual x\n{\nagain target \u0663000\n}\n", "again"),
                           ("damage 5 nicjk\n", "expected"), (a("}"), "expected")):
            got = self.wrong(text)
            self.assertTrue(any(said in g for g in got), (text, got))
        self.assertEqual(self.wrong('visual x\n{\ntarget "a" 100\nagain target 3000\nstop impact 500\nparam target SIZE "1 2"\nmoves both\n}\n'), [])
        self.assertEqual(self.wrong(a("damage 5 SRC:12 // why\n/* two\nlines */ kind instant\n mode 1 // closer\n{\n damage 7 calc }")), [])
        self.assertIn("larger than", self.wrong("// " + "x" * self.rules.file_size)[0])

    def test_a_new_rule_is_known_at_once(self):
        with open(SOURCE, encoding="utf-8", errors="replace") as f, open(SOURCE[:-2] + ".h", encoding="utf-8", errors="replace") as h:
            source, header = f.read(), h.read()
        first = '	if ( !d->name[0] )\n'
        self.assertIn(first, source.replace("\r", ""))
        text = 'ability x\n{\nname "Odd"\nkind instant\npower lightning\nusers "player"\nrange 300 nicjk\ndamage 7 nicjk\n}\n'
        for rule, said in (('if ( d->damage % 2 && Q_stricmp( d->name, "even" ) && (float)d->damage / 2 > 3.4f ) { ParseMsg( ps, qtrue, "%s: %d is odd", d->id, d->damage ); }', ["x: 7 is odd"]),
                           ('if ( d->damage / 2 != 3 || -7 / 2 != -3 || ( d->range > 5 ? d->heal : 1 ) ) ParseMsg( ps, qtrue, "no" ); else ParseMsg( ps, qfalse, "yes" );', [])):
            r = draft.Rules(source.replace("\r", "").replace(first, "\t" + rule + "\n" + first, 1), header)
            self.assertEqual((r.unknown, draft.check(draft.read(text, r)[0][0], r)), ("", said))
        r = draft.Rules(source.replace("\r", "").replace(first, "\twhile ( d->damage ) { d->damage--; }\n" + first, 1), header)
        self.assertIn("while", r.unknown)                               # it does not guess, and says so
        self.assertIn("whether the values fit together", " ".join(r.unchecked()))
        self.assertEqual(draft.check(draft.read(text, r)[0][0], r), [])

    def test_a_list_of_blows(self):
        for text, got in (("8@0", (1, 8)), ("8@0 14@1167  2@1217", (3, 24)), ("8@5", (0, 0)), ("8@0 9@49", (0, 0)), ("8", (0, 0)), ("0@0", (0, 0)), (" 8@0", (0, 0)), ("8@0 8@10001", (0, 0)),
                          (" ".join(f"1@{i * 50}" for i in range(9)), (0, 0))):
            self.assertEqual(draft._hits(text, 8), got, text)

    def test_values_that_do_not_go_together(self):
        def said(body):
            (b, *_), errors = draft.read("ability x\n{\n" + body + "\n}\n", self.rules)
            self.assertEqual(errors, [])
            return " ".join(draft.check(b, self.rules))
        good = 'name "x"\nkind instant\npower lightning\nusers "player"\nrange 300 nicjk'
        self.assertEqual(said(good), "")
        self.assertIn("no name", said(good.replace('name "x"\n', "")))
        self.assertIn("no users", said(good.replace('"player"', '"none"')))
        self.assertIn("no power", said(good.replace("power lightning\n", "")))
        self.assertIn("no range", said(good.replace("range 300 nicjk", "")))
        self.assertIn("no speed", said(good.replace("instant", "projectile")))
        self.assertIn("is no channel", said(good + "\ndamage_tick 5 nicjk"))
        self.assertIn("needs channel_ms", said(good.replace("instant", "channel")))
        self.assertIn("friend or heal an enemy", said(good + "\nheal 5 nicjk"))
        self.assertIn("friend or heal an enemy", said(good + "\nshield 5 nicjk\nshield_ms 500 nicjk"))
        over = good + "\nover_ms 6000 nicjk\nover_tick_ms 1000 nicjk\ndamage_over 2 nicjk"
        self.assertEqual(said(over), "")
        self.assertIn(f"with {self.rules.ticks} ticks at most", said(over.replace("1000", "50")))
        self.assertIn("belong together", said(over.replace("damage_over 2 nicjk", "")))
        self.assertIn("slow and slow_ms", said(good + "\nslow 50 nicjk"))
        self.assertIn("shield_lock_ms needs them", said(good + "\nshield_lock_ms 500 nicjk"))
        self.assertIn("range_min must be below", said(good + "\nrange_min 300 nicjk"))
        self.assertIn("charges need cooldown_ms", said(good + "\ncharges 2 nicjk"))
        self.assertEqual(said(good + "\ncharges 2 nicjk\ncooldown_ms 5000 nicjk"), "")
        self.assertIn("interrupt_ms", self.rules.hurts)
        self.assertIn("needs stun_ms or root_ms", said(good + "\nstatus_break_ms 500 nicjk"))
        self.assertEqual(said(good + "\nstatus_break_ms 500 nicjk\nstun_ms 900 nicjk"), "")
        self.assertIn("cannot have a cost", said('name "x"\nkind cinematic\nspeed 5 nicjk\ndamage 5 nicjk'))


class Drafts(data.Case):
    def make(self, record=data.ABILITY, id_="my_storm", **more):
        return draft.make(self.app.config, self.app.records, self.app.catalog, {"record": record, "id": id_, **more})

    def full(self):
        return {"values": {"power": ["lightning"], "users": ["player bot"], "damage": ["25", "nicjk", "as much as ours"], "cost": ["20", "nicjk"]}}

    def test_what_the_record_says_and_what_is_open(self):
        d = self.make()
        self.assertEqual((d["errors"], d["complete"]), ([], False))
        self.assertEqual({x["key"] for x in d["open"]}, {"power", "users", "cost", "damage"})
        v = {x["key"]: (x["value"], x["mark"]) for x in d["values"]}
        self.assertEqual((v["cast_ms"], v["recovery_ms"], v["cooldown_ms"], v["range"], v["speed"], v["arc"]),
                         (("400", f"src:{data.BIG + 10}"), ("600", "calc"), ("6000", "src"), ("930", "calc"), ("1550", "calc"), ("90", "src")))
        self.assertEqual((v["kind"], v["target"], v["radius"], v["max_targets"]), (("projectile", ""), ("enemy", ""), ("248", "calc"), ("8", "src")))
        self.assertIn(f'source\t\t\t"abl.sith_inquisitor.storm" {data.ABILITY}', d["text"])
        self.assertIn("DRAFT, not complete", d["text"])
        self.assertNotRegex(d["text"], r"(?m)^\tdamage")
        self.assertIn("never taken from the source", next(x["why"] for x in d["open"] if x["key"] == "damage"))
        self.assertEqual((d["visual"]["projectile"], d["visual"]["moves"]), ("cinematics/ex/cine_blast", "host"))

    def test_the_time_of_one_clip_and_its_name(self):
        """Not the earliest time of one weapon with the length of another."""
        v = {x["key"]: x for x in self.make(data.WEAPONS)["values"]}
        self.assertEqual((v["cast_ms"]["value"], v["recovery_ms"]["value"]), ("400", "500"))
        self.assertIn("in the clip bare (with any weapon but type 6, 8) at 0.4 s; in the clip cannon", v["cast_ms"]["why"])
        self.assertIn("the clip bare, 0.9 s long", v["recovery_ms"]["why"])
        self.assertNotIn("cast_ms", {x["key"] for x in self.make(data.DARK)["values"]})       # and none that nobody knows

    def test_an_effect_that_is_not_there(self):
        d = self.make(visual={"caster": "no/such/effect", "target": "test/alone"})
        self.assertEqual((d["errors"], d["warnings"]), ([], ["visual, caster: no/such/effect is no effect of the game's files"]))
        self.assertEqual(self.make()["warnings"], [f"visual, {s}: test/none is no effect of the game's files" for s in ("impact", "target")])       # nor when the record says so

    def test_a_target_rule_that_is_not_clear_stays_open(self):
        self.assertIn("target", {x["key"] for x in self.make(data.NPC_ONE)["open"]})

    def test_complete(self):
        d = self.make(**self.full())
        self.assertEqual((d["errors"], d["open"], d["complete"]), ([], [], True))
        blocks, errors = draft.read(d["text"], draft.Rules.of(self.app.config))
        self.assertEqual((errors, [(b.type, b.name) for b in blocks]), ([], [("ability", "my_storm"), ("visual", "my_storm")]))
        self.assertEqual((blocks[0].values["damage"], blocks[0].marks["damage"]), ("25", "nicjk"))
        self.assertIn("damage\t\t\t25\t\tnicjk\t// as much as ours", d["text"])

    def test_what_cannot_be(self):
        errors = lambda **v: " ".join(self.make(values=v)["errors"])
        self.assertIn("must be from", errors(arc=["400", "src"]))
        self.assertIn("does not say where", errors(damage=["5"]))
        self.assertIn("does not say where", errors(damage=["5", "src:1; x"]))
        self.assertIn("unknown key", errors(nokey=["5"]))
        self.assertIn("quote or a brace", errors(name=['x" } ability y {']))
        self.assertIn("cannot be", " ".join(self.make(visual={"caster": 'a" } x'})["errors"]))
        self.assertIn("cannot be", " ".join(self.make(visual={"nowhere": "a"})["errors"]))
        text = self.make(values={"damage": ["5", "nicjk", "one\ntwo */ three"]})["text"]
        self.assertIn("// one two * / three", text)                                  # a remark stays on its line
        for bad in ("", "X", "a b", "../x", "a" * 48, "a\n", "nul", "com1"):
            with self.assertRaises(Refused):
                self.make(id_=bad)
        self.assertIn("is taken: dark_blast.ability", " ".join(self.make(id_="dark_blast_npc")["errors"]))

    def test_saved_in_the_library_only(self):
        save = lambda **more: draft.save(self.app.config, self.app.records, self.app.catalog, {"record": data.ABILITY, "id": "kept", **more})
        folder = self.world.work / "library" / "drafts"
        self.assertEqual(save()["file"], "library/drafts/kept.ability.txt")
        self.assertEqual(save(**self.full())["file"], "library/drafts/kept.ability")
        self.assertEqual(sorted(p.name for p in folder.iterdir()), ["kept.ability", "removed"])
        self.assertEqual(len(list((folder / "removed").iterdir())), 1)               # the open one is kept
        with self.assertRaises(Refused):
            save(values={"arc": ["400", "src"]})
        with mock.patch.object(os, "replace", side_effect=OSError(28, "No space left on device")), self.assertRaises(Refused) as e:
            save(values={"name": ["Another"]})
        self.assertIn("No space left", str(e.exception))
        self.assertEqual(sorted(p.name for p in folder.iterdir()), ["kept.ability", "removed"])       # what was there is there, and nothing half written
        self.assertEqual((folder / "kept.ability").read_text(encoding="utf-8"), self.make(id_="kept", **self.full())["text"])


if __name__ == "__main__":
    unittest.main()
