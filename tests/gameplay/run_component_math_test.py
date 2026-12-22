#!/usr/bin/env python3
"""Compile and run the production steering/tracking math regression tests."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-components-") as directory:
    binary = Path(directory) / "component_math_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-I", str(root / "soma/src/game"), "-I", str(root / "HPL2/core/include"),
        str(Path(__file__).with_name("component_math_test.cpp")),
        str(root / "HPL2/core/sources/system/Trace.cpp"), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Component tracking/steering math: PASS")
