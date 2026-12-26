"""Build the offline comparison with the existing scene and View code."""
import argparse
import base64
import csv
import json
import math
from pathlib import Path
import zlib
import zipfile

import numpy as np

from . import ghoul2, ja, ja_blend, ja_emitter, ja_joints, ja_mesh, ja_paths, ja_rank, ja_select, scene
from .audit_md import frames, valid
from .game import Game
from .ja_library import Assembler, FORMAT, Inputs, LIBRARY, SWING, arm_flags, as_json, bundle, sha
from .ja_audit import inspect_pose

STYLES = {
    2: ("Yellow", "SS_MEDIUM", "Medium", "anakin"),
    5: ("Tavion", "SS_TAVION", "Tavion", "yoda_people"),
    1: ("Blue", "SS_FAST", "Fast", "dooku"),
    3: ("Red", "SS_STRONG", "Strong", "vader"),
    4: ("Desann", "SS_DESANN", "Desann", "brute"),
}
DIRECTIONS = {
    "T__B_": "Overhead cut straight down",
    "TR_BL": "Upper right to lower left",
    "_R__L": "Horizontal right to left",
    "BR_TL": "Lower right to upper left",
    "BL_TR": "Lower left to upper right",
    "_L__R": "Horizontal left to right",
    "TL_BR": "Upper left to lower right",
}
CHARACTERS = {
    "anakin": "Anakin Skywalker", "obi": "Obi-Wan Kenobi", "obiold": "Obi-Wan Kenobi (older)",
    "mace": "Mace Windu", "yoda": "Yoda", "yoda_people": "Yoda", "dooku": "Count Dooku",
    "vader": "Darth Vader", "jedib": "Jedi Brute", "jedik": "Jedi Knight", "knight": "Jedi Knight",
    "brute": "Jedi Brute", "cin": "Cin Drallig", "serra": "Serra Keto",
}
PROPOSE = "Recommended replacement"
OPTION = "Alternative replacement"
KEEP = "Keep vanilla"
REVISE = "Requires further correction"
PENDING = "Awaiting user decision"

# Order is intentional. The first entry is for comparison, never consent.
CHOICES = {
    2: {
        "T__B_": (PROPOSE, "Anakin follows the overhead line with both hands on the hilt for most of the cut. The Knight has a shorter, tighter finish.",
                  "anakin_atkdf_so", "jedik_atk_fe_v2"),
        "TR_BL": (OPTION, "Mace stays closer to the descending line through the lead shoulder. The Knight offers a deeper cut with both hands. Check the transition into the horizontal sweep.",
                  "mace_atk_so", "jedik_atk_so"),
        "_R__L": (PROPOSE, "Obi-Wan's two-handed sweep fits the original beat with little retiming. The alternative isolates one pass from a longer clearing move.",
                  "obi_atk_sl2", "obi_atk_focus_clear_hit2"),
        "BR_TL": (OPTION, "Anakin lifts with both hands and stays close to the JA grip. Mace reaches farther forward. Both keep two JA keys at each end. Compare the next overhead before deciding.",
                  "anakin_atk_sse2", "mace_atk_sfo"),
        "BL_TR": (OPTION, "Mace's rising cut keeps the grip farther forward. Obi-Wan brings it closer to the face. Both studies retain the first and last two JA keys. Check the measured contact before selecting either.",
                  "mace_atk_sfe", "obi_atk_fl"),
        "_L__R": (PROPOSE, "A single Dooku sweep stays close to the horizontal JA path. Obi-Wan offers a more supported follow-through.",
                  "dooku_atk_so", "obi_atk_se3"),
        "TL_BR": (OPTION, "Mace keeps both hands on the hilt for this descending strike. Dooku's shorter gesture frees the left hand. Watch how it rejoins the two-handed JA return.",
                  "mace_atk_fo", "dooku_atk_fe"),
    },
    5: {
        "T__B_": (KEEP, "No grounded Yoda passage survived the vertical and foot-contact checks. Keep the JA overhead."),
        "TR_BL": (REVISE, "The opening of Yoda's fast cut points the right way, but the reach changes sharply on the way back to the JA pose.", "yoda_atk_fo"),
        "_R__L": (OPTION, "This grounded passage preserves the quick wrist change. Inspect its wider reach on the human skeleton.", "yoda_atk_so3"),
        "BR_TL": (KEEP, "The closest grounded Yoda cut swings too far from the original rising arc.", "yoda_atk_so3"),
        "BL_TR": (KEEP, "The closest Yoda rises leave the ground. Keep the feet and the original attack together."),
        "_L__R": (PROPOSE, "The short passage before takeoff gives Tavion a compact cross-body stroke. It ends before the jump.", "yoda_atk_fo"),
        "TL_BR": (KEEP, "The sampled Yoda descent passes too far from the expected contact line.", "yoda_atk_so1"),
    },
    1: {
        "TR_BL": (OPTION, "A short, one-pass Dooku diagonal with little overshoot. Check the return to fast guard.", "dooku_atk_se2"),
        "_L__R": (OPTION, "The compact middle of Dooku's sweep fits a short blue chain. Compare it with the longer yellow treatment.", "dooku_atk_so", "dooku_atk_focus_whirlwind"),
        "TL_BR": (PROPOSE, "One quick Dooku cut with a close blade path and little change of direction. It does not import the surrounding combo.", "dooku_atk_sse", "dooku_atk_fe"),
    },
    3: {
        "T__B_": (OPTION, "Vader carries the saber through the long red wind-up. The revised grip clears the waist flap and reaches farther. Compare the remaining shortfall against stock.", "vader_atk_se"),
        "_R__L": (OPTION, "Mace swings one-handed. The grip follows the JA palm through the center. Check the hilt by the forearm and the weight of the swing at the red cadence.", "mace_atk_fl"),
        "BL_TR": (OPTION, "The Knight's rising cut stays close to the intended line. Compare the weight of the last wrist turn with the original red attack.", "jedik_atk_fo"),
    },
    4: {
        "T__B_": (PROPOSE, "Mace's two-handed drop is compact enough for Desann's distinct start. The Vader passage is shorter than his red-style treatment.", "mace_atk_sso", "vader_atk_se"),
        "_L__R": (OPTION, "Mace offers a small dip in the sweep. The first Brute fit intersected all six bodies. The updated Brute passage remains here for diagnosis.", "mace_atk_sfl", "jedib_atk_fo"),
    },
}


