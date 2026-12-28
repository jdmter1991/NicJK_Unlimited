#!/usr/bin/env python3
"""Build a flat NicJK resource archive from the checked-out assets and two pinned releases."""

import argparse
from binascii import crc32
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import tempfile
import urllib.request
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

HERE = Path(__file__).resolve().parent
BASE = "https://github.com/jdmter1991/NicJK_Unlimited/releases/download"
BANK = "zz_swtorfx_all.pk3"
MOTIONS = "zz_nicjk_rots_humanoids.pk3"
# The Steam and standalone data releases use CRLF in these core text files.
# Pure servers compare the CRC of each entry, independent of ZIP compression.
CORE_TEXT = (".ability", ".cfg", ".def", ".efx", ".h", ".menu", ".qc",
             ".sab", ".shader", ".skin", ".str", ".txt", ".veh")

# The bank keeps the full original animation index and appends the casts.
# Both source GLAs and their replacements are independently pinned.
OVERRIDES = {
    "models/players/_humanoid/_humanoid.gla": (
        "8a7525d9af4b84c26981bf90b255989eb1cbeb92021aae72cf5843f2199e5f99",
        "2ed33c07a6d926267317482376ebcb3ccb13a2d1f85918761435815900f18f53",
    ),
    "models/players/_humanoid_nicjk/_humanoid.gla": (
        "7968c72cf3e6274249dee75646a4b8f9dbe00bd7b5223ecb1dbeacfd51a95f9a",
        "c3223a48ad5c2a836774e9de2d87643116da06db9390f73a7070fa235f6c69e7",
    ),
}


def digest(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def key(name):
    parts = name.split("/")
    if (not name or "\\" in name or ":" in name or "\x00" in name or
            any(not s or s in {".", ".."} for s in parts) or
            name.casefold().endswith((".pk3", ".zip"))):
        raise ValueError(f"Invalid asset path {name!r}")
    return name.casefold()


def package(cache, tag, name, spec, download):
    if name not in {BANK, MOTIONS}:
        raise ValueError(f"Unknown input {name}")
    file = cache / name

    def validate(p):
        if p.stat().st_size != spec["bytes"] or digest(p) != spec["sha256"]:
            raise ValueError(f"Wrong size or SHA-256 for {file}. Move the outdated copy outside the cache.")

    if not file.exists():
        if not download:
            raise FileNotFoundError(f"Provide {file} or allow the pinned download")
        cache.mkdir(parents=True, exist_ok=True)
        url = f"{BASE}/{tag}/{name}"
        print(f"Downloading {name} from {tag}", flush=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            part = Path(tmp) / name
            with urllib.request.urlopen(url, timeout=180) as src, part.open("xb") as dst:
                if not src.geturl().startswith("https://"):
                    raise ValueError("Insecure release redirect")
                while True:
                    data = src.read(1024 * 1024)
                    if not data:
                        break
                    if dst.tell() + len(data) > spec["bytes"]:
                        raise ValueError(f"Unexpected size for {name}")
                    dst.write(data)
            validate(part)
            os.replace(part, file)
    else:
        validate(file)
    return file


def index(parts):
    files = {}
    seen = set()
    for role, archive in parts:
        for info in archive.infolist():
            if info.is_dir():
                continue
            if stat.S_ISLNK(info.external_attr >> 16):
                raise ValueError(f"Symlink in {role}")
            path = key(info.filename)
            if role == MOTIONS and not path.startswith("models/players/rots_humanoid_"):
                raise ValueError(f"Unexpected humanoid entry {path}")
            if path in files:
                previous, handle, member = files[path]
                if role != BANK or previous != "core" or path not in OVERRIDES:
                    raise ValueError(f"Asset collision between {previous} and {role} at {path}")
                before = hashlib.sha256(handle.read(member)).hexdigest()
                after = hashlib.sha256(archive.read(info)).hexdigest()
                if (before, after) != OVERRIDES[path]:
                    raise ValueError(f"Rebuild and recheck the casting extension for {path}")
                seen.add(path)
            files[path] = (role, archive, info)
    if seen != set(OVERRIDES):
        raise ValueError("The required casting extensions are missing")
    return files


def assemble(core, bank, motions, output):
    output.parent.mkdir(exist_ok=True, parents=True)
    if output.resolve() in {p.resolve() for p in (core, bank, motions)}:
        raise ValueError("Choose a separate output pack")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        pending = Path(tmp) / "combined.pk3"
        with ZipFile(core) as src, ZipFile(bank) as fx, ZipFile(motions) as anim:
            files = index([("core", src), (BANK, fx), (MOTIONS, anim)])
            expected = {}
            with ZipFile(pending, "x", ZIP_DEFLATED, allowZip64=False, compresslevel=4) as z:
                for path, (role, handle, member) in sorted(files.items()):
                    record = ZipInfo(member.filename, (2000, 1, 1, 0, 0, 0))
                    record.create_system = 3
                    record.external_attr = 0o100644 << 16
                    data = handle.read(member)
                    if role == "core" and path.endswith(CORE_TEXT) and b"\0" not in data:
                        data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
                        expected[path] = (len(data), crc32(data))
                    else:
                        expected[path] = (member.file_size, member.CRC)
                    z.writestr(record, data, compress_type=ZIP_DEFLATED, compresslevel=4)
        with ZipFile(pending) as test:
            entries = {key(i.filename): (i.file_size, i.CRC) for i in test.infolist()}
            if len(entries) != len(test.infolist()) or entries != expected or test.testzip():
                raise ValueError("Combined archive failed verification")
        print(f"Verified {len(expected)} assets, including "
              f"{sum(p.endswith('.swfx') for p in expected)} effects and "
              f"{sum(p.startswith('models/players/rots_humanoid_') and p.endswith('.gla') for p in expected)} humanoids")
        os.replace(pending, output)
    return digest(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--download", action="store_true")
    args = parser.parse_args()
    lock = json.loads((HERE / "packs.json").read_text(encoding="utf-8"))
    inputs = [package(args.cache, lock["tag"], n, lock["files"][n], args.download)
              for n in (BANK, MOTIONS)]
    print(assemble(args.core, *inputs, args.output), args.output)


if __name__ == "__main__":
    main()
