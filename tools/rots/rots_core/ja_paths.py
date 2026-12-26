"""Measure the hilt and tip actually stored in a JA review, including the samples between keys.

The coordinates are relative to the player. A point on a rendered sweep is
a motion reference, never a substitute for the server's damage queries.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

from . import ja_match, ja_mesh, ja_rank


def path(blade):
    """Match ja_match.path, using the lifted tag in the exported scene."""
    return np.concatenate([blade[..., [1, 0, 2], col] * [-1., 1., 1.] for col in (3, 2)], axis=-1)


def phase_motion(stock, sample, stride):
    """Compare equal durations on the stock key grid, including a full margin.

    Anchor constraints can move a kink one step away from a boundary. Include
    the next two keys as well. Peak speed normalizes both paths consistently.
    """
    s = ja_match.tip(stock)
    c = ja_match.tip(sample)
    if not isinstance(stride, (int, np.integer)) or s.shape != c.shape or stride < 1 or (len(s) - 1) % stride or len(s) <= 2 * stride:
        raise ValueError("Both blades must share a grid with at least three keys")
    if not np.isfinite(c).all() or not np.isfinite(s).all():
        raise ValueError("Nonfinite blade trajectory")
    a, b = [np.diff(t[::stride], axis=0) for t in (s, c)]
    peak = float(np.max(ja_rank.norm(a)))
    if not np.isfinite(peak) or peak < 1.e-6:
        raise ValueError("Reference attack has no measurable displacement")
    diff = ja_rank.norm(a - b) / peak
    margins = min(3, (len(diff) + 1) // 2)
    curv = ja_rank.norm(np.diff(a - b, axis=0)) / peak
    return dict(key_peak_ja=peak, key_peak_tip=float(np.max(ja_rank.norm(b))),
                first_three_step_error=float(max(diff[:margins])),
                last_three_step_error=float(max(diff[-margins:])),
                key_step_error=float(max(diff)),
                key_change_error=float(max(curv)),
                key_change_frame=int(np.argmax(curv) + 1),
                key_speed_ratio=float(np.max(ja_rank.norm(b)) / peak))


def metrics(stock, pose, stride=None):
    points = ja_rank.lerp(pose, np.linspace(0, len(pose) - 1, len(stock)))
    ja, new = map(ja_match.tip, (stock, points))
    error = ja_rank.norm(new - ja)
    angles, widths = ja_match.direction(np.stack([ja, new]))
    front = ja[:, 0] > .35 * max(ja[:, 0])
    if not front.any() or not (np.isfinite(points).all() and np.isfinite(ja).all()):
        raise ValueError("Invalid reference or resampling")
    # Positive projection error means the candidate reaches out farther.
    # Compare identical phases rather than pairing spatially nearest points.
    phase = np.arange(len(ja)) / (len(ja) - 1)
    first, last = phase[front][[0, -1]]
    dot = (stock[:, 3:6] * points[:, 3:6]).sum(axis=1)
    cosine = dot / (ja_rank.norm(stock[:, 3:6]) * ja_rank.norm(points[:, 3:6]))
    motion = np.stack([ja, new])
    delta = np.diff(motion, axis=1)
    steps = ja_rank.norm(delta)
    change = ja_rank.norm(np.diff(delta, axis=1))
    mean_square = lambda a: np.sqrt(np.mean(a ** 2))
    values = dict(ja_heading=angles[0], heading=angles[1], degrees_off=ja_rank.angle(*angles),
                  ja_width=widths[0], width=widths[1], base_rms=mean_square(ja_rank.norm(points[:, :3] - stock[:, :3])),
                  tip_rms=mean_square(error), tip_worst=error.max(), entry=error[0], exit=error[-1],
                  orientation_deg=mean_square(np.degrees(np.arccos(np.clip(cosine, -1, 1)))),
                  first_front=first, last_front=last, front_rms=mean_square(error[front]),
                  front_min_lead=min((new - ja)[front, 0]), front_max_lead=max((new - ja)[front, 0]),
                  reach_ja=max(ja[:, 0]), reach_new=max(new[:, 0]),
                  peak_phase_ja=phase[ja[:, 0].argmax()], peak_phase_new=phase[new[:, 0].argmax()],
                  peak_step_ratio=steps[1].max() / steps[0].max(),
                  peak_change_ratio=change[1].max() / change[0].max())
    if stride is not None:
        values.update(phase_motion(stock, points, stride))
    if not all(np.isfinite(v) for v in values.values()):
        raise ValueError("Invalid blade measurement")
    return {k: round(float(v), 5) for k, v in values.items()}


def emit(folder):
    catalog = json.loads((folder / "catalog.json").read_text(encoding="utf-8-sig"))
    clips = json.loads((folder / "material.json").read_text(encoding="utf-8-sig"))["clips"]
    result, samples = [], []
    bolt = "emitter" if catalog.get("saber") else "weapon"
    for slot in catalog["slots"]:
        key, current = slot["id"], slot["current"]
        ref = "ja/" + key
        ms = slot["times"][key]
        stock = path(ja_mesh.decode(clips[ref])[bolt])
        index = [("stock", ref, key), ("previous", current["library"] + "/" + key, current["source"])]
        index.extend((c["role"], c["id"], c["source"]) for c in slot["candidates"])
        for role, name, source in index:
            points = path(ja_mesh.decode(clips[name])[bolt])
            span = current["span"] if role == "previous" else slot["stock"]
            metadata_ms = round(1000 * span[1] / abs(span[3]), 3)
            result.append(dict(slot=key, role=role, source=source, id=name, samples=len(points),
                               nominal_cfg_ms=metadata_ms,
                               sync_ms=ms, **metrics(stock, points, catalog.get("subdivisions"))))
            tip = ja_match.tip(points)
            for i, t in enumerate(np.linspace(0, 1, len(points))):
                row = dict(id=name, i=i, phase=round(t, 6), phase_ms=round(t * ms, 3))
                for label, place in (("base", points[i]), ("tip", tip[i])):
                    row.update({label + "_" + k: round(float(v), 5) for k, v in zip(("forward", "left", "up"), place)})
                samples.append(row)
    for name, rows in (("paths.csv", result), ("path_samples.csv", samples)):
        with (folder / name).open("w", newline="", encoding="utf-8-sig") as file:
            table = csv.DictWriter(file, fieldnames=list(rows[0]))
            table.writeheader()
            table.writerows(rows)
    print(len(result), "strokes,", len(samples), "subframe samples")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    emit(parser.parse_args().folder)