# These are per-passage development settings, never approvals. Fractions
# describe how much the JA blade line, hand position and forward contact
# guide the fit. Use the paired arm limit on new corrections. Preserve the
# already-tested left descent and short Tavion pass for comparison.
def fit(spine, head, depth, forward, *, anchor=False, stock_grip=False, limit_bend=True):
    return dict(spine=spine, guide=(head, depth), forward=forward,
                anchor=anchor, stock_grip=stock_grip, limit_bend=limit_bend)


FIT = {
    ("BOTH_A2_T__B_", "anakin_atkdf_so"): fit("pelvis", .50, .25, .50, anchor=True, stock_grip=True),
    ("BOTH_A2_T__B_", "jedik_atk_fe_v2"): fit("stance", .50, .25, .50, anchor=True),
    ("BOTH_A2_TR_BL", "mace_atk_so"): fit("stance", .50, .25, .50, anchor=True),
    ("BOTH_A2_TR_BL", "jedik_atk_so"): fit("stance", .50, .25, .50, anchor=True),
    ("BOTH_A2__R__L", "obi_atk_sl2"): fit("stance", .50, .25, .50, anchor=True, stock_grip=True),
    ("BOTH_A2__R__L", "obi_atk_focus_clear_hit2"): fit("stance", .50, .25, .50, anchor=True),
    ("BOTH_A2_BR_TL", "mace_atk_sfo"): fit("stance", .50, .50, 0., anchor=True),
    ("BOTH_A2_BR_TL", "anakin_atk_sse2"): fit("stance", .50, .50, .50, anchor=True, stock_grip=True),
    ("BOTH_A2_BL_TR", "mace_atk_sfe"): fit("pelvis", .50, .25, .50, anchor=True),
    ("BOTH_A2_BL_TR", "obi_atk_fl"): fit("pelvis", .50, .25, .75, anchor=True),
    ("BOTH_A2__L__R", "dooku_atk_so"): fit("stance", .50, .25, .50, anchor=True),
    ("BOTH_A2__L__R", "obi_atk_se3"): fit("stance", .50, .25, .50, anchor=True, stock_grip=True),
    ("BOTH_A2_TL_BR", "mace_atk_fo"): fit("pelvis", .50, .50, 0., limit_bend=False),
    ("BOTH_A2_TL_BR", "dooku_atk_fe"): fit("pelvis", .50, .50, .50, anchor=True),
    ("BOTH_A5__R__L", "yoda_atk_so3"): fit("pelvis", .50, .50, .50),
    ("BOTH_A5__L__R", "yoda_atk_fo"): fit("pelvis", .50, .25, 0., limit_bend=False),
    ("BOTH_A3__R__L", "mace_atk_fl"): fit("stance", .50, .25, .50, stock_grip=True),
    ("BOTH_A3_T__B_", "vader_atk_se"): fit("stance", .50, .50, .80, anchor=True, stock_grip=True),
    ("BOTH_A3_BL_TR", "jedik_atk_fo"): fit("pelvis", .50, .25, .50, anchor=True, stock_grip=True),
    ("BOTH_A1_TR_BL", "dooku_atk_se2"): fit("stance", .50, .25, .50),
    ("BOTH_A1__L__R", "dooku_atk_focus_whirlwind"): fit("stance", .50, .25, .50),
    ("BOTH_A1_TL_BR", "dooku_atk_sse"): fit("pelvis", .50, .25, .50),
    ("BOTH_A1_TL_BR", "dooku_atk_fe"): fit("stance", .50, .25, .50),
    ("BOTH_A4_T__B_", "mace_atk_sso"): fit("stance", .50, .25, .50),
    ("BOTH_A4_T__B_", "vader_atk_se"): fit("stance", .50, .25, .50),
    ("BOTH_A4__L__R", "mace_atk_sfl"): fit("pelvis", .50, .25, .50),
}


