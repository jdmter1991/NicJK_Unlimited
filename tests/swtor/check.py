"""Test the game's pose allocator, projections, loading policy and private HUD in a small host."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
CODE = HERE.parents[1] / "codemp"


def section(file, start, stop):
    # Some of the game sources use legacy encodings. Keep source bytes unchanged.
    source = (CODE / file).read_bytes().replace(b"\r\n", b"\n")
    first = source.index(start.encode("ascii"))
    last = source.index(stop.encode("ascii"), first)
    return source[first:last]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asan", action="store_true", help="enable AddressSanitizer")
    parser.add_argument("--unsigned-char", action="store_true", help="use unsigned plain char")
    args = parser.parse_args()
    compiler = os.environ.get("CXX") or shutil.which("cl") or shutil.which("c++")
    if not compiler:
        parser.error("Choose a C++17 compiler with CXX or use a Visual Studio developer prompt.")

    with tempfile.TemporaryDirectory(prefix="swtor-test-") as work:
        root = Path(work)
        files = section("client/cl_swtorfx.cpp", "class GameFiles :", "\nstruct Fx {")
        if files.count(b"std::chrono::steady_clock") != 1:
            raise ValueError("Check the clock used by GameFiles before running the timing cases.")
        client = "client/cl_swtorfx.cpp"
        helpers = (
            "static const float\tUNITS =", "static swfx::Vec3 In(", "static void Out(",
            "static inline swfx::Vec3 operator+(", "static inline swfx::Vec3 operator-(",
            "static inline swfx::Vec3 operator*(", "static inline float Dot(", "static byte Byte(",
        )
        snippets = {
            "notices.inc": section(client, "static bool MissingSpec(", "static void TellProblems("),
            "project.inc": b"".join(section(client, key, "\n") + b"\n" for key in helpers)
            + section(client, "static void Lay(", "// On the models of its own effect:"),
            "files.inc": files.replace(b"std::chrono::steady_clock", b"TestClock"),
            "pose.inc": section("client/cl_swtorfx.cpp", "class PoseHeap :", "\nstruct Figure {"),
            "cast.inc": section("game/g_expforce.c", "typedef enum { ECS_FREE", "\ntypedef struct expCast_s {"),
            "slots.inc": section("game/bg_expforce.h", "typedef enum { EST_STUN", "\ntypedef enum {"),
            "send.inc": section("game/g_expforce.c", "static expForceHudSlot_t hudSent", "\nvoid ExpForce_ClientBegin("),
            "layout.inc": section("cgame/cg_expforce.c", "static void DrawSelfStatus(", "\n/* xfs <classes>"),
            "parse.inc": section("cgame/cg_expforce.c", "static expForceHudSlot_t selfStatus", "\nstatic void DrawStatusIcon("),
        }
        for name, body in snippets.items():
            (root / name).write_bytes(body)

        exe = root / ("check.exe" if os.name == "nt" else "check")
        lib = CODE / "swtorfx"
        if Path(compiler).stem.lower() in ("cl", "clang-cl"):
            flags = ["/nologo", "/std:c++17", "/EHsc", "/W4", "/O2", "/I.", "/I" + str(lib), "/Fe" + str(exe)]
            if args.asan:
                flags += ["/fsanitize=address", "/Zi"]
            if args.unsigned_char:
                flags.append("/J")
        else:
            flags = ["-std=c++17", "-Wall", "-Wextra", "-O2", "-I.", "-I", str(lib), "-o", str(exe)]
            if args.asan:
                flags += ["-fsanitize=address", "-g", "-fno-omit-frame-pointer"]
            if args.unsigned_char:
                flags.append("-funsigned-char")
        sources = [str(HERE / "check.cpp"), str(lib / "swfx_shine.cpp")]
        subprocess.run([compiler, *flags, *sources], check=True, cwd=root)
        subprocess.run([str(exe)], check=True, cwd=root)


if __name__ == "__main__":
    main()
