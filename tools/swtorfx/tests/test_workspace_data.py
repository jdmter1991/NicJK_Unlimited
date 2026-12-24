"""A made-up world for the tests of the workspace: an index, private lists and a program for records, all in a temporary folder. No game data."""
import hashlib
import json
import pathlib
import sqlite3
import sys
import tempfile
import types
import unittest
import zlib
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from swtorfx import corpus, fxspec, graph, tor  # noqa: E402
from swtorfx.workspace import config, server  # noqa: E402

FX, PRT = "/art/fx/fxspec/", "/art/fx/particles/"
STORM, STRIKE, BLAST = FX + "abilities/sith_inquisitor/si_storm.fxspec", FX + "abilities/sith_inquisitor/si_strike.fxspec", FX + "cinematics/ex/cine_blast.fxspec"
DUST, ALONE, LOOP, HIDDEN, BROKEN, LOOSE = (FX + n + ".fxspec" for n in ("environments/ex/dust", "test/alone", "test/loop", "test/hidden", "test/broken", "my_loose"))
PARENT, SUB, BIT, BACK = (PRT + n + ".prt" for n in ("storm_parent", "storm_sub", "bit", "back"))
SPARK, GONE = "/art/fx/texture/spark.dds", "/art/fx/texture/gone.dds"
BIG = 16141076070064623904                              # more than a page's numbers can hold
ABILITY, SAME, NPC_ONE, LOST, WEAPONS, DARK = (str(BIG + n) for n in range(6))                 # (the catalogue does not know the last two)
BUILD = "made0000build000"


def key(path: str) -> str:
    return "%016x" % tor.key(path)


def item(name, resource="", owner="", **kw):
    f = {"_fxName": name, "_fxOwnerName": owner, "_fxWhenToStart": "ONFXSTART", "_fxStartFxName": "M", "_fxWhenToStop": "ONFXSTOP", "_fxStopFxName": "M", "_fxResourceName": resource, **kw}
    extra = f.pop("extra", "")
    return "<e>" + "".join(f"<f name='{k}'>{v}</f>" for k, v in f.items()) + extra + "</e>"


def effect(name="", **lists) -> bytes:
    body = "".join(f"<f name='{k}'>{''.join(v)}</f>" for k, v in lists.items())
    master = item("M")[3:-4]
    return (f"<nodeWClasses><classes><class>_FxSpec</class></classes><marshalData><node id='0'><f name='displayName'>{name}</f>"
            f"<f name='_fxMasterGroup'>{master}</f>{body}</node></marshalData></nodeWClasses>").encode("utf-8")


def particle(type_, **kw) -> bytes:
    return ("! Particle Specification, made up\nVersion=1\n[SETTINGS]\n" + "".join(f"\t.{k}={v}\n" for k, v in {"Name": "made_up", "ParticleType": type_, **kw}.items())).encode()


FILES = {
    STORM: effect("si_storm", _fxEmitterList=[item("sky", "storm_parent.prt", _fxAttachBone="vfx_aim01", _fxAttachTo="CASTER", _fxCheckDynData="true", extra="<f name='_fxStartIF'><k>TRAILS</k><e>TRUE</e></f>")],
                  _fxLightList=[item("lamp", "\\engine\\light.lit")], _fx3DSoundList=[item("roar", "Play_made_up_roar")]),
    STRIKE: effect("si_strike", _fxEmitterList=[item("one", "bit.prt"), item("two", "bit.prt"), item("three", "/art/fx/particles/lost.prt")],
                   _fxLightningList=[item("arc", _fxTextureName="/art/fx/texture/gone.dds")]),
    BLAST: effect("some_other_name", _fxEmitterList=[item("e", PRT + "bit.prt", _fxAttachBone="vfx_aim01")]),
    DUST: effect("dust", _fxEmitterList=[item("e", "bit.prt", _fxAttachBone="vfx_floor")]),
    ALONE: effect("alone", _fxSoundList=[item("s", "horn.wav")]),
    LOOP: effect("loop", _fxEmitterList=[item("e", "back.prt")]),
    HIDDEN: effect("hidden_one", _fxEmitterList=[item("e", "bit.prt")]),
    BROKEN: b"<nodeWClasses><classes><class>_FxSpec</class></classes><marshalData><node id='0'><f name='x'>",
    PARENT: particle("BASIC_EMITTER", EmitSpec=SUB),
    SUB: particle("FXSPEC", EmitFXSpec="abilities\\sith_inquisitor\\si_strike.fxspec"),
    BIT: particle("BILLBOARD_POINT", TextureName="\\art\\fx\\texture\\spark.tga"),
    BACK: particle("FXSPEC", EmitFXSpec="test/loop"),
}
THERE = {*FILES, SPARK}