def chain(style, direction, follow):
    """BG saberMoveData and transitionMove, when a chain is permitted.

    Q_B has no transition clips of its own. Its row uses BR as the
    origin except for a BR destination, which uses the BL-to-BR move.
    Consecutive strokes sharing a quadrant need no transition.
    """
    if direction not in DIRECTIONS or follow not in DIRECTIONS:
        raise ValueError("Invalid JA quadrant")
    start, end = direction[:2], direction[3:]
    target = follow[:2]
    ready = ja_blend.STANCES[style]
    stance = style if style in (6, 7) else 1
    path = [ready, f"BOTH_S{style}_S{stance}_{start}", f"BOTH_A{style}_{direction}"]
    if end != target:
        if end == "B_":
            end = "BL" if target == "BR" else "BR"
        path.append(f"BOTH_T{style}_{end}_{target}")
    path += [f"BOTH_A{style}_{follow}", f"BOTH_R{style}_{follow[3:]}_S{stance}", ready]
    return path


def chain_angle(direction, follow):
    """JA saberMoveTransitionAngle, including the authored 215 and Q_B row."""
    if direction not in DIRECTIONS or follow not in DIRECTIONS:
        raise ValueError("Invalid JA quadrant")
    quads = ("BR", "_R", "TR", "T_", "TL", "_L", "BL", "B_")
    end = quads.index(direction[3:])
    steps = abs(end - quads.index(follow[:2]))
    if end == 7:
        steps = min(steps, 8 - steps)
    return 215 if steps == 5 else 45 * steps


def paths(style, direction):
    """Fresh, uninterrupted JA two-cut input on foot. Excludes JK2 swings."""
    ready = ja_blend.STANCES[style]
    begin, end = direction[:2], direction[3:]
    swing = "BOTH_A%d_%s" % (style, direction)
    stance = style if style in (6, 7) else 1
    start = f"BOTH_S{style}_S{stance}_{begin}"
    finish = f"BOTH_R{style}_{end}_S{stance}"
    flow = [ready, start, swing, finish, ready]
    angles = {suffix: chain_angle(direction, suffix) for suffix in DIRECTIONS}
    # PM_SaberKataDone at attack count 1. Strong must preserve momentum.
    choices = {suffix: flow if style == 3 and not 135 <= angle <= 215 else chain(style, direction, suffix)
               for suffix, angle in angles.items()}
    combo = chain(style, "TL_BR", "T__B_") if direction == "T__B_" else choices["T__B_"]
    if combo == flow:
        combo = next(route for route in choices.values() if route != flow)
    return dict(cut=[swing], flow=flow, combo=combo, choices=choices, angles=angles)


