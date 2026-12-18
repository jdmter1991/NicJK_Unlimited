"""
rar_sync.py - compare a rar archive with the files it backs up, by CRC32.

  py rar_sync.py <archive.rar> <folder the entries are relative to>

Prints the entries whose file differs (stale) and the entries whose file is gone. Needs WinRAR's Rar.exe.
Used for the asset backups: nicjk_base.rar against GameData/base, nicjk_maps.rar against GameData.
"""
import subprocess, zlib, os, sys

RAR = r"C:\Program Files\WinRAR\Rar.exe"


def entries(archive):
    out = subprocess.run([RAR, "lt", archive], capture_output=True, text=True, errors="replace").stdout
    name, res = None, {}
    for l in out.splitlines():
        l = l.strip()
        if l.startswith("Name:"):
            name = l[5:].strip()
        elif l.startswith("Type:") and name and "Directory" in l:
            name = None
        elif l.startswith("CRC32:") and name:
            res[name] = l[6:].strip().upper()
            name = None
    return res


def crc(path):
    c = 0
    with open(path, "rb") as f:
        for ch in iter(lambda: f.read(1 << 22), b""):
            c = zlib.crc32(ch, c)
    return "%08X" % c


def main():
    archive, root = sys.argv[1], sys.argv[2]
    ents = entries(archive)
    stale, gone = [], []
    for n, c in sorted(ents.items()):
        p = os.path.join(root, n)
        if not os.path.isfile(p):
            gone.append(n)
        elif crc(p) != c:
            stale.append(n)
    print("%s: %d entries, %d stale, %d not in %s" % (os.path.basename(archive), len(ents), len(stale), len(gone), root))
    for n in stale:
        print("  STALE", n)
    for n in gone:
        print("  GONE ", n)


if __name__ == "__main__":
    main()