def abilities():
    cast = {"action": "PlayFX", "params": {"fxCaster": "Caster", "fxTarget": "Caster", "IsLooping": False, "DynamicData": ["@fxScale", "2"]}, "fx": {"path": STORM, "found": True}}
    play = lambda name, *timing, **kw: {"action": "PlayAnim", "params": {"CasterAnim": name}, "anim": {"loops": False, "timing": list(timing), **kw}}
    timing = lambda clip, length, *notes, weapons=(): {"clip": clip, "length": length, "notes": [[at, 0.1, n] for at, n in notes], "weapons": list(weapons)}
    clip = play("made_up_cast", timing("made_up_cast", 1.0, (0.4, 12), (0.8, 12)))
    shot = {"action": "SpawnProjectile", "params": {"ProjectileName": "ball", "Speed": 5.0, "FromBone": "LeftWrist", "ToBone": "vfx_aim01", "NearDistance": 1.0}, "fx": {"path": BLAST, "found": True}}
    hit = {"action": "PlayFX", "params": {"fxCaster": "Target", "fxTarget": "Target"}, "fx": {"path": FX + "test/none.fxspec", "found": False}}
    stage = lambda n, when, do, at=(), sure=False, conditions=(): {"stage": n, "when": list(when), "guaranteed": sure, "repeatable": False, "conditions": list(conditions), "do": list(do), **({} if at is None else {"at": list(at)})}
    looks = [{"fqn": "epp.made.cast", "id": BIG + 10, "found": True, "attached_to": [], "stages": [
        stage(1, ["start"], [clip, cast], None, sure=True), stage(2, ["animation note 12 (Damage) of the caster"], [shot], [0.4, 0.8]),
        stage(3, ["projectile 'ball' hits"], [hit], conditions=[["IfNotDeathBlow", {}]]), stage(4, ["projectile 'ball' is near"], [hit]),
        stage(5, ["animation note 3 of the caster"], [cast], [], sure=True), stage(6, ["animation note 4 of the caster"], [cast], []),
        stage(7, ["the appearance ends"], [hit]), stage(8, ["never: marked as triggered, no trigger"], [hit]), stage(9, ["the moon is full"], [hit])]},
        {"fqn": "epp.made.tick", "id": BIG + 11, "found": True, "stages": [stage(1, ["start"], [{"action": "PlaySound", "params": {}, "audio": ["Play_a, Play_b"]}])]},
        {"fqn": "epp.made.lost", "id": BIG + 12, "found": False}]
    # the same note comes at another time with each weapon; "at" is all of them together, as the program for records gives it
    saw = lambda what, *types: [[what, {"Actor": "Caster", "WeaponTypes": list(types)}]]
    weapons = [{"fqn": "epp.made.weapons", "id": BIG + 14, "found": True, "stages": [
        stage(1, ["start"], [play("cannon", timing("cannon", 0.75, (0.3, 12)))], conditions=saw("IfWeaponType", 8)), stage(2, ["start"], [play("rifle", timing("rifle", 0.7, (0.25, 12), (0.5, 5)))], conditions=saw("IfWeaponType", 6)),
        stage(3, ["start"], [play("bare", timing("bare", 0.9, (0.4, 12)))], conditions=saw("IfNotWeaponType", 6, 8)), stage(4, ["animation note 12 (Damage) of the caster"], [cast], [0.25, 0.3, 0.4]),
        stage(5, ["animation note 5 of the caster"], [cast], [0.5])]}]
    # an animation whose times nobody has: there is no "at" at all
    dark = [{"fqn": "epp.made.dark", "id": BIG + 15, "found": True, "stages": [
        stage(1, ["start"], [play("secret")]), stage(2, ["animation note 12 (Damage) of the caster"], [shot], None, sure=True), stage(3, ["projectile 'ball' hits"], [hit], None),
        stage(4, ["projectile 'ball' times out"], [hit], None), stage(5, ["projectile 'other' hits"], [hit], None)]},
        {"fqn": "epp.made.still", "id": BIG + 16, "found": True, "stages": [stage(1, ["animation note 12 (Damage) of the caster"], [cast], None)]}]
    sub = lambda n, actions=(), triggers=(), conditions=(), over=(): {"n": n, "Initializers": [], "Triggers": list(triggers), "TargetOverrides": list(over), "Actions": list(actions), "Conditions": list(conditions), "Logic": []}
    effects = [
        {"id": BIG + 20, "fqn": "abl.x/1", "number": 1, "tick_s": 1.0, "duration_s": 3.0, "epp_details": [{"sub": 1, "epp": "epp.made.cast"}, {"sub": 2, "epp": "epp.made.tick"}], "sub": [
            sub(1, [["SpendForce", {"Amount": 20.0}], ["CallEffect", {"EffectNumber": 2}]]), sub(2, [], [["OnTick", {}]])]},
        {"id": BIG + 21, "fqn": "abl.x/2", "number": 2, "epp_details": [], "sub": [
            sub(1, [["SpellDamage", {"Coefficient": 1.5, "StandardHealthPercentMin": 0.01, "StandardHealthPercentMax": 0.05}]], [["OnTravelComplete", {}]], [["IfCalledByEffect", {}]], [["AoeSphere", {"Radius": 0.8, "MaxTargets": 8}]])]}]
    record = lambda id_, fqn, **fields: {"id": id_, "hex": "", "fqn": fqn, "build": "made up", "name": "Made Storm", "description": "Text of nobody.", "used_by": [], "tokens": [], "effects": effects,
                                         "appearances": looks, "fields": {"ablCooldownTime": 6.0, "ablMaxRange": 3.0, "ablTargetRule": "tgtRuleAttackable", "ablTargetArc": 90.0, "ablAppearanceSpec": "epp.made.cast",
                                                                          "ablCooldownTimerSpecs": [BIG, 5], "somethingNew": BIG, **fields}}
    return {WEAPONS: {**record(BIG + 4, "abl.made.weapons", ablAppearanceSpec="epp.made.weapons"), "effects": [], "appearances": weapons},
            DARK: {**record(BIG + 5, "abl.made.dark", ablAppearanceSpec="epp.made.dark"), "effects": [], "appearances": dark}, ABILITY: record(BIG, "abl.sith_inquisitor.storm"), SAME: record(BIG + 1, "abl.npc.ability.storm", ablCooldownTime=60.0), NPC_ONE: record(BIG + 2, "abl.ex.boss.dust", ablTargetRule="tgtRuleGround")}