def timing(spec, name, style):
    """Stock JA saber timers for starts, cuts, transitions and recoveries.

    BG_SaberMoveTime and saberMoveData use AFLAG_FINISH (HOLD) for
    returns. Only HOLDLESS actions drop the final key and one millisecond.
    Use the original count even when a joined pack draws extra poses.
    """
    step = math.ceil(1000 / abs(spec[3]))
    if name.startswith(f"BOTH_R{style}_"):
        return max(1, spec[1] * step)
    duration = (spec[1] - 1) * step
    if name.startswith(f"BOTH_T{style}_") and style in (1, 3):
        speed = 1.5 if style == 1 else .75
        duration += int(duration - duration * speed)
    return duration - 1 if duration > 1 else step


def encode(data):
    return base64.b64encode(zlib.compress(data, 6)).decode()


def verify_attachment(glm, saber):
    """Only reuse the emitter if skinning the actual grip gives the same pose."""
    if glm.skeleton != "models/players/_humanoid/_humanoid" or glm.bone_count != 53:
        raise ValueError("The comparison requires the JA humanoid")
    tag = ja_emitter.tag(glm, "*r_hand")
    if (np.any(tag.bones[:, 0] != saber.bone) or not np.all(tag.weights[:, 0] == 1)
            or not np.array_equal(tag.places, saber.points)):
        raise ValueError("A different hand attachment needs its own emitter samples")


def stock_model(base, humanoid, saber=None, *, character="kyle"):
    if character not in ja_mesh.MODELS:
        raise ValueError("Use a model included in the JA body checks")
    folder = f"models/players/{character}/"
    glm = ghoul2.ModelFile(base.read(folder + "model.glm"))
    parts = []
    for name, texture, mask, mesh in scene.skin_of(glm, base.text(folder + "model_default.skin"), {}):
        if texture.strip().lower() in ("*off", "*off*"):
            continue
        # The Jedi torso has a one-triangle cap with no diffuse picture.
        # Keep the same triangles that participate in the geometric checks.
        if len(mesh.triangles) == 1 and texture == "models/players/stormtrooper/caps.tga":
            texture = None
        parts.append((name, texture, mask, mesh))
    if saber is not None:
        verify_attachment(glm, saber)
        parts.extend(saber.parts)
    textures = {}
    for _, name, _, _ in parts:
        if not name or name in textures:
            continue
        path = name.rsplit(".", 1)[0] + ".jpg"
        textures[name] = "data:image/jpeg;base64," + base64.b64encode(base.read(path)).decode()
    names, parents = list(humanoid.names), list(humanoid.parents)
    joints = humanoid.joints + scene.FLOOR
    if saber is not None:
        names.append("display_single_1")
        parents.append(saber.bone)
        joints = np.vstack((joints, np.zeros(3)))
    data = scene._model(character.title() + " • JA", parts, names, parents, joints)
    return encode(data), textures


def review_models(base, humanoid, saber):
    """The choice of preview skin never changes the motion or its identifier."""
    body, pictures = stock_model(base, humanoid, saber)
    bodies = {}
    for name in ja_mesh.MODELS:
        if name == "kyle":
            continue
        encoded, extra = stock_model(base, humanoid, saber, character=name)
        for key, value in extra.items():
            if key in pictures and pictures[key] != value:
                raise ValueError(f"Different previews requested the same texture name {key}")
        pictures.update(extra)
        bodies[name] = encoded
    return body, pictures, bodies


def motion(key, humanoid, hilts, matrix, duration, left=False, *, saber=None):
    f = matrix.copy()
    bolts = {}
    for hand, name in (("r", "weapon"), ("l", "offhand")):
        if hand == "l" and not left:
            continue
        if hand == "r" and saber is not None:
            bolts["weapon"], bolts["emitter"] = saber.pose(f)
            continue
        tag = humanoid.number[hand + "hang_tag_bone"]
        bolts[name] = scene._lift(ghoul2.multiply(f[:, tag], hilts[hand][None]))
    f[..., 3] += scene.FLOOR - f[..., :3] @ scene.FLOOR
    # View interpolates the same two frame indices for mesh and hilt.
    return encode(scene._clip(key, f, duration / 1000, **bolts))


def reference(archive, directory):
    data = archive.read(directory + "_humanoid.gla")
    text = archive.read(directory + "animation.cfg").decode("latin1")
    return ghoul2.SkeletonFile.read(data), ja.read_animations(text), sha(data)


def label(source):
    return CHARACTERS.get(source.split("_")[0], source.split("_")[0])


