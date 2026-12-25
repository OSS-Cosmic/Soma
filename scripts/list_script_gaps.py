#!/usr/bin/env python3
"""List the engine functions SOMA's scripts call that the port only stubs.

A script function without a native binding becomes a stub that returns 0, so a
gap is silent in play. Run the game once with HPL_LIST_STUBS=1 (reaching the
main menu is enough), then:

    scripts/list_script_gaps.py path/to/hpl.log [--game DIR] [--all]

Calls are matched by function name. "maybe" marks names that are also bound on
another class or overload, or that a script defines itself: the scripts may only
use that one. Functions that do not matter on
a PC build are left out unless --all is given.
"""
import argparse
import collections
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
PREFIX = "[hpl3 script] stub: "
# Deliberately not implemented.
IGNORED = re.compile(
    r"EyeTracker|EyeTrack|RichPresence|HeroStat|Achievement|UserAccount|ConsoleUser|EventDatabase|DebugDraw|"
    r"LightColor\b|Preload|Stream|TerrainCheap|VisibilityArea|Portal|Benchmark")
DEBUG_CLASSES = {"cDebugDraw", "iEyeTracker", "cLuxDebugHandler"}


def function_name(declaration):
    return re.search(r"(\w+)\s*\(", declaration).group(1)


def read_stubs(log):
    stubs = []
    for line in log.read_text(errors="replace").splitlines():
        if PREFIX not in line:
            continue
        text = line.split(PREFIX, 1)[1].strip()
        owner, sep, declaration = text.partition("::")
        if not sep or "(" in owner or " " in owner:
            owner, declaration = "", text
        stubs.append((owner, declaration))
    return stubs


def read_declared():
    """Every declared function name with its declarations per class ("" = global)."""
    text = (ROOT / "soma/src/game/Hpl3ScriptDeclarations.cpp").read_text()
    owners = collections.defaultdict(collections.Counter)
    def section(name):
        start = text.index(name + "[] = {")
        return text[start:text.index("\n};", start)]
    for owner, declaration in re.findall(r'\{"([^"]+)", "([^"]*\([^"]*)"\}', section("kMethods")):
        owners[function_name(declaration)][owner] += 1
    for declaration in re.findall(r'^\s*"([^"]*\([^"]*)"', section("kGlobalFunctions"), re.M):
        owners[function_name(declaration)][""] += 1
    return owners


def read_calls(game):
    """Function name -> script files calling it, for globals and for methods, and the names scripts define."""
    functions, methods, defined = collections.defaultdict(set), collections.defaultdict(set), set()
    for path in game.rglob("*.hps"):
        if path.name == "hps_api.hps":
            continue
        text = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', " ", path.read_text(errors="replace"), flags=re.S)
        defined.update(re.findall(r"^[ \t]*(?:[\w@<>&]+[ \t]+)+@?(\w+)[ \t]*\([^;{}()]*\)[^;{}()]*\{", text, flags=re.M))
        for dot, name in re.findall(r"(\.\s*)?\b(\w+)\s*\(", text):
            (methods if dot else functions)[name].add(path.name)
    return functions, methods, defined


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log", type=Path)
    parser.add_argument("--game", type=Path, default=ROOT / "build-premake/soma/Release")
    parser.add_argument("--all", action="store_true", help="include the functions left out on purpose")
    args = parser.parse_args()

    stubs = read_stubs(args.log)
    if not stubs:
        sys.exit(f"No stubs in {args.log}: was the game started with HPL_LIST_STUBS=1?")
    declared = read_declared()
    functions, methods, defined = read_calls(args.game)

    stub_owners = collections.defaultdict(set)
    declarations = collections.defaultdict(set)
    for owner, declaration in stubs:
        stub_owners[function_name(declaration)].add(owner)
        declarations[function_name(declaration)].add((owner, declaration))

    rows, ignored = [], 0
    for name, owners in stub_owners.items():
        for is_method, calls in ((False, functions), (True, methods)):
            hit = sorted(o for o in owners if bool(o) == is_method)
            if not hit or name not in calls:
                continue
            if not args.all and (IGNORED.search(name) or set(hit) <= DEBUG_CLASSES):
                ignored += 1
                continue
            total = sum(n for owner, n in declared[name].items() if bool(owner) == is_method)
            stubbed = sum(bool(owner) == is_method for owner, _ in declarations[name])
            bound = stubbed < total or name in defined
            rows.append((bool(bound), -len(calls[name]), name, hit, sorted(calls[name])))
    for maybe, count, name, owners, files in sorted(rows):
        where = ", ".join(files[:3]) + (", ..." if len(files) > 3 else "")
        owner = "/".join(o for o in owners[:3] if o) + ("/..." if len(owners) > 3 else "")
        print(f"{'maybe ' if maybe else '      '}{-count:4} {owner + '::' if owner else ''}{name}  ({where})")
    certain = sum(not r[0] for r in rows)
    print(f"\n{len(stubs)} stubs; {certain} called by scripts, {len(rows) - certain} maybe, {ignored} left out on purpose")


if __name__ == "__main__":
    main()
