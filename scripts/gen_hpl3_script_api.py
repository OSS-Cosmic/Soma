#!/usr/bin/env python3
"""Import the retail AngelScript declarations and script-only data layouts.

Native implementations live in class Reflect methods and explicit adapters.
The declaration inventory keeps unimplemented methods available to scripts
and provides the reference for API coverage checks.

Usage: scripts/gen_hpl3_script_api.py [path/to/hps_api.hps]
"""
import collections
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_API = os.path.join(ROOT, "build-premake", "soma", "Release", "hps_api.hps")
SUPPLEMENT = os.path.join(ROOT, "scripts", "hpl3_api_supplement.hps")
OUT = os.path.join(ROOT, "soma", "src", "game", "Hpl3ScriptDeclarations.cpp")
# Data struct layouts, shared with the hand-written bindings (Hpl3ScriptImGui.cpp).
OUT_STRUCTS = os.path.join(ROOT, "soma", "src", "game", "Hpl3ScriptApi_Structs.h")


def struct_member_init(struct, ctype, name):
    return "{nullptr}" if ctype == "void*" else "{}"


# Script value types backed by HPL2 engine classes with the same member layout
# (HPL2/core/include/gui/ImGuiTypes.h); their S_ name aliases the engine class.
ENGINE_VALUE_HEADER = os.path.join(ROOT, "HPL2", "core", "include", "gui", "ImGuiTypes.h")


# Script structs that are HPL2 engine classes with methods (public data first, so
# the script properties keep their offsets). Their methods live in MathReflect.cpp
# and PhysicsWorldReflect.cpp.
ENGINE_STRUCT_ALIASES = {
    "cPidControllerf": "hpl::cPidControllerf",
    "cPidControllerVec3": "hpl::cPidControllerVec3",
    "cCollideData": "hpl::cCollideData",
    "cScriptStringSet": "hpl3script::cScriptStringSet",
}


def engine_value_types():
    if not os.path.exists(ENGINE_VALUE_HEADER):
        return set()
    return set(re.findall(r"\bclass\s+(cImGui\w+)", open(ENGINE_VALUE_HEADER).read()))


# Engine classes (with a C++ class) that scripts also declare by value.
NATIVE_REF_STRUCTS = {"cBoundingVolume"}

# Reference types whose fields are bound by hand as real properties of the C++
# object (cLuxCritter::Reflect): no inert-object layout, no stub accessors.
NATIVE_FIELD_REFS = {"cLuxCritter"}

# Value types implemented by hand (HPL2 impl/ScriptMathTypes.cpp).
HANDWRITTEN_VALUE = {
    "tString", "tWString", "tID", "cVector2f", "cVector3f", "cVector4f",
    "cVector2l", "cVector3l", "cColor", "cMatrixf", "cQuaternion", "cPlanef",
    "cRect2f", "cRect2l",
}
# Classes with methods that are still plain data (value semantics in scripts).
EXTRA_STRUCTS = {
    "cCollideData",  # declared as script locals
    "cImGuiWindowData", "cImGuiGfx", "cImGuiFrameGfx", "cImGuiFont",
    "cPidControllerf", "cPidControllerVec3", "cLinearOscillation",
}

CPP_SCALAR = {
    "float": "float", "double": "double", "bool": "bool", "int": "int",
    "uint": "unsigned int", "int64": "long long", "uint64": "unsigned long long",
    "int8": "signed char", "uint8": "unsigned char", "int16": "short", "uint16": "unsigned short",
}
CPP_VALUE = {
    "tString": "std::string", "tWString": "std::wstring", "tID": "hpl3script::tID",
    "cVector2f": "hpl::cVector2f", "cVector3f": "hpl::cVector3f", "cVector4f": "hpl3script::cVector4f",
    "cVector2l": "hpl::cVector2l", "cVector3l": "hpl::cVector3l", "cColor": "hpl::cColor",
    "cMatrixf": "hpl3script::ScriptMatrix", "cQuaternion": "hpl::cQuaternion", "cPlanef": "hpl::cPlanef",
    "cRect2f": "hpl::cRect2f", "cRect2l": "hpl::cRect2l",
}


