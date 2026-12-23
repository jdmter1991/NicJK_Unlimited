"""From a record to what is seen when, on a made-up record."""
import json
import unittest
from unittest import mock

import test_workspace_data as data
from swtorfx.workspace import Refused, ability


class Ability(data.Case):
    def line(self, distance=1.0, number=data.ABILITY):
        return ability.timeline(self.app.records.read(number), self.app.catalog, distance)

    def steps(self, distance=1.0):
        return {s["stage"]: s for s in self.line(distance)["appearances"][0]["steps"]}

    def test_numbers_stay_exact(self):
        o = json.loads(json.dumps(self.line()))
        self.assertEqual((o["id"], o["appearances"][0]["id"]), (data.ABILITY, str(data.BIG + 10)))
        shared = next(f for f in o["facts"] if f[3] == "ablCooldownTimerSpecs")
        self.assertEqual(shared[1], [data.ABILITY, 5])
        self.assertEqual(o["more"], [["ablAppearanceSpec", "epp.made.cast"], ["somethingNew", data.ABILITY]])
        self.assertNotRegex(json.dumps(o), r"[^\"\d.]\d{16,}[^\"\d]")

    def test_times(self):
        s = self.steps(2.0)
        self.assertEqual((s[1]["at"], s[1]["sure"]), (0.0, True))
        self.assertEqual((s[2]["at"], s[2]["sure"]), (0.4, True))
        self.assertEqual(s[2]["why"], "note 12 (Damage) of the caster: in the clip made_up_cast at 0.4 s, again at 0.8 s")
        self.assertEqual((s[3]["at"], s[3]["sure"]), (0.8, False))                   # 0.4 + 2 units / 5 a second
        self.assertEqual(s[3]["conditions"], [["IfNotDeathBlow", ""]])
        self.assertEqual(s[4]["at"], 0.6)                                            # one unit before that
        self.assertEqual((s[5]["at"], s[5]["sure"]), (1.0, False))                   # guaranteed: at the end of the clip
        self.assertIsNone(s[6]["at"])
        self.assertEqual(s[6]["why"], "waits for note 4: the clip made_up_cast does not have it")
        self.assertEqual(s[7]["at"], 1.0)
        self.assertEqual((s[8]["at"], s[8]["why"]), (None, "never: nothing starts it"))
        self.assertIsNone(s[9]["at"])
        self.assertEqual(self.steps(0.5)[4]["at"], 0.4)                              # nearer than "near"
        self.assertEqual(self.steps(10)[3]["at"], 2.4)

    def test_a_clip_for_each_weapon(self):
        """The usual one counts, not the first note of any; the others are named, and the time is not sure."""
        s = {x["stage"]: x for x in self.line(number=data.WEAPONS)["appearances"][0]["steps"]}
        self.assertEqual((s[4]["at"], s[4]["sure"]), (0.4, False))
        self.assertEqual(s[4]["why"], "note 12 (Damage) of the caster: in the clip bare (with any weapon but type 6, 8) at 0.4 s; in the clip cannon (with weapon type 8) at 0.3 s; "
                                      "in the clip rifle (with weapon type 6) at 0.25 s")
        self.assertEqual((s[5]["at"], s[5]["sure"]), (0.5, False))                   # only one of them has it
        self.assertIn("the clip bare (with any weapon but type 6, 8) does not have it", s[5]["why"])
        # the same time with each of them is sure again
        look = json.loads(json.dumps(data.abilities()[data.WEAPONS]["appearances"][0]))
        for st in look["stages"][:3]:
            st["do"][0]["anim"]["timing"][0]["notes"] = [[0.4, 0, 12]]
        self.assertEqual(ability.note("animation note 12 of the caster", False, ability.clips(look))[::2], (0.4, True))

    def test_not_known_is_not_the_same_as_not_there(self):
        dark, = self.line(number=data.DARK, distance=2.0)["appearances"][:1]
        s = {x["stage"]: x for x in dark["steps"]}
        self.assertEqual({x["at"] for n, x in s.items() if n > 1}, {None})
        self.assertEqual([s[n]["why"] for n in (2, 3, 4, 5)], ["waits for note 12 (Damage): the time in the animation secret is not known", "when the projectile of stage 2 arrives; when that one starts is not known",
                                                              "only when the projectile finds nobody", "no projectile of this name flies"])
        still = self.line(number=data.DARK)["appearances"][1]["steps"][0]
        self.assertEqual((still["at"], still["why"]), (None, "waits for note 12 (Damage), but this appearance starts no animation of the caster"))

    def test_what_nobody_knows_is_said(self):
        self.assertEqual(self.line()["problems"], ["epp.made.cast, stage 9: nobody knows here when 'the moon is full' is", "epp.made.lost: not in the client's data"])

    def test_what_is_done(self):
        s = self.steps()
        clip, storm = s[1]["do"]
        self.assertEqual((clip["name"], clip["whose"], clip["length"], clip["also"]), ("made_up_cast", "caster", 1.0, 0))
        self.assertEqual((storm["path"], storm["effect"], storm["params"]), (data.STORM, data.key(data.STORM), [["@fxScale", "2"]]))
        shot = s[2]["do"][0]
        self.assertEqual((shot["what"], shot["effect"], shot["from"], shot["speed"]), ("projectile", data.key(data.BLAST), "LeftWrist", 5.0))
        self.assertIsNone(s[3]["do"][0]["effect"])                                   # not in the archives
        self.assertEqual(self.line()["appearances"][1]["steps"][0]["do"], [{"what": "sound", "events": ["Play_a", "Play_b"], "delay": 0.0, "caster": "", "target": ""}])

    def test_a_sound_does_not_hide_its_effect(self):
        what = lambda path, *data_, **more: ability._do({"action": "PlayFX", "params": {"DynamicData": list(data_)}, "fx": {"path": path}, **more}, self.app.catalog, mock.Mock())
        dummy = "/art/fx/fxspec/audio_ability_general_dummy.fxspec"
        with mock.patch.object(ability, "cat_item", lambda cat, db, path: {}):
            storm = what(data.STORM, "@audio", "Play_a,Stop_a", audio=["Play_a,Stop_a"])
            self.assertEqual((storm["what"], storm["path"], storm["params"]), ("effect", data.STORM, [["@audio", "Play_a,Stop_a"]]))
            said = what(dummy, "@audio", "Play_a,Stop_a", "@audiostartdelay", "0:00:01.200", audio=["Play_a,Stop_a"])
            self.assertEqual((said["what"], said["events"], said["delay"]), ("sound", ["Play_a", "Stop_a"], 1.2))
            self.assertEqual(what(dummy, "//@audio", "Play_b", "@audio", "Play_a", audio=["Play_b", "Play_a"])["events"], ["Play_a"])     # switched off
            self.assertEqual(what(dummy, "//@audio", "Play_b", audio=["Play_b"])["events"], [])

    def test_when_an_appearance_begins(self):
        a, b, c = self.line()["appearances"]
        self.assertEqual([(x["text"], x["at"], x["sure"]) for x in a["begins"]], [("with the ability", [0.0], True)])
        self.assertEqual([(x["text"], x["at"], x["sure"]) for x in b["begins"]], [("every 1 s for 3 s", [0.0, 1.0, 2.0, 3.0], False)])
        self.assertEqual((c["found"], c["begins"], c["steps"]), (False, [], []))

    def test_cost_rules_and_who_has_it(self):
        o = self.line()
        self.assertEqual([(c["what"], c["amount"], c["effect"]) for c in o["costs"]], [("Force", 20.0, "1")])
        facts = {f[3]: (f[1], f[2]) for f in o["facts"]}
        self.assertEqual((facts["ablCooldownTime"], facts["ablMaxRange"], facts["ablTargetRule"]), ((6.0, "s"), (3.0, "units"), ("tgtRuleAttackable", "")))
        self.assertEqual((o["who"]["packages"], o["who"]["groups"]), (["apc.sith_inquisitor.sorcerer.lightning"], [[10, "Sith Inquisitor", "words of a name"], [10, "Sorcerer", "record"], [11, "Lightning (Sorcerer)", "record"]]))
        self.assertEqual(o["same_name"], [{"id": data.SAME, "fqn": "abl.npc.ability.storm", "differs": ["cooldown 60.0"]}])
        self.assertEqual(self.line(number=data.SAME)["who"]["npcs"], {"total": 1, "rows": [("npc.ex.lord", "Lord Example")]})

    def test_a_record_is_read_once(self):
        calls = lambda: (self.world.work / "calls.txt").read_text().split().count(data.NPC_ONE)
        self.app.records.read(data.NPC_ONE)
        self.app.records.read(data.NPC_ONE)
        self.assertEqual(calls(), 1)
        self.app.records.read(data.NPC_ONE, True)
        self.assertEqual(calls(), 2)
        with mock.patch.object(self.app.catalog, "installed", lambda: "another build"):
            self.app.records.read(data.NPC_ONE)                                      # the game has been changed since
            self.app.records.read(data.NPC_ONE)
        self.assertEqual(calls(), 3)

    def test_programs_that_fail(self):
        with self.assertRaises(Refused) as e:
            self.app.records.read("77")
        self.assertEqual((e.exception.status, e.exception.code), (404, "no-ability"))
        for command, code in ((["python-that-is-not-there"], "ability-tool"), ([data.sys.executable, "-c", "print('oh')"], "ability-tool"), (None, "switched-off")):
            self.app.config.values["ability_tool"], old = command and {"command": command}, self.app.config.values["ability_tool"]
            with self.assertRaises(Refused) as e:
                self.app.records.read("78")
            self.app.config.values["ability_tool"] = old
            self.assertEqual((e.exception.status, e.exception.code), (503, code))
            self.assertNotIn(str(self.world.work), str(e.exception))


if __name__ == "__main__":
    unittest.main()
