#!/usr/bin/env python3
"""Compile and run the undergrowth placement and vertex sway tests."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-undergrowth-") as directory:
    binary = Path(directory) / "undergrowth_and_sway_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(root / "soma/slang"), "-I", str(root / "HPL2/core/include"),
        str(Path(__file__).with_name("undergrowth_and_sway_test.cpp")),
        "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Undergrowth placement and sway: PASS")
