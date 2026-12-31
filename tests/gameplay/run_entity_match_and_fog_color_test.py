#!/usr/bin/env python3
"""Compile the saved entity lookup and the fog colour functions out of the sources and test them."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
functions = []
for file, pattern in (
        ("soma/src/game/LuxScriptState.cpp", r"^iLuxEntity\* cLuxScriptState::FindEntity\(.*?^}$"),
        ("HPL2/core/sources/scene/World.cpp", r"^static cColor ClampFogColor\(.*?^}$"),
        ("HPL2/core/sources/scene/World.cpp", r"^static float3 FogAbsorption\(.*?^}$")):
    text = (root / file).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
    match = re.search(pattern, text, re.M | re.S)
    if not match:
        sys.exit(f"{pattern} not found in {file}")
    functions.append(match.group())

with tempfile.TemporaryDirectory(prefix="soma-match-") as directory:
    binary = Path(directory) / "test"
    (Path(directory) / "entity_match_and_fog_color_functions.inc").write_text("\n\n".join(functions) + "\n")
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++17", "-g", "-fsanitize=address,undefined",
        "-Wall", "-Wextra", "-Werror", "-I", directory,
        str(Path(__file__).with_name("entity_match_and_fog_color_test.cpp")), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Saved entity lookup and fog colour: PASS")