def existing(style, key, skel, cfg, digest):
    lib = STYLES[style][3]
    target = ja.MOVES["sets"][lib]["moves"].get(key, {})
    if isinstance(target, str):
        target = dict(clip=target)
    name = target.get("clip") or "JA / retained"
    return dict(library=lib, source=name, character=label(name), directory="_humanoid_rots_" + lib,
                span=list(cfg[key]), glaSha256=digest, clipStart=target.get("from"), clipEnd=target.get("to"),
                metadataMs=round(1000 * cfg[key][1] / abs(cfg[key][3]), 3), frameCount=cfg[key][1])


SUBDIVISIONS = 4


def substeps(keys):
    """Four samples per frame interval retain JA's original timing and frame-step points."""
    return np.linspace(keys[0], keys[-1], (len(keys) - 1) * SUBDIVISIONS + 1)


def candidate_pose(original, fighter, packed):
    # This local slice contains only new keys, so activate the same arm
    # flags as on an actual appended span, beginning at slice index zero.
    flags = [ghoul2.TURN_AT_JOINT if f & ghoul2.TURN_FROM else f for f in arm_flags(original, 1)]
    clip = ghoul2.SkeletonFile("selection", original.names, original.parents, original.base, packed, flags=flags)
    keys = substeps(np.arange(len(packed)))
    fixed = ghoul2.sampled_pose(clip, keys)
    clip.flags = original.flags
    stock = ghoul2.sampled_pose(clip, keys)
    measures = {}
    n = fighter.humanoid.number
    links = [(n[side + a], n[side + b]) for side in "rl"
             for a, b in (("humerus", "radius"), ("radius", "hand"))]
    for mode, pose in [("matrix", stock), ("joint", fixed)]:
        check = inspect_pose(fighter, pose, np.zeros(len(keys)))
        measures[mode + "_grip"] = float(check["primary_error"].max())
        joints = ghoul2.multiply(pose, original.base)[..., 3]
        lengths = np.stack([np.linalg.norm(joints[:, a] - joints[:, b], axis=1) for a, b in links])
        # Do not charge a candidate for asymmetry authored into a JA endpoint.
        # Measure any extra contraction against its two neighboring key lengths.
        expect = np.array([np.interp(keys, np.arange(len(packed)), x[::SUBDIVISIONS]) for x in lengths])
        measures[mode + "_arm"] = float(np.abs(lengths - expect).max())
    tag = n["rhang_tag_bone"]
    measures["tag_difference"] = float(np.linalg.norm(
        (ghoul2.multiply(fixed[:, tag], original.base[tag]) -
         ghoul2.multiply(stock[:, tag], original.base[tag]))[..., 3], axis=-1).max())
    return fixed, measures


def make_panel(inputs, assembler, fighter, ranked, data, ref, style, suffix, cache, saber):
    name, code, _, folder = STYLES[style]
    key = f"BOTH_A{style}_{suffix}"
    how, reason, *sources = CHOICES[style].get(suffix, (KEEP, "No clear improvement for this style. Keep the JA path and recovery."))
    sk, cfg, checksum = ref
    chains = paths(style, suffix)
    times, spans = {}, {}
    order = chains["flow"] + chains["combo"] + [k for route in chains["choices"].values() for k in route]
    for value in dict.fromkeys(order):
        spec = inputs.cfg[value]
        current = cfg.get(value, spec)
        if not valid(spec, inputs.original) or not valid(current, sk):
            raise ValueError(f"{value} is outside the skeleton")
        ms = timing(spec, value, style)
        if value == chains["flow"][0]:
            ms = 320  # same amount of ready stance shown at both ends
        times[value] = ms
        spans[value] = list(spec)
        for tag, lib, entry in (("ja", inputs.original, spec), (folder, sk, current)):
            asset = tag + "/" + value
            if asset in data:
                continue
            indices = frames(entry)
            pose = (ghoul2.sampled_pose(lib, substeps(indices)) if SWING.fullmatch(value) and len(indices) > 1
                    else lib.final(indices))
            if value == chains["flow"][0] and len(pose) > 2:
                pose = pose[:max(2, 1 + round(ms * abs(entry[3]) / 1000))]
            if len(pose) == 1:
                pose = np.repeat(pose, 2, 0)
            data[asset] = motion(value, fighter.humanoid, fighter.hilts, pose, ms, saber=saber)
    panel = dict(id=key, style=style, name=name, code=code, direction=DIRECTIONS[suffix], plan=chains, times=times,
                 stock=list(inputs.cfg[key]), slots=spans, status=PENDING, recommendation=how, reason=reason,
                 current=existing(style, key, sk, cfg, checksum), candidates=[])
    for i, source in enumerate(sources):
        refrow = next(r for r in ranked if r["slot"] == key and r["source"] == source and r["recheck"] == "False")
        fit_fields = FIT.get((key, source), {"spine": "pelvis", "guide": (0., 0.)})
        refrow = dict(refrow, **fit_fields)
        align = True
        packed, candidate = assembler.prepare(key, refrow, align)
        candidate["record"] = refrow
        candidate["character"] = label(candidate["source"])
        # Mesh tests use the actual skinned vertices and both hand bolts.
        # Keep a failed comparison visible without offering it as a choice.
        unsafe = key == "BOTH_A4__L__R" and source == "jedib_atk_fo"
        candidate["eligible"] = not unsafe and how not in (REVISE, KEEP)
        candidate["role"] = REVISE if unsafe else (OPTION if i and candidate["eligible"] else how)
        candidate["sequence"] = refrow["sequence"]
        panel["candidates"].append(candidate)
        decoded, sampling = candidate_pose(inputs.original, fighter, packed)
        candidate["sampling"] = sampling
        data[candidate["id"]] = motion(key, fighter.humanoid, fighter.hilts, decoded, times[key], saber=saber)
        cache[candidate["id"]] = packed
    def path_of(asset):
        return ja_paths.path(ja_mesh.decode(data[asset])["emitter"])

    baseline = path_of("ja/" + key)
    panel["current"]["blade"] = ja_paths.metrics(baseline, path_of(folder + "/" + key), SUBDIVISIONS)
    for candidate in panel["candidates"]:
        candidate["blade"] = ja_paths.metrics(baseline, path_of(candidate["id"]), SUBDIVISIONS)
    return panel


