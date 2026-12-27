"""Compile the actual restore and hilt-policy functions in a small standalone test."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
GAME = ROOT / "codemp" / "game"


def extract(source, name):
    """These functions have a top-level closing brace in column one."""
    text = source.read_text(encoding="latin-1")
    match = re.search(
        r"^(?:qboolean|void|int)\s+" + name + r"\s*\([^;{}]*\)\s*\{.*?^\}",
        text,
        re.M | re.S,
    )
    if not match:
        raise ValueError(f"Missing function {name} in {source.name}")
    return match.group(0)


def compile_test(contents):
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("cl")
    if not cc:
        raise SystemExit("Run in a C compiler environment or set CC to the C compiler path")
    with tempfile.TemporaryDirectory() as work:
        source = Path(work) / "check.c"
        program = Path(work) / ("check.exe" if os.name == "nt" else "check")
        source.write_text(contents, encoding="utf-8")
        if Path(cc).stem.lower() in ("cl", "clang-cl"):
            args = ["/nologo", "/W3", "/O2", "/TC", source, "/Fe:" + str(program)]
        else:
            args = ["-std=c99", "-Wall", "-Wextra", "-O2", source, "-o", program]
        subprocess.run([cc, *args], cwd=work, check=True)
        subprocess.run([program], cwd=work, check=True)


def main():
    template = (HERE / "restore_test.c.in").read_text(encoding="utf-8")
    commands = GAME / "g_cmds.c"
    if "EF_ROTS_COMBAT" in (GAME / "bg_public.h").read_text(encoding="latin-1"):
        template = "#define EF_ROTS_COMBAT (1 << 12)\n" + template
    functions = [
        extract(ROOT / "shared" / "qcommon" / "q_math.c", "Com_Clampi"),
        extract(GAME / "bg_saberLoad.c", "WP_SaberStyleValidForSaber"),
        extract(commands, "G_UsesSingleSaber"),
        extract(commands, "G_SingleStyleAllowed"),
        extract(commands, "G_RestoreSaberStyle"),
    ]
    compile_test(template.replace("/* PRODUCTION */", "\n\n".join(functions)))


if __name__ == "__main__":
    main()
