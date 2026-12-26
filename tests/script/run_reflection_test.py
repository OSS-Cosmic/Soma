#!/usr/bin/env python3
"""Run the AngelScript probe against an existing Linux release build."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[1] / "build-premake"
KNOWN_SKIPS = {
    "cCamera|const cMatrixf& GetRotationMatrix()",
    "cCamera|const cMatrixf& GetMatrix()",
    *(f"{owner}|const cMatrixf& GetOnLoadTransform()" for owner in
      ("cLuxArea", "cLuxLiquidArea", "cLuxProp", "iLuxEntity", "cLuxAgent", "cLuxCritter")),
}


def build_probe(tmp):
    # Reuse the game's exact include paths, defines, objects and library order.
    commands = subprocess.check_output(
        ["make", "-f", "Soma.make", "-Bn", "verbose=1", "config=release"],
        cwd=BUILD, text=True).splitlines()
    compile_args = shlex.split(next(line for line in commands if line.startswith("g++ ")
                                    and line.endswith('/Hpl3ScriptRegister.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    obj = tmp / "probe.o"
    exe = tmp / "probe"
    subprocess.run([*compile_args[:compile_args.index("-o")], "-I../soma/src/game",
                    "-g0", "-o", obj, "-c", HERE / "reflection_test.cpp"], cwd=BUILD, check=True)
    subprocess.run([*link[:2], exe, obj, *(arg for arg in link[3:] if not arg.endswith("/Main.o"))],
                   cwd=BUILD, check=True)
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dump-api", type=Path, help="write sorted method and global declarations")
    parser.add_argument("--dump-stubs", type=Path, help="write sorted compatibility stubs")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        env = dict(os.environ, HPL_LIST_STUBS="1",
                   LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs"))
        output = subprocess.check_output([build_probe(tmp)], cwd=tmp, env=env, text=True)
        log = (tmp / "hpl.log").read_text().splitlines()

    api = sorted(line[4:] for line in output.splitlines() if line.startswith("API "))
    stubs = sorted({line.split("stub: ", 1)[1] for line in log if line.startswith("[hpl3 script] stub: ")})
    skipped = {line.split("skipped: ", 1)[1] for line in log if line.startswith("[hpl3 script]   skipped: ")}
    if not api or not stubs:
        raise SystemExit("Missing script registration diagnostics")
    if skipped - KNOWN_SKIPS:
        raise SystemExit(f"New invalid declarations: {sorted(skipped - KNOWN_SKIPS)}")
    for line in log:
        if line.startswith("[hpl3 script] unimplemented:"):
            raise SystemExit(line)
    for path, lines in ((args.dump_api, api), (args.dump_stubs, stubs)):
        if path:
            path.write_text("\n".join(lines) + "\n")
    print(f"Reflection passed with {len(api)} methods and globals, {len(stubs)} stubs, "
          f"{len(skipped)} known skips")


if __name__ == "__main__":
    main()