def save_page(output, catalog, material, *, tool="select", name="Saber review.html"):
    source = Path(__file__).parent / "web"
    template = (source / (tool + ".html")).read_text(encoding="utf-8")
    view = (source / "view.js").read_text(encoding="utf-8").replace("export ", "")
    logic = "\n".join((source / file).read_text(encoding="utf-8") for file in ("saber.js", tool + ".js"))
    contacts = output / "contacts.json"
    if tool == "select" and contacts.exists():
        records = json.loads(contacts.read_text(encoding="utf-8-sig"))
        if records["catalogId"] != catalog["catalogId"]:
            raise ValueError("Regenerate the contact comparison for this review")
        material = dict(material, serverTraces=records["traces"])
    payload = json.dumps(dict(catalog=catalog, **material), ensure_ascii=False,
                         separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    html = template.replace("/*VIEW*/", view).replace("/*APP*/", logic).replace("/*PAYLOAD*/", payload)
    (output / name).write_text(html, encoding="utf-8")


def stock_garment(clips, stock, sample, tests, controls):
    """Report only pre-existing flap contacts at identical authored JA poses.

    A stock seam can put the pommel into loose clothing. This test never
    excuses a blade, another surface or a changed pose on the same frame.
    """
    if not clips:
        return {}
    crossings = {}
    for trial, original in zip(tests, controls):
        if "hips_flaps" not in trial["hilt_surfaces"].split():
            continue
        def ticks(row):
            return {i for i, surface in json.loads(row["hilt_crossings"]) if surface == "hips_flaps"}
        same = ticks(trial) & ticks(original)
        if same:
            crossings[trial["model"]] = same
    if not crossings:
        return {}
    a, b = ja_mesh.decode(clips[stock]), ja_mesh.decode(clips[sample])
    fields = ("matrices", "weapon", "emitter")
    count = int(tests[0]["samples"])
    if any(k not in a or k not in b or a[k].shape != b[k].shape or len(a[k]) != count for k in fields):
        return {}
    result = {}
    for model, times in crossings.items():
        fixed = [i for i in sorted(times) if 0 <= i < count and i % SUBDIVISIONS == 0
                 and all(np.array_equal(a[k][i], b[k][i]) for k in fields)]
        if fixed:
            result[model] = fixed
    return result


def screen_geometry(catalog, rows, models=ja_mesh.MODELS, *, clips=None):
    """Attach the skin tests to their precise motions before generating any pack."""
    index = {}
    for row in rows:
        key = (row["slot"], row["id"], row["model"])
        if key in index:
            raise ValueError(f"Duplicate mesh result {key}")
        index[key] = row
    for slot in catalog["slots"]:
        key, old = slot["id"], slot["current"]
        for item, name in [(slot, "ja/" + key), (old, old["library"] + "/" + key),
                           *((c, c["id"]) for c in slot["candidates"])]:
            tests = [index.pop((key, name, model), None) for model in models]
            if any(row is None for row in tests) or len({int(r["samples"]) for r in tests}) != 1:
                raise ValueError("Missing or inconsistent geometry evidence for " + name)
            count = int(tests[0]["samples"])
            if count <= 0 or any(not 0 <= int(r["hit_samples"]) <= count for r in tests):
                raise ValueError("Invalid sample count for " + name)
            hits = {r["model"]: dict(count=int(r["hit_samples"]), surfaces=r["surfaces"])
                    for r in tests if int(r["hit_samples"])}
            item["mesh"] = dict(samples=count, models=list(models), hits=hits)
            if catalog.get("saber"):
                if any(not 0 <= int(r["hilt_samples"]) <= count or
                       bool(int(r["hilt_samples"])) != bool(r["hilt_surfaces"].split()) for r in tests):
                    raise ValueError("Invalid hilt measurement for " + name)
                if clips:
                    for r in tests:
                        entries = json.loads(r["hilt_crossings"])
                        if (not all(type(i) is int and 0 <= i < count and part for i, part in entries)
                                or {part for _, part in entries} != set(r["hilt_surfaces"].split())
                                or len({i for i, _ in entries}) != int(r["hilt_samples"])):
                            raise ValueError("Invalid hilt contact list for " + name)
                touches = {r["model"]: dict(count=int(r["hilt_samples"]), surfaces=r["hilt_surfaces"])
                           for r in tests if int(r["hilt_samples"])}
                item["mesh"]["grip"] = touches
                # A bracer can touch a hilt even on a stock swing. Report arm
                # contact separately from a handle penetrating head or body.
                item["mesh"]["body"] = any(not part.startswith(("r_arm", "l_arm"))
                                          for r in tests for part in r["hilt_surfaces"].split())
                if item is slot:
                    controls = tests
                if "eligible" in item and item["mesh"]["body"] and clips:
                    fixed = stock_garment(clips, "ja/" + key, name, tests, controls)
                    if fixed:
                        item["mesh"]["stock_flap"] = fixed
                        item["mesh"]["body"] = any(
                            not part.startswith(("r_arm", "l_arm")) and
                            (part != "hips_flaps" or i not in fixed.get(r["model"], ()))
                            for r in tests for i, part in json.loads(r["hilt_crossings"]))
            if (hits or item["mesh"].get("body")) and "eligible" in item:
                item["eligible"] = False
                item["role"] = REVISE
        first = slot["candidates"][0]["mesh"] if slot["candidates"] else {}
        if first.get("hits") or first.get("body"):
            slot["recommendation"] = (OPTION if any(c["eligible"] for c in slot["candidates"]) else REVISE)
            slot["reason"] += " The first study crosses a tested body. It is unavailable for selection."
    if index:
        raise ValueError("Geometry evidence for unrelated slots")
    return {s["id"]: c["id"] for s in catalog["slots"]
            for c in s["candidates"][:1] if c["eligible"]}


def measure_geometry(base, catalog, data, folder):
    rows = list(ja_mesh.report(base, catalog, data, ja_mesh.MODELS))
    trials = screen_geometry(catalog, rows, clips=data)
    status = {c["id"]: c["role"] for slot in catalog["slots"] for c in slot["candidates"]}
    for row in rows:
        row["role"] = status.get(row["id"], row["role"])
    with (folder / "mesh.csv").open("w", newline="", encoding="utf-8-sig") as file:
        table = csv.DictWriter(file, rows[0].keys())
        table.writeheader()
        table.writerows(rows)
    print(len(rows), "motion and mesh combinations tested", flush=True)
    return trials


def alternative_trials(catalog, cache):
    """Use only the second reviewed option on top of the untouched JA prefix.

    Keep unavailable slots on the stock path. Never promote a rejected take
    or convert an experimental choice into a decision.
    """
    alternatives = {}
    for slot in catalog["slots"]:
        choices = slot["candidates"]
        if len(choices) > 2:
            raise ValueError("A separate trial pack is required for a third candidate")
        if len(choices) < 2 or choices[1]["eligible"] is not True:
            continue
        key = slot["id"]
        record = choices[1]
        name = record["id"]
        packed = cache[name]
        if (key in alternatives or not SWING.fullmatch(key) or choices[0]["id"] == name
                or sha(packed.astype("<u2").tobytes()) != record["packedSha256"]):
            raise ValueError("Invalid alternate study for " + key)
        alternatives[key] = (name, packed)
    return alternatives


def export_catalog(source, inputs, folder, output, *, alternatives=False):
    output.mkdir(exist_ok=True, parents=True)
    assembler = Assembler(source, inputs)
    model = ja.Fighter(source, inputs.base, "anakin", fit_arms=True)
    saber = ja_emitter.Single(inputs.base, model.humanoid)
    body, pictures, bodies = review_models(inputs.base, model.humanoid, saber)
    data, cache = {}, {}
    catalog = dict(schema=FORMAT, version=ja_select.VERSION, subdivisions=SUBDIVISIONS, inputs=inputs.sources,
                   path=LIBRARY, saber=saber.info, slots=[])
    with zipfile.ZipFile(inputs.mod / "zz_rots_humanoids.pk3") as archive:
        for style, (name, code, file, setname) in STYLES.items():
            ref = reference(archive, "models/players/_humanoid_rots_" + setname + "/")
            if ref[0].names != inputs.original.names or ref[0].parents != inputs.original.parents:
                raise ValueError(f"{name} cannot be displayed on this skeleton")
            with (folder / (file + ".csv")).open(encoding="utf-8-sig", newline="") as fp:
                ranked = list(csv.DictReader(fp))
            for suffix in DIRECTIONS:
                slot = make_panel(inputs, assembler, model, ranked, data, ref, style, suffix, cache, saber)
                catalog["slots"].append(slot)
            print(name, len(data), "motion segments", flush=True)
    # Keep comparisons bound to the exact motion and catalog used for review.
    trials = measure_geometry(inputs.base, catalog, data, output)
    dev = {key: (name, cache[name]) for key, name in trials.items()}
    stats = {(s["slot"], s["id"]): s for s in ja_joints.report(inputs.base, catalog, data)}
    for slot in catalog["slots"]:
        key, old = slot["id"], slot["current"]
        for item, name in [(slot, "ja/" + key), (old, old["library"] + "/" + key),
                           *((c, c["id"]) for c in slot["candidates"])]:
            row = stats[key, name]
            item["joint"] = {k: v for k, v in row.items() if k not in ("slot", "id", "role", "source")}
    catalog["catalogId"] = sha(as_json(catalog).encode())
    (output / "catalog.json").write_text(as_json(catalog), encoding="utf-8")
    blank = dict(schema=FORMAT, catalogId=catalog["catalogId"],
                 decisions={slot["id"]: dict(action="pending", selection=None, rejected=[], note="")
                            for slot in catalog["slots"]})
    (output / "undecided.json").write_text(as_json(blank), encoding="utf-8")
    material = dict(clips=data, body=body, pictures=pictures, bodies=bodies)
    (output / "material.json").write_text(json.dumps(material, separators=(",", ":")), encoding="utf-8")
    print("isolated development pack", len(dev), "trials", flush=True)
    bundle(inputs, dev, output / "zzz_ja_select_v1_development.pk3", development=True)
    if alternatives:
        other = alternative_trials(catalog, cache)
        if other:
            print("isolated alternate pack", len(other), "trials", flush=True)
            bundle(inputs, other, output / "alternatives" / "zzz_ja_select_v1_alternatives.pk3",
                   development=True)
    return catalog, material


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("extracted", "base", "mod", "rank", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--cache")
    parser.add_argument("--page-only", action="store_true")
    parser.add_argument("--assets-only", action="store_true")
    parser.add_argument("--alternatives", action="store_true",
                        help="also export a separate development pack for the second candidates")
    args = parser.parse_args()
    if args.page_only and args.alternatives:
        parser.error("--alternatives requires rebuilding the poses")
    if args.page_only:
        get = lambda key: json.loads((args.output / (key + ".json")).read_text(encoding="utf-8"))
        catalog, material = get("catalog"), get("material")
    else:
        source, base = Game(str(args.extracted), args.cache), ja.JaBase(str(args.base))
        try:
            catalog, material = export_catalog(source, Inputs(base, args.mod), args.rank, args.output,
                                               alternatives=args.alternatives)
        finally:
            source.close()
            base.close()
    if not args.assets_only:
        save_page(args.output, catalog, material)


if __name__ == "__main__":
    main()
