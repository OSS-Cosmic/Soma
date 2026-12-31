#!/usr/bin/env python3
"""Compile the script timer functions out of LuxMap.cpp and test them."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
source = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "soma/src/game/LuxMap.cpp"
text = source.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
functions = []
for name in ("AddTimer", "RemoveTimer", "GetTimer", "SetTimerPaused", "RestartCurrentTimer", "UpdateTimers"):
    match = re.search(r"^[\w*]+ cLuxMap::%s\(.*?^}$" % name, text, re.M | re.S)
    if not match:
        sys.exit(f"cLuxMap::{name} not found in {source}")
    functions.append(match.group())

with tempfile.TemporaryDirectory(prefix="soma-timer-") as directory:
    binary = Path(directory) / "map_timer_test"
    (Path(directory) / "map_timer_functions.inc").write_text("\n\n".join(functions) + "\n")
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++17", "-g", "-fsanitize=address,undefined",
        "-Wall", "-Wextra", "-Werror", "-I", directory,
        str(Path(__file__).with_name("map_timer_test.cpp")), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Map timers: PASS")
