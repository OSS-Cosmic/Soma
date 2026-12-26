#!/usr/bin/env python3
"""Compile and run the voice filter and soundscape level tests."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-sound-") as directory:
    binary = Path(directory) / "voice_and_soundscape_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(root / "soma/src/game"), "-I", str(root / "HPL2/core/include"),
        str(Path(__file__).with_name("voice_and_soundscape_test.cpp")),
        "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Voice filter and soundscape levels: PASS")