def lines():
    storm = {"t": "abl", "id": ABILITY, "fqn": "abl.sith_inquisitor.storm", "name": "Made Storm", "cooldown": 6.0, "range": 3.0, "target": "tgtRuleAttackable", "epp": ["epp.made.cast", "epp.made.tick", "epp.made.lost"]}
    return [{"t": "meta", "format": 1, "build": "made up"},
            {"t": "epp", "id": str(BIG + 10), "fqn": "epp.made.cast", "fx": [[1, "abilities/sith_inquisitor/si_storm"]], "proj": [[2, "cinematics/ex/cine_blast", "ball", "LeftWrist", 5.0]],
             "anim": [[1, "made_up_cast", ""]], "snd": [[1, "Play_a"]]},
            {"t": "epp", "id": str(BIG + 12), "fqn": "epp.made.lost", "fx": [[1, "test/never_there"]]},
            {"t": "epp", "id": str(BIG + 11), "fqn": "epp.made.tick", "snd": [[1, "Play_b"]]},
            {"t": "epp", "id": str(BIG + 13), "fqn": "epp.made.nobody", "fx": [[1, "test/loop"]]},
            storm, {**storm, "id": SAME, "fqn": "abl.npc.ability.storm", "cooldown": 60.0},
            {"t": "abl", "id": NPC_ONE, "fqn": "abl.ex.boss.dust", "name": "", "epp": [], "fx": ["environments/ex/dust"]},
            {"t": "abl", "id": LOST, "fqn": "abl.ex.nothing", "name": "Nothing", "epp": [], "gone": ["epp.made.gone"]},
            {"t": "pack", "id": "1", "fqn": "apc.sith_inquisitor.sorcerer.lightning", "abl": [ABILITY], "npc": []},
            {"t": "pack", "id": "2", "fqn": "apn.ex.boss_lord", "abl": [SAME, NPC_ONE], "npc": [["npc.ex.lord", "Lord Example"]]},
            {"t": "pack", "id": "3", "fqn": "apc.companion.ex", "abl": [SAME], "npc": []}]


