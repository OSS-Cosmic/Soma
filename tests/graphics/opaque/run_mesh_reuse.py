"""Run the opaque mesh cache checks against the Linux release engine."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2] / "build-premake"


def main():
    # Use the same compile definitions and archive order as the game.
    commands = subprocess.check_output(
        ["make", "-Bn", "-f", "Soma.make", "config=release", "verbose=1"],
        text=True, cwd=BUILD).splitlines()
    flags = shlex.split(next(line for line in commands if line.startswith("g++ ")
                             and line.endswith('/Hpl3ScriptRegister.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    libs = [arg for arg in link[3:] if not arg.endswith(".o")]
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / "mesh_reuse"
        subprocess.run([*flags[:flags.index("-o")], "-UNDEBUG", "-g0", "-o", exe,
                        HERE / "mesh_reuse.cpp", *libs], cwd=BUILD, check=True)
        subprocess.run([exe], cwd=directory, check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs")))
    print("Opaque mesh reuse checks passed")


if __name__ == "__main__":
    main()
