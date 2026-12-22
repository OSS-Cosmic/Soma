#!/usr/bin/env python3
"""Compile and run the critter and backbone tail math regression tests."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-critter-") as directory:
    binary = Path(directory) / "critter_math_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-I", str(root / "soma/src/game"),
        str(Path(__file__).with_name("critter_math_test.cpp")), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Critter math: PASS")
