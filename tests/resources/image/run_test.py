#!/usr/bin/env python3
"""Exercise the stb image loader against the existing Linux Release build."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2] / "build-premake"


def main():
    commands = subprocess.check_output(
        ["make", "-f", "Soma.make", "-Bn", "verbose=1", "config=release"],
        cwd=BUILD, text=True).splitlines()
    compile_args = shlex.split(next(line for line in commands if line.startswith("g++ ")
                                    and line.endswith('/Main.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        obj, exe = tmp / "stb.o", tmp / "stb"
        subprocess.run([*compile_args[:compile_args.index("-o")], "-g0", "-o", obj,
                        "-c", HERE / "stb_loader.cpp"], cwd=BUILD, check=True)
        subprocess.run([*link[:2], exe, obj, *(arg for arg in link[3:] if not arg.endswith(".o"))],
                       cwd=BUILD, check=True)
        subprocess.run([exe], cwd=tmp, check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs")))


if __name__ == "__main__":
    main()
