"""Run ForceField lifecycle/consumer checks against the built Debug engine archive."""
import json
import os
import pathlib
import shlex
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / "build-premake"

def main():
    entry = next(e for e in json.loads((ROOT / "compile_commands.json").read_text())
                 if e["file"].endswith("/World.cpp"))
    flags = []
    skip = False
    for arg in shlex.split(entry["command"])[1:]:
        if skip:
            skip = False
            continue
        if arg in ("-o", "-MF", "-MT"):
            skip = True
        elif arg not in ("-MD", "-MP", "-c", "-DNDEBUG") and not arg.endswith("/World.cpp"):
            flags.append(arg)
    makefile = (BUILD / "Soma.make").read_text().splitlines()
    libs = shlex.split(next(line.removeprefix("LIBS += ") for line in makefile
                            if line.startswith("LIBS += -Wl,--start-group")))
    env = os.environ.copy()
    paths = [str(BUILD / "external/SDL2/Debug"), str(BUILD / "external/OpenALSoft/Debug")]
    env["LD_LIBRARY_PATH"] = ":".join(paths + [env.get("LD_LIBRARY_PATH", "")])
    with tempfile.TemporaryDirectory(prefix="soma-forcefield-") as directory:
        for name in ("forcefield_test", "forcefield_script_test"):
            executable = pathlib.Path(directory) / name
            sources = [str(ROOT / ("tests/scene/" + name + ".cpp"))]
            if name == "forcefield_script_test":
                sources.append(str(ROOT / "soma/src/game/Hpl3ScriptForceField.cpp"))
            subprocess.run(["g++", *flags, "-I" + str(ROOT / "soma/src/game"),
                            *sources, "-o", str(executable), *libs,
                            "-Lexternal/SDL2/Debug", "-Lexternal/OpenALSoft/Debug"],
                           cwd=BUILD, check=True)
            subprocess.run([str(executable)], cwd=ROOT, env=env, check=True)
    print("ForceField lifecycle, renderer-data, and AngelScript checks passed")

if __name__ == "__main__":
    main()