def make_index(file: pathlib.Path):
    """What corpus.build makes, from FILES. HIDDEN stands in it without its path."""
    with mock.patch.object(corpus.tor, "read_slot", lambda f, s, accept=None: FILES[s.path]), mock.patch.dict(corpus._FILES, {"made.tor": object()}):
        names = {key(p): p for p in FILES if p != HIDDEN}
        _, got = corpus._work("", [types.SimpleNamespace(key=tor.key(p), archive="made.tor", path=p) for p in FILES], names, float("inf"), True)
    db = sqlite3.connect(file)
    db.executescript(corpus.SCHEMA + corpus.INDEXES)
    for table in ("file", "spec", "part", "prt", "diag", "blob"):
        if got[table]:
            db.executemany(f"INSERT INTO {table} VALUES({','.join('?' * len(got[table][0]))})", got[table])
    for k, field, original, target, _, rule in got["link"]:
        whole = target and target.startswith("/")
        db.execute("INSERT INTO link VALUES(?,?,?,?,?,?,?)", (k, field, original, target, key(target) if whole else None, rule, int(target in THERE) if whole else None))
    db.execute("INSERT INTO meta VALUES('build', ?)", (BUILD,))
    db.commit()
    db.close()


class World:
    """The folder with workspace.json and what it names."""

    def __init__(self, **more):
        self.temp = tempfile.TemporaryDirectory()
        self.work = w = pathlib.Path(self.temp.name) / "private work"
        for d in ("logs", "maps/projects/tomb/extract", "loose", "cache"):
            (w / d).mkdir(parents=True)
        make_index(w / "fx.sqlite")
        with sqlite3.connect(w / "compiled.sqlite") as db:
            db.execute("CREATE TABLE g(key TEXT PRIMARY KEY, path TEXT, text BLOB, size INT, ok INT, error TEXT)")
            db.execute("CREATE TABLE problem(key TEXT, code TEXT, node INT, field TEXT, value TEXT)")
            for p in (STORM, STRIKE, BLAST, DUST, ALONE, LOOP, HIDDEN):
                t = graph.to_text(graph.build(fxspec.FxSpec(FILES[p], p)))
                db.execute("INSERT INTO g VALUES(?,?,?,?,1,NULL)", (key(p), p, zlib.compress(t), len(t)))
            db.execute("INSERT INTO problem VALUES(?,'bad-time',1,'_fxTimeOut','soon')", (key(DUST),))
        db.close()
        head = "key path sprites strips meshes lamps points wild dropped frames done size ms".split()
        rows = [[key(STORM), STORM, 5, 0, 0, 1, 0, 0, 0, 9, 1, 1, 1], [key(ALONE), ALONE, 0, 0, 0, 0, 0, 0, 0, 9, 1, 1, 1], [key(DUST), DUST, 9, 0, 0, 0, 0, 0, 7, 9, 1, 1, 1],
                [key(LOOP), LOOP, 0, 0, 0, 0, 0, 0, 0, 9, 1, 1, 1]]
        (w / "logs/draw1_0.tsv").write_text("\n".join("\t".join(map(str, r)) for r in [head, *rows]) + "\n", encoding="utf-8")
        (w / "logs/draw1_0.tsv.problems").write_text(f"{DUST}: value: _fxScale nonsense\n", encoding="utf-8")
        (w / "abilities.jsonl").write_text("".join(json.dumps(o) + "\n" for o in lines()), encoding="utf-8")
        (w / "styles.json").write_text(json.dumps({"styles": [{"style": "sorcerer", "name": "Sorcerer", "disciplines": [{"name": "Lightning", "package_fqn": "apc.sith_inquisitor.sorcerer.lightning"}]}]}), encoding="utf-8")
        (w / "users.tsv").write_text("hash\tpath\tin_names_txt\tscene_or_script_callers\tobject_classes\tobject_examples\n"
                                     f"{key(BLAST)}\t{BLAST}\t1\tcnv.ex.talk;stg.ex.stage\tdynPlaceable=2;\tdyn.ex.crate\n", encoding="utf-8")
        (w / "maps/projects/tomb.json").write_text(json.dumps({"title": "Old Tomb"}), encoding="utf-8")
        (w / "maps/projects/tomb/extract/effects.json").write_text(json.dumps([{"path": DUST}, {"path": DUST}, {"path": HIDDEN}]), encoding="utf-8")
        (w / "loose/my_loose.fxspec").write_bytes(effect("made by hand", _fxEmitterList=[item("e", "bit.prt")]))
        (w / "records.json").write_text(json.dumps(abilities()), encoding="utf-8")
        (w / "tool.py").write_text("import json, sys\nr = json.load(open('records.json', encoding='utf-8')).get(sys.argv[1])\nopen('calls.txt', 'a').write(sys.argv[1] + '\\n')\n"
                                   "print(json.dumps([r] if r else []))\n", encoding="utf-8")
        self.values = {"format": 1, "index": "fx.sqlite", "problems": "compiled.sqlite", "draws": ["logs/draw1_*.tsv"], "abilities": "abilities.jsonl", "styles": "styles.json", "users": "users.tsv",
                       "maps": ["maps/projects"], "loose": ["loose"], "ability_tool": {"cwd": ".", "command": [sys.executable, "tool.py", "{id}"]}, **more}
        self.save()

    def save(self, **more):
        self.values.update(more)
        (self.work / config.FILE).write_text(json.dumps(self.values), encoding="utf-8")

    def config(self) -> config.Config:
        return config.Config(str(self.work))

    def app(self, build=True) -> server.App:
        app = server.App(str(self.work))
        if build:
            app.catalog.build(Quiet())
        return app

    def close(self):
        self.temp.cleanup()


class Quiet:
    """A job for work that a test does itself."""

    def progress(self, text, part=None):
        pass


class Case(unittest.TestCase):
    """Tests that only look at the world: it is made once for all of them."""
    more = {}

    @classmethod
    def setUpClass(cls):
        cls.world = World(**cls.more)
        cls.change()
        cls.app = cls.world.app()

    @classmethod
    def change(cls):
        """What is different in the files of this world."""

    @classmethod
    def tearDownClass(cls):
        cls.app.close()
        cls.world.close()