def scan_cpp_classes():
    """Script ref types that have a same-named C++ class: HPL2 engine classes
    (namespace hpl) and the game's Lux classes (global namespace)."""
    found = {}
    for root, pref, strip in ((os.path.join(ROOT, "soma", "src", "game"), "::", os.path.join(ROOT, "soma", "src", "game") + os.sep),
                              (os.path.join(ROOT, "HPL2", "core", "include"), "hpl::", os.path.join(ROOT, "HPL2", "core", "include") + os.sep)):
        for f in sorted(glob.glob(os.path.join(root, "**", "*.h"), recursive=True)):
            if os.path.basename(f).startswith("Hpl3Script"):
                continue
            t = open(f, encoding="latin1").read()
            for m in re.finditer(r"(template\s*<[^>]*>\s*)?\bclass\s+(?:alignas\([^)]*\)\s*)?(\w+)\s*(:[^;{]*)?\{", t):
                if m.group(1):
                    continue
                found.setdefault(m.group(2), (pref + m.group(2), f[len(strip):]))
    return found


def parse(path):
    text = open(path, encoding="latin1").read()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    lines = text.split("\n")
    classes, ifaces, enums = collections.OrderedDict(), collections.OrderedDict(), collections.OrderedDict()
    globs, consts, array_methods = [], [], []
    i = 0
    while i < len(lines):
        line = lines[i].strip()
        if line.startswith("template"):
            while not lines[i].startswith("class"):
                i += 1
            i += 1
            while not lines[i].startswith("}"):
                t = lines[i].strip()
                if t and "(" in t and t != "{":
                    array_methods.append(t.rstrip(";"))
                i += 1
            i += 1
            continue
        m = re.match(r"^(class|interface|enum)\s+(\w+)$", line)
        if m:
            kind, name = m.groups()
            body = []
            i += 1
            while lines[i].strip() != "{":
                i += 1
            i += 1
            while not lines[i].startswith("}"):
                t = lines[i].strip()
                if t:
                    body.append(t)
                i += 1
            i += 1
            if kind == "enum":
                vals = []
                for part in " ".join(body).split(","):
                    part = part.strip()
                    if not part:
                        continue
                    mm = re.match(r"(\w+)\s*(?:=\s*(.+))?$", part)
                    if mm:
                        vals.append((mm.group(1), mm.group(2)))
                enums[name] = vals
            else:
                meths = [b.rstrip(";") for b in body if "(" in b]
                props = [b.rstrip(";") for b in body if "(" not in b]
                target = classes if kind == "class" else ifaces
                if name in target:  # repeated block: merge
                    meths = target[name][0] + [x for x in meths if x not in target[name][0]]
                    props = target[name][1] + [x for x in props if x not in target[name][1]]
                target[name] = (meths, props)
            continue
        if line.endswith(";"):
            if line.startswith("const ") and "(" not in line:
                consts.append(line.rstrip(";"))
            elif "(" in line:
                globs.append(line.rstrip(";"))
        i += 1
    return classes, ifaces, enums, globs, consts, array_methods


def normalise(decl, class_names):
    d = re.sub(r"\s+", " ", decl).strip()
    # "Foo(const)" / "Foo(int a,  const)" -> "Foo() const" / "Foo(int a) const"
    d = re.sub(r"\(\s*const\s*\)", "() const", d)
    d = re.sub(r",\s*const\s*\)", ") const", d)
    d = re.sub(r",\s*\)", ")", d)  # "Foo(int a, )" (dump typo)
    # The dump splits constructor defaults: "aCol=cColor, 1, 1" was cColor(1, 1).
    d = re.sub(r"=\s*([A-Za-z_]\w*)((?:\s*,\s*-?[\d.]+f?)+)\s*(?=[,)])",
               lambda m: "=%s(%s)" % (m.group(1), ", ".join(x.strip() for x in m.group(2).split(",") if x.strip())), d)
    # Engine types are not reference counted, so auto handles cannot apply.
    d = d.replace("@+", "@")
    # "= cGuiMessageData" default -> "= cGuiMessageData()"
    def fix_default(m):
        ident = m.group(1)
        if ident in class_names:
            return "=%s()%s" % (ident, m.group(2))
        return m.group(0)
    d = re.sub(r"=\s*([A-Za-z_]\w*)\s*([,)])", fix_default, d)
    d = re.sub(r"=\s*(array\s*<[^>]*>)\s*([,)])", r"=\1()\2", d)
    return d


