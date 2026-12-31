#!/usr/bin/env python3
"""Compile and run the lean input test."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-lean-") as directory:
    binary = Path(directory) / "lean_input_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-I", str(root / "soma/src/game"),
        str(Path(__file__).with_name("lean_input_test.cpp")), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Lean input: PASS")
