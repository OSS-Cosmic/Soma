#!/usr/bin/env python3
"""LoadAnimation prefers the shipped .anm over a newer .dae_anim and never overwrites it."""
import os
from pathlib import Path
import shlex
import shutil
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2] / "build-premake"
SOURCE = BUILD / "soma/Release/entities/character/player/hands/animations/event_look_at_hands_1_3"


def embedded_mesh(flags):
    # No geometry. Two clips make a missed bounds table corrupt the next header.
    data = bytearray(struct.pack("<5I?II", 0x76034569, 8, flags, 0, 2, False, 0, 2))
    for duration in (1.25, -9999999.0):
        data += b"fan.dae\0" + struct.pack("<fi", duration, 1)
        if flags & 2:
            data += struct.pack("<i", 1)
        data += b"joint2\0" + struct.pack("<hi8f", 3, 1, 0, 0, 0, 0, 0, 0, 0, 1)
        if flags & 2:
            data += struct.pack("<7f", 0, -1, -1, -1, 1, 1, 1)
    return data


def main():
    commands = subprocess.check_output(
        ["make", "-f", "Soma.make", "-Bn", "verbose=1", "config=release"],
        cwd=BUILD, text=True).splitlines()
    compile_args = shlex.split(next(line for line in commands if line.startswith("g++ ")
                                    and line.endswith('/Main.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        obj, exe = tmp / "anim.o", tmp / "anim"
        subprocess.run([*compile_args[:compile_args.index("-o")], "-g0", "-o", obj,
                        "-c", HERE / "anim_cache.cpp"], cwd=BUILD, check=True)
        subprocess.run([*link[:2], exe, obj, *(arg for arg in link[3:] if not arg.endswith(".o"))],
                       cwd=BUILD, check=True)
        (tmp / "plain.msh").write_bytes(embedded_mesh(0))
        (tmp / "bounds.msh").write_bytes(embedded_mesh(3))
        anm, dae = tmp / "shipped.anm", tmp / "shipped.dae_anim"
        shutil.copyfile(SOURCE.with_suffix(".anm"), anm)
        shutil.copyfile(SOURCE.with_suffix(".dae_anim"), dae)
        # Shipped layout: the .anm is slightly older than its source.
        os.utime(anm, (1_000_000_000, 1_000_000_000))
        os.utime(dae, (1_000_000_100, 1_000_000_100))
        subprocess.run([exe], cwd=tmp, check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs")))


if __name__ == "__main__":
    main()
