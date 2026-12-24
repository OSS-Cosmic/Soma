#!/usr/bin/env python3
"""Compile and run the lipsync file and animation rotation blend tests.

Arguments are passed on as .anno files to check.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
core = root / "HPL2/core"
with tempfile.TemporaryDirectory(prefix="soma-lipsync-") as directory:
    binary = Path(directory) / "lipsync_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-UNDEBUG",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
        "-I", str(core / "include"),
        str(Path(__file__).with_name("lipsync_test.cpp")),
        str(core / "sources/graphics/Lipsync.cpp"),
        str(core / "sources/system/Trace.cpp"), "-o", str(binary),
    ], check=True)
    # The suite runner imports this file, its arguments are not ours.
    files = sys.argv[1:] if __name__ == "__main__" else []
    subprocess.run([str(binary), *files], check=True)
print("Lipsync and rotation blend: PASS")
