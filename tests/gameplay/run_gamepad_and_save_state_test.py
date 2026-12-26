#!/usr/bin/env python3
"""Compile and run the gamepad label and saved tone mapping tests."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="soma-gamepad-save-") as directory:
    binary = Path(directory) / "gamepad_and_save_state_test"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20",
        "-Wno-deprecated-declarations", "-I", str(root / "soma/src/game"), "-I", str(root / "HPL2/core/include"),
        str(Path(__file__).with_name("gamepad_and_save_state_test.cpp")),
        str(root / "soma/src/game/LuxStateArchive.cpp"),
        str(root / "HPL2/core/sources/scene/ToneMappingState.cpp"),
        str(root / "HPL2/core/sources/graphics/Color.cpp"),
        "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Gamepad labels and saved tone mapping: PASS")