def split_top(s, sep=","):
    out, depth, cur, quote = [], 0, "", False
    for ch in s:
        if ch == '"':
            quote = not quote
        if not quote:
            if ch in "([":
                depth += 1
            elif ch in ")]":
                depth -= 1
            elif ch == sep and depth == 0:
                out.append(cur)
                cur = ""
                continue
        cur += ch
    if cur.strip():
        out.append(cur)
    return out


def parse_decl(d):
    """'float Foo(const cVector3f &in a, float b=1) const' ->
    (ret, name, [(const, type, mod, default)], is_const) or None."""
    depth = 0
    for i, ch in enumerate(d):
        if ch == "(":
            open_i = i
            break
    else:
        return None
    close_i = d.rfind(")")
    head = d[:open_i].strip()
    m = re.match(r"(.*?)([A-Za-z_]\w*)$", head)
    if not m:
        return None
    ret, name = m.group(1).strip(), m.group(2)
    params = []
    for p in split_top(d[open_i + 1:close_i]):
        p = p.strip()
        if not p or p == "void":
            continue
        default = None
        parts = split_top(p, "=")
        if len(parts) > 1:
            p, default = parts[0].strip(), "=".join(parts[1:]).strip()
        pm = re.match(r"(const\s+)?([\w:]+(?:<[^>]*>)?)\s*(&\s*inout|&\s*in|&\s*out|&|@\+|@)?\s*(const)?\s*(\w+)?$", p)
        if not pm:
            return None
        mod = (pm.group(3) or "").replace(" ", "")
        params.append((bool(pm.group(1) or pm.group(4)), pm.group(2), mod, default))
    return ret, name, params, d[close_i + 1:].strip() == "const"


def enum_values(vals):
    out, cur, known = [], -1, {}
    for name, expr in vals:
        if expr is None:
            cur += 1
        else:
            e = expr.strip()
            try:
                cur = int(e, 0)
            except ValueError:
                if e in known:
                    cur = known[e]
                else:
                    cur += 1
        known[name] = cur
        out.append((name, cur))
    return out


def cpp_member(asdecl, structs, enums, refs):
    # "cColor mColorBase" / "iPhysicsBody@ mpBody" / "const tString msX"
    d = asdecl.replace("const ", "").strip()
    m = re.match(r"([\w:]+)\s*(@?)\s*(\w+)$", d)
    if not m:
        return None
    typ, handle, name = m.groups()
    if handle or typ in refs:
        return ("void*", name, "%s@ %s" % (typ, name))
    if typ in CPP_SCALAR:
        return (CPP_SCALAR[typ], name, "%s %s" % (typ, name))
    if typ in CPP_VALUE:
        return (CPP_VALUE[typ], name, "%s %s" % (typ, name))
    if typ in structs:
        return ("S_" + typ, name, "%s %s" % (typ, name))
    if typ in enums:
        return ("int", name, "%s %s" % (typ, name))
    return None


