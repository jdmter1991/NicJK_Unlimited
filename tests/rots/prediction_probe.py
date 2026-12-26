"""Join native local-client predictions to server command times.

Each capture consists of compare.csv (accepted command vs initial estimate),
display.csv (drawn pose) and clock.csv (server, in a separate directory for
a dedicated server). A server-authored hit can arrive after the local client
has shown the command. Do not equate that transient disagreement with a lost
input. Report re-placements, warm-up, action windows and unmatched rows.
"""
import argparse
import csv
import json
import math
from pathlib import Path


def table(path):
    with path.open(newline="", encoding="utf-8-sig") as file:
        for i, row in enumerate(csv.DictReader(file), 2):
            if None in row or None in row.values():
                raise ValueError(f"{path} row {i} is incomplete")
            yield row


def position(row, prefix=""):
    return tuple(float(row[prefix+k]) for k in "xyz")


def yaw_error(a, b):
    return abs((float(a)-float(b)+180) % 360-180)


def server_ticks(rows, player):
    latest = {}
    resets = []
    last = None
    for row in rows:
        if row["id"] != player:
            continue
        t = int(row["t"])
        if last:
            if t < int(last["t"]):
                raise ValueError("Command times ran backwards, use a single map")
            # rots place can emit the old and new world state at one time.
            moved = (t == int(last["t"]) and
                     (math.dist(position(last), position(row)) > .04 or
                      (last["phase"] != row["phase"] and float(row["phase"]) <= 1)))
            if (last.get("spawn") != row.get("spawn") or
                    int(row["tick"]) < int(last["tick"]) or moved):
                if not resets or resets[-1] != t:
                    resets.append(t)
        latest[t] = last = row
    if not latest:
        raise ValueError("No matching player in server trace")
    return latest, resets


def group(t, resets, window):
    """Report warmup and the exact brief around explicit placements separately."""
    if not resets:
        return "continuous"
    if any(abs(t - r) <= window for r in resets):
        return "placement"
    return "warmup" if t < resets[0] else "play"


def acknowledgements(rows):
    # Revisiting the same snapshot compares to a state already corrected.
    seen = set()
    for r in rows:
        t = int(r["t"])
        if t in seen:
            continue
        seen.add(t)
        words = [((int(r[f"c{i}"])-int(r[f"s{i}"])) & 65535) for i in range(6)]
        changed = "".join(str(i) for i, w in enumerate(words) if w)
        if bool(changed) != bool(int(r["result"])):
            raise ValueError(f"Unexplained comparison result at {t}")
        yield dict(t=t, slot=r["slot"], words=changed or "-", result=int(r["result"]),
                   origin=float(r["origin"]), velocity=float(r["velocity"]),
                   yaw=abs((words[3]+32768) % 65536-32768) * (360/65536))


def displayed(rows, server):
    for r in rows:
        t = int(r["t"])
        if t not in server:
            continue
        s = server[t]
        same = r["clip"].casefold() == s["clip"].casefold()
        where = position(r, "ps")
        shift = (float(r["scale"])-1)*24
        expected = where[0], where[1], where[2]+shift
        yield dict(t=t, drawn=int(r["time"]), expected=s["clip"], clip=r["clip"],
                   origin=math.dist(position(s), where), yaw=yaw_error(r["yaw"], s["yaw"]),
                   phase=abs(float(r["phase"])-float(s["phase"])) if same else None,
                   slot_changed=int(r["slot"] != s["slot"]),
                   drawn_offset=math.dist(position(r), expected))


def describe(values):
    seq = sorted(v for v in values if v is not None)
    if not seq:
        return None
    if not all(math.isfinite(v) for v in seq):
        raise ValueError("Non-finite value")
    return {k: round(seq[math.ceil(q*len(seq))-1], 6)
            for k, q in (("median", .5), ("p95", .95), ("p99", .99), ("max", 1.))}


def inspect(home, server_home, window=250):
    shown = [r for r in table(home/"display.csv") if r["own"] == "1"]
    players = {r["id"] for r in shown}
    if len(players) != 1:
        raise ValueError(f"Expected one local fighter, found {players}")
    player = players.pop()
    server, resets = server_ticks(table(server_home/"clock.csv"), player)
    acks = list(acknowledgements(table(home/"compare.csv")))
    frames = list(displayed(shown, server))
    if not acks or not frames:
        raise ValueError("No comparisons or no common commands")
    for item in acks + frames:
        item["group"] = group(item["t"], resets, window)
    summary = dict(player=player, client=home.name, server=server_home.name,
                   window_ms=window, placements=resets, displayed=len(shown), joined=len(frames),
                   acknowledgements=len(acks), groups={})
    for part in ("all", "warmup", "placement", "play", "continuous"):
        states = [r for r in acks if part in ("all", r["group"])]
        views = [r for r in frames if part in ("all", r["group"])]
        if not states and not views:
            continue
        summary["groups"][part] = dict(
            acks=len(states), matched=sum(not r["result"] for r in states),
            yaw_only=sum(r["words"] == "3" for r in states),
            origin_at_ack=describe(r["origin"] for r in states),
            yaw_at_ack=describe(r["yaw"] for r in states),
            shown=len(views), slot_changes=sum(r["slot_changed"] for r in views),
            clip_changes=sum(r["phase"] is None for r in views),
            phase=describe(r["phase"] for r in views),
            yaw=describe(r["yaw"] for r in views), origin=describe(r["origin"] for r in views),
            drawn_offset=describe(r["drawn_offset"] for r in views))
    return summary, acks, frames


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("clients", nargs="+", type=Path)
    parser.add_argument("--server", type=Path, help="if omitted, each client is its own host")
    parser.add_argument("--window", type=int, default=250, help="ms on either side of a placement")
    args = parser.parse_args()
    if args.window < 0:
        parser.error("Provide a nonnegative time window")
    for h in args.clients:
        summary, acks, frames = inspect(h, args.server or h, args.window)
        out = args.output/h.name
        out.mkdir(parents=True, exist_ok=True)
        for label, rows in (("poses", frames), ("acknowledged", acks)):
            with (out / (label+".csv")).open("w", newline="", encoding="utf-8-sig") as file:
                w = csv.DictWriter(file, rows[0])
                w.writeheader()
                w.writerows(rows)
        (out/"summary.json").write_text(json.dumps(summary, indent=2, allow_nan=False)+"\n",
                                         encoding="utf-8")
        item = summary["groups"].get("play", summary["groups"].get("continuous"))
        if item:
            print(h.name, item["matched"], "/", item["acks"], "same",
                  item["yaw_only"], "yaw only", item["clip_changes"], "/",
                  item["shown"], "other clip", "origin", item["origin"])
        else:
            print(h.name, "no ordinary play window")


if __name__ == "__main__":
    main()