def main():
    api = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_API
    classes, ifaces, enums, globs, consts, array_methods = parse(api)
    # Merge the supplement: new classes, extra members, extra globals.
    sc, si, se, sg, sk, _ = parse(SUPPLEMENT)
    for n, v in si.items():
        ifaces.setdefault(n, v)
    for n, (m, p) in sc.items():
        if n in classes:
            classes[n] = (classes[n][0] + [x for x in m if x not in classes[n][0]],
                          classes[n][1] + [x for x in p if x not in classes[n][1]])
        else:
            classes[n] = (m, p)
    globs += [g for g in sg if g not in globs]
    enums.update(se)  # a supplement enum replaces the dumped one
    class_names = set(classes) | set(ifaces)

    cpp_classes = scan_cpp_classes()
    # Data classes the scripts hold by handle ("cLuxEntityMessageData @apData")
    # are engine-owned reference types, not values.
    handle_used = set()
    declared_by_value = set()   # "cScriptStringSet setX;" in a script
    for f in glob.glob(os.path.join(os.path.dirname(os.path.abspath(api)), "**", "*.hps"), recursive=True):
        if os.path.abspath(f) == os.path.abspath(api):
            continue
        text = open(f, encoding="latin1").read()
        handle_used.update(re.findall(r"\b(\w+)\s*@", text))
        declared_by_value.update(re.findall(r"^\s*(c[A-Z]\w*)\s+[a-zA-Z_]\w*\s*[;=]", text, re.M))
    # Data classes the scripts also hold by handle become refcounted
    # reference types with a factory (same fields, heap allocated).
    # Classes returned or passed by value somewhere are value types too.
    by_value = set()
    all_decls = globs + [m for ms, _ in classes.values() for m in ms] + [m for ms, _ in ifaces.values() for m in ms]
    for d in all_decls:
        pd = parse_decl(normalise(d, set(classes) | set(ifaces)))
        if not pd:
            continue
        r = pd[0].replace("const ", "").strip()
        if r in classes and not r.endswith(("@", "&")):
            by_value.add(r)
        for c, t, mod, _ in pd[2]:
            if mod == "" and t in classes:
                by_value.add(t)
    for d in all_decls:  # engine declarations taking or returning handles
        handle_used.update(re.findall(r"\b(\w+)\s*@", d))
    structs = [n for n, (m, p) in classes.items()
               if n not in HANDWRITTEN_VALUE
               and ((p and not m) or n in EXTRA_STRUCTS
                    or ((n in by_value or n in declared_by_value) and n not in cpp_classes))]
    ref_structs = {n for n in structs if n in handle_used}
    struct_set = set(structs)
    refs = [n for n in classes if n not in HANDWRITTEN_VALUE and n not in struct_set]
    ref_set = set(refs)
    native_refs = {r: cpp_classes[r][0] for r in refs if r in cpp_classes}
    for v in engine_value_types():
        if v in struct_set:
            CPP_VALUE[v] = "hpl::%s" % v

    # Order structs so members are defined before use.
    deps = {}
    for s in structs:
        deps[s] = {t for p in classes[s][1] for t in re.findall(r"\w+", p) if t in struct_set and t != s}
    ordered, seen = [], set()
    def visit(s):
        if s in seen:
            return
        seen.add(s)
        for d in sorted(deps[s]):
            visit(d)
        ordered.append(s)
    for s in structs:
        visit(s)

    out = []
    w = out.append
    w("// GENERATED by scripts/gen_hpl3_script_api.py from SOMA's hps_api.hps. Do not edit.")
    w("// Regenerate: python3 scripts/gen_hpl3_script_api.py [<SOMA>/game/hps_api.hps]")
    w('#include "Hpl3ScriptApi.h"')
    w('#include "math/BoundingVolume.h"')
    w('#include "Hpl3ScriptApi_Structs.h"')
    w("")
    w("using namespace hpl;")
    w("")
    w("namespace hpl3script {")
    w("")
    sout = []
    sw = sout.append
    sw("// GENERATED by scripts/gen_hpl3_script_api.py from SOMA's hps_api.hps. Do not edit.")
    sw("// Value-type layouts of the HPL3 script API, shared by the bindings.")
    sw("#pragma once")
    sw('#include "Hpl3ScriptApi.h"')
    sw('#include "ScriptStringSet.h"')
    sw('#include "math/MathTypes.h"')
    sw('#include "graphics/Color.h"')
    sw('#include "gui/ImGuiTypes.h"')
    sw('#include "math/PidController.h"')
    sw('#include "physics/CollideData.h"')
    sw("#include <string>")
    sw("")
    sw("namespace hpl3script {")
    sw("")
    sw("// ---------------------------------------------------------------- data structs")
    struct_props = {}
    engine_values = engine_value_types()
    for s in ordered:
        members = []
        for p in classes[s][1]:
            cm = cpp_member(p, struct_set, enums, ref_set)
            if cm:
                members.append(cm)
            else:
                print("warning: struct %s: unsupported member '%s'" % (s, p), file=sys.stderr)
        struct_props[s] = members
        if s in engine_values:
            sw("using S_%s = hpl::%s;" % (s, s))
            continue
        if s in ENGINE_STRUCT_ALIASES:
            sw("using S_%s = %s;" % (s, ENGINE_STRUCT_ALIASES[s]))
            continue
        sw("struct S_%s {" % s)
        for ctype, name, _ in members:
            sw("  %s %s%s;" % (ctype, name, struct_member_init(s, ctype, name)))
        sw("};")
    sw("")
    sw("} // namespace hpl3script")
    with open(OUT_STRUCTS, "w") as f:
        f.write("\n".join(sout) + "\n")
    w("const TypeDecl kTypes[] = {")
    for n in classes:
        if n in HANDWRITTEN_VALUE:
            continue
        if n in struct_set:
            kind = "RefStruct" if n in ref_structs else "Struct"
            w('  {"%s", TypeKind::%s, sizeof(S_%s), &StructOps<S_%s>::Construct, &StructOps<S_%s>::Destruct, &StructOps<S_%s>::Copy, &StructOps<S_%s>::Assign},'
              % (n, kind, n, n, n, n, n))
        elif n in NATIVE_REF_STRUCTS and n in native_refs:
            # Engine class scripts also hold by value: refcounted copies of the
            # C++ object, so methods bound to the C++ class still apply.
            c = native_refs[n]
            w('  {"%s", TypeKind::RefStruct, sizeof(%s), &StructOps<%s>::Construct, &StructOps<%s>::Destruct, &StructOps<%s>::Copy, &StructOps<%s>::Assign},'
              % (n, c, c, c, c, c))
        else:
            w('  {"%s", TypeKind::Ref, 0, nullptr, nullptr, nullptr, nullptr},' % n)
    for n in ifaces:
        w('  {"%s", TypeKind::Interface, 0, nullptr, nullptr, nullptr, nullptr},' % n)
    w("};")
    w("const size_t kTypeCount = sizeof(kTypes) / sizeof(kTypes[0]);")
    w("")
    w("const EnumValueDecl kEnumValues[] = {")
    for e, vals in enums.items():
        for name, v in enum_values(vals):
            w('  {"%s", "%s", %d},' % (e, name, v))
    w("};")
    w("const size_t kEnumValueCount = sizeof(kEnumValues) / sizeof(kEnumValues[0]);")
    w("const char *const kEnumNames[] = {")
    for e in enums:
        w('  "%s",' % e)
    w("};")
    w("const size_t kEnumCount = sizeof(kEnumNames) / sizeof(kEnumNames[0]);")
    w("")
    w("const PropDecl kStructProps[] = {")
    for s in ordered:
        for _, name, asdecl in struct_props[s]:
            w('  {"%s", "%s", offsetof(S_%s, %s)},' % (s, asdecl, s, name))
    w("};")
    w("const size_t kStructPropCount = sizeof(kStructProps) / sizeof(kStructProps[0]);")
    w("")
    # Fields of script-only reference types (no C++ class): their objects are
    # always the inert object, so fields are real properties laid out inside it
    # (scripts use "obj.mvX += v", which accessors do not allow). Fields of
    # C++-backed types become stub get_/set_ accessors.
    w("// Field layouts of script-only reference types (inside the inert object).")
    field_props = []
    accessor_props = []
    for n in refs:
        if n in NATIVE_FIELD_REFS:
            continue
        members = []
        for p in classes[n][1]:
            cm = cpp_member(p, struct_set, enums, ref_set) if n not in native_refs else None
            if cm:
                members.append(cm)
            else:
                accessor_props.append((n, p))
        if members:
            w("struct R_%s {" % n)
            for ctype, name, _ in members:
                w("  %s %s;" % (ctype, name))
            w("};")
            w("static_assert(sizeof(R_%s) <= kNullObjectSize, \"R_%s exceeds the inert object\");" % (n, n))
            for _, name, asdecl in members:
                field_props.append((n, asdecl, "offsetof(R_%s, %s)" % (n, name)))
    w("const PropDecl kRefFieldProps[] = {")
    for n, asdecl, off in field_props:
        w('  {"%s", "%s", %s},' % (n, asdecl, off))
    w("};")
    w("const size_t kRefFieldPropCount = sizeof(kRefFieldProps) / sizeof(kRefFieldProps[0]);")
    w("")
    w("// Properties of C++-backed reference types: registered as stub get_/set_ accessors.")
    w("const MemberDecl kRefProps[] = {")
    for n, p in accessor_props:
        w('  {"%s", "%s"},' % (n, normalise(p, class_names).replace('"', '\\"')))
    w("};")
    w("const size_t kRefPropCount = sizeof(kRefProps) / sizeof(kRefProps[0]);")
    w("")
    w("const MemberDecl kMethods[] = {")
    for n, (meths, _) in classes.items():
        if n in ("tString", "tWString"):
            continue  # the tString add-on / HPL2 ScriptMathTypes.cpp provide these
        for m in meths:
            w('  {"%s", "%s"},' % (n, normalise(m, class_names).replace('"', '\\"')))
    w("};")
    w("const size_t kMethodCount = sizeof(kMethods) / sizeof(kMethods[0]);")
    w("")
    w("const MemberDecl kInterfaceMethods[] = {")
    for n, (meths, _) in ifaces.items():
        for m in meths:
            w('  {"%s", "%s"},' % (n, normalise(m, class_names).replace('"', '\\"')))
    w("};")
    w("const size_t kInterfaceMethodCount = sizeof(kInterfaceMethods) / sizeof(kInterfaceMethods[0]);")
    w("")
    w("const char *const kGlobalFunctions[] = {")
    for g in globs:
        w('  "%s",' % normalise(g, class_names).replace('"', '\\"'))
    w("};")
    w("const size_t kGlobalFunctionCount = sizeof(kGlobalFunctions) / sizeof(kGlobalFunctions[0]);")
    w("")
    # Inheritance is not in the dump: infer it from method sets. A class whose
    # methods contain every method of an i-prefixed base is treated as derived.
    w("// Inferred inheritance (derived, base) for handle casts.")
    w("const MemberDecl kCasts[] = {")
    msets = {n: set(normalise(m, class_names) for m in classes[n][0]) for n in refs}
    bases = [b for b in refs if b.startswith("i") and len(msets[b]) >= 1]
    ncast = 0
    for d in refs:
        for b in bases:
            if b != d and msets[b] <= msets[d]:
                w('  {"%s", "%s"},' % (d, b))
                ncast += 1
    w("};")
    w("const size_t kCastCount = sizeof(kCasts) / sizeof(kCasts[0]);")
    w("")
    w("} // namespace hpl3script")
    w("")
    open(OUT, "w").write("\n".join(out))
    print("inferred %d casts" % ncast)
    print("wrote %s: %d ref types, %d structs, %d interfaces, %d enums, %d methods, %d globals, %d consts"
          % (os.path.relpath(OUT, ROOT), len(refs), len(structs), len(ifaces), len(enums),
             sum(len(m) for m, _ in classes.values()), len(globs), len(consts)))


if __name__ == "__main__":
    main()
