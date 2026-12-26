#!/usr/bin/env python3
"""
mapdelta -- author, apply and inspect SOMA .map_delta / .ent_delta patches.

SOMA .hpm maps and their .hpm_<Track> files are converted using the same
HpmMapAdapter as the runtime. A C++ compiler is required on first use; the
standalone converter is cached in the system temporary directory.

Keep a pristine copy BEFORE editing, then compare game roots:

    python3 scripts/mapdelta.py diff /path/to/pristine build-premake/soma/Release --out deltas
    python3 scripts/mapdelta.py show deltas
    python3 scripts/mapdelta.py apply build-premake/soma/Release deltas --in-place

Only distribute deltas/, never the original or reconstructed game files.
Existing .mapdelta-orig or editor .redux_bak backups are used as the base for
SOMA maps, independently for the main file and each track. Without backups,
comparing a folder to itself cannot recover edits already made.

For SOMA, apply validates and installs runtime overlays beside the .hpm files;
it does not bake edits into tracks. With --out, it also copies the base map and
tracks for a LOCAL preview. These copied assets must not be distributed.
The runtime must have deltas enabled and the overlay directory registered.
Editor sessions load tracks rather than overlays. To see or edit a patched map in
the level editor, write its delta into the working copy's tracks first:

    python3 scripts/mapdelta.py bake build-premake/soma/Release deltas [--map 01_02]

bake keeps each original as <file>.mapdelta-orig, renames the overlay installed
beside the map to <map>.map_delta.baked so the game does not apply it twice, and
refuses maps holding edits that are not in the delta. The result contains game
data: keep it in the working copy. diff turns it back into the same delta.

Legacy .map/.ent apply reconstructs XML. --backup preserves originals as
<file>.mapdelta-orig for repeatable application and single-folder diffing.

The format expresses object attributes, user variables, object additions and
removals, plus map fog/skybox attributes. Terrain, detail mesh batches, exposure
areas, other global settings and arbitrary nested XML edits are not represented.
Files that exist only in the modified folder (a new .ent prefab, say) are copied
into the delta tree beside the patches, unless --no-new-files is given; deploy.sh
ships every non-delta file of an overlay as-is. Textures that shipped files name
and the base game lacks (baked light textures) are copied too. A file identical to
any base game file is refused. Files the modified folder lists in its
.redux_overlay_manifest were placed there by deploy.sh; they are copied only when
the delta tree already holds them, and are never pruned.
diff also writes generation-report.json into the delta tree. Added objects can
include asset-derived values; review generated patches before redistribution.

Edited game scripts (.hps) are carried as text patches: diff writes a unified
diff beside the deltas as <script>.hps_patch, holding only the changed lines
and their context, never the whole script. apply patches the script itself
(there is no runtime loader for these), so deploy.sh bakes them in every mode;
`apply --text-only` handles the text patches and leaves the map/entity deltas
alone. A patch records the SHA-256 of the script it was made from: a different
base is patched by context where every hunk still matches, and refused, with
the script left untouched, where one does not.

"""

import argparse
import difflib
import filecmp
import glob
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import copy
import os
import re
import shutil
import sys
import xml.etree.ElementTree as ET

# --------------------------------------------------------------------------
# Format constants -- must match HPL2/core/include/resources/XmlDelta.h
# --------------------------------------------------------------------------

FORMAT_VERSION = 1

# First ID handed to an <Add>ed object. Well above anything the editor's dense
# counter produces, so added objects never collide with base IDs (save games
# persist entity state against those IDs).
FIRST_ADD_ID = 1000000

# Object categories under <MapContents>. "Misc" (<Compound>) is omitted because
# cWorldLoaderHplMap never reads it; "StaticObjectCombos" is derived data keyed
# on static object IDs and is maintained by the applier, not diffed.
MAP_CATEGORIES = ["StaticObjects", "Primitives", "Decals", "Entities"]

# Object categories under <ModelData> in a .ent file. "Entities" holds the
# attached lights, billboards, particle systems and sounds -- present in 903 of
# the 909 shipped .ent files, and where most entity edits actually land.
ENT_CATEGORIES = ["Mesh", "Bones", "Shapes", "Bodies", "Joints", "Animations", "Entities"]

# Attributes with no meaning to the game loader, or that index into per-file
# tables a delta must not depend on. Excluded from comparison, stripped from
# added objects.
IGNORED_ATTRIBUTES = {"Group", "GUID", "FileIndex", "MaterialIndex"}

# The two spellings of the per-object variable block.
USER_VAR_TAGS = ("UserVariables", "UserDefinedVariables")

# Float tolerance. The engine writes floats with "%g" -- 6 significant digits --
# so the representation error grows with magnitude: ~5e-4 at |v|=100, ~5e-3 at
# |v|=1000. A purely absolute epsilon therefore reports phantom edits on the
# large world coordinates real maps use. Scale it, keeping an absolute floor for
# values near zero. The relative term stays well above the format's own noise
# floor (~5e-6) and well below any edit a human would make.
FLOAT_EPSILON = 1e-4
FLOAT_EPSILON_RELATIVE = 1e-5

# How each category's file index resolves to a literal path attribute. Mirrors
# the fallbacks in cWorldLoaderHplMap: an object whose index is absent or
# negative is loaded from these attributes instead.
FILE_INDEX_RULES = {
    "StaticObjects": ("FileIndex", "FileIndex_StaticObjects", "MeshFilename"),
    "Entities":      ("FileIndex", "FileIndex_Entities",      "Filename"),
    "Decals":        ("MaterialIndex", "FileIndex_Decals",    "Material"),
}


def hpm_converter():
    """Compile a cached, standalone copy of the engine's XML converter."""
    repo = Path(__file__).resolve().parent.parent
    sources = [repo / "scripts/mapdelta_hpm.cpp",
               repo / "HPL2/core/sources/resources/HpmMapAdapter.cpp",
               repo / "HPL2/extern/tinyxml2/tinyxml2.cpp"]
    headers = [repo / "HPL2/core/include/resources/HpmMapAdapter.h",
               repo / "HPL2/extern/tinyxml2/tinyxml2.h"]
    key = hashlib.sha256(b"".join(p.read_bytes() for p in sources + headers)).hexdigest()[:16]
    cache = Path(tempfile.gettempdir()) / ("soma-mapdelta-%s" % os.getuid())
    cache.mkdir(mode=0o700, exist_ok=True)
    executable = cache / key
    if not executable.exists():
        try:
            with tempfile.TemporaryDirectory(dir=cache) as build:
                output = Path(build) / "converter"
                subprocess.run([os.environ.get("CXX", "c++"), "-std=c++11", "-O2",
                                "-I" + str(repo / "HPL2/core/include"),
                                "-I" + str(repo / "HPL2/extern/tinyxml2"),
                                *map(str, sources), "-o", str(output)],
                               check=True, capture_output=True)
                os.replace(output, executable)
        except (OSError, subprocess.CalledProcessError) as error:
            raise DeltaError("could not build the SOMA converter (requires a C++ compiler): %s %s"
                             % (error, (getattr(error, "stderr", None) or b"").decode(errors="replace")))
    return executable


def run_hpm_converter(*arguments):
    try:
        return subprocess.run([str(hpm_converter()), *map(str, arguments)],
                              check=True, capture_output=True).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise DeltaError("SOMA conversion failed: %s %s"
                         % (error, (getattr(error, "stderr", None) or b"").decode(errors="replace")))


def load_hpm(path, mode="current"):
    """The HPL2 tree of a split map. mode: "current", "pristine" (backups
    first) or "editor" (pristine, holding only what the editor can edit)."""
    try:
        return ET.ElementTree(ET.fromstring(run_hpm_converter(path, mode)))
    except ET.ParseError as error:
        raise DeltaError("SOMA conversion of '%s' gave invalid XML: %s" % (path, error))


class DeltaError(Exception):
    pass


# --------------------------------------------------------------------------
# XML helpers
# --------------------------------------------------------------------------

# A closing attribute quote run straight into the next attribute name, e.g.
# `Time="0 "Speed="1"` or `Material=""Name="x"`. Several retail AMFP .ent files
# ship like this; TinyXML (what the engine loads with) accepts it, expat does not.
_GLUED_ATTRIBUTE = re.compile(rb'''(=\s*(?:"[^"<]*"|'[^'<]*'))(?=[A-Za-z_:])''')


def parse_xml(path):
    try:
        return ET.parse(path)
    except ET.ParseError as e:
        error = e
    with open(path, "rb") as f:
        data = f.read()
    repaired = _GLUED_ATTRIBUTE.sub(rb"\1 ", data)
    if repaired != data:
        try:
            return ET.ElementTree(ET.fromstring(repaired))
        except ET.ParseError:
            pass
    raise DeltaError("could not parse '%s': %s" % (path, error))


def indent(elem, level=0):
    """In-place pretty printer -- ElementTree has no equivalent before 3.9."""
    pad = "\n" + "    " * level
    if len(elem):
        if not elem.text or not elem.text.strip():
            elem.text = pad + "    "
        for child in elem:
            indent(child, level + 1)
        if not child.tail or not child.tail.strip():
            child.tail = pad
    if level and (not elem.tail or not elem.tail.strip()):
        elem.tail = pad


def write_xml(root, path):
    indent(root)
    os.makedirs(os.path.dirname(os.path.abspath(path)) or ".", exist_ok=True)
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=False)


def values_equal(a, b):
    """
    Attribute values round-trip through the editor's float formatting, so "0"
    and "1e-011" and "1.00001" must not read as edits. Compare numerically when
    both sides are numeric tuples of the same arity, textually otherwise.
    """
    if a == b:
        return True

    # Asset paths compare by their root-relative form.
    if "/" in a or "\\" in a or "/" in b or "\\" in b:
        return normalize_asset_path(a) == normalize_asset_path(b)

    ta, tb = a.split(), b.split()
    if not ta or len(ta) != len(tb):
        return False

    try:
        for x, y in zip(ta, tb):
            fx, fy = float(x), float(y)
            tolerance = max(FLOAT_EPSILON, FLOAT_EPSILON_RELATIVE * max(abs(fx), abs(fy)))
            if abs(fx - fy) > tolerance:
                return False
        return True
    except ValueError:
        return False


def normalize_asset_path(value):
    """
    Collapse an asset path to its root-relative form.

    The editor sometimes writes a path relative to the wrong root, producing
    long "../../.." prefixes (66 levels deep in real maps). The engine resolves
    assets by bare filename through cFileSearcher, so these still load and the
    corruption goes unnoticed -- but it is the same asset, and a delta must
    neither report it as a change nor propagate it.
    """
    if "/" not in value and "\\" not in value:
        return value

    parts = [p for p in value.replace("\\", "/").split("/") if p not in ("", ".", "..")]
    return "/".join(parts)


def find_user_vars(elem):
    for tag in USER_VAR_TAGS:
        found = elem.find(tag)
        if found is not None:
            return found
    return None


def get_user_vars(elem):
    block = find_user_vars(elem)
    if block is None:
        return {}
    return {v.get("Name"): v.get("Value", "") for v in block.findall("Var") if v.get("Name")}


# --------------------------------------------------------------------------
# One side of a diff / the target of an apply
# --------------------------------------------------------------------------

class Document:
    """A parsed .map or .ent, plus the lookups both diff and apply need."""

    def __init__(self, path, pristine=False, tree=None):
        self.path = path
        if tree is not None:
            self.tree = tree
        elif str(path).lower().endswith(".hpm"):
            self.tree = load_hpm(path, "pristine" if pristine else "current")
        else:
            self.tree = parse_xml(path)
        self.root = self.tree.getroot()

        data = self.root.find("MapData")
        if data is not None:
            self.kind = "map"
            self.data = data
            self.contents = data.find("MapContents")
            self.categories = MAP_CATEGORIES
        else:
            data = self.root.find("ModelData")
            if data is None:
                raise DeltaError("'%s' has neither a <MapData> nor a <ModelData> element" % path)
            self.kind = "ent"
            self.data = self.root
            self.contents = data
            self.categories = ENT_CATEGORIES

        if self.contents is None:
            raise DeltaError("'%s' has no contents element" % path)

        self.file_indices = {}
        for _, index_tag, _ in FILE_INDEX_RULES.values():
            self.file_indices[index_tag] = self._load_file_index(index_tag)

    def _load_file_index(self, tag):
        elem = self.contents.find(tag)
        if elem is None:
            return {}
        table = {}
        for f in elem:
            try:
                table[int(f.get("Id", "-1"))] = f.get("Path", "")
            except ValueError:
                continue
        return table

    # ----------------------------------------------------------------

    def objects(self, category):
        """Objects of one category, keyed by ID."""
        parent = self.contents.find(category)
        if parent is None:
            return {}

        out = {}
        for obj in parent:
            raw = obj.get("ID")
            if raw is None:
                continue
            try:
                obj_id = int(raw)
            except ValueError:
                continue

            # Runtime-generated detail mesh instances use ID=-1. They have no
            # stable delta identity and must never shadow a real map object.
            if obj_id < 0:
                continue

            # IDs are the match key, so a duplicate would make every operation
            # against it ambiguous. The editor does not produce these; a
            # hand-merged file can.
            if obj_id in out:
                warn("%s: duplicate %s ID %d ('%s' and '%s') -- only the last is used"
                     % (self.path, category, obj_id,
                        out[obj_id].get("Name", "?"), obj.get("Name", "?")))
            out[obj_id] = obj
        return out

    def category_element(self, category, create=False):
        parent = self.contents.find(category)
        if parent is None and create:
            parent = ET.SubElement(self.contents, category)
        return parent

    def resolve_file_path(self, obj, category):
        """
        The literal-path attribute an object's file index stands for.
        Returns (attribute_name, path) or None.
        """
        rule = FILE_INDEX_RULES.get(category)
        if rule is None:
            return None

        index_attr, index_tag, path_attr = rule
        raw = obj.get(index_attr)
        if raw is None:
            return None

        try:
            index = int(raw)
        except ValueError:
            return None
        if index < 0:
            return None

        path = self.file_indices[index_tag].get(index)
        if path is None:
            warn("'%s' has %s %d, out of range of %s"
                 % (obj.get("Name", "?"), index_attr, index, index_tag))
            return None

        return path_attr, path

    def normalized_attributes(self, obj, category):
        """Comparable attribute set: indices replaced by the path they resolve
        to, editor bookkeeping dropped."""
        attrs = {k: v for k, v in obj.attrib.items() if k not in IGNORED_ATTRIBUTES}

        resolved = self.resolve_file_path(obj, category)
        if resolved:
            attrs[resolved[0]] = resolved[1]

        return attrs

    def all_names(self):
        return set(self.objects_by_name())

    def objects_by_name(self):
        names = {}
        for category in self.contents:
            for obj in category:
                name = obj.get("Name")
                if name:
                    names.setdefault(name.lower(), []).append(obj)
        return names

    def save(self, path):
        write_xml(self.root, path)


def warn(message):
    print("WARNING: %s" % message, file=sys.stderr)


# --------------------------------------------------------------------------
# Diff
# --------------------------------------------------------------------------

def _copy_added_object(obj, category, modified):
    """
    Copy an object out of the modified document into an <Add> block: strip the
    map's own bookkeeping and swap the file index for the literal path the
    loader accepts, so the added object does not depend on the base map's index
    tables (the editor renumbers them on every save).
    """
    result = ET.Element(obj.tag)
    for name, value in obj.attrib.items():
        # ID is assigned by the applier, from a range that cannot collide.
        if name == "ID" or name in IGNORED_ATTRIBUTES:
            continue
        result.set(name, normalize_asset_path(value))

    resolved = modified.resolve_file_path(obj, category)
    if resolved:
        result.set(resolved[0], resolved[1])

    # Carry the variable block across verbatim. <DecalMesh> is deliberately not
    # copied: it is baked geometry the loader rebuilds from the transform.
    block = find_user_vars(obj)
    if block is not None:
        result.append(copy.deepcopy(block))

    return result


def _diff_category(category, base, modified, delta_root, witness):
    base_objects = base.objects(category)
    modified_objects = modified.objects(category)
    ops = 0

    # Objects the modification deleted
    for obj_id in sorted(set(base_objects) - set(modified_objects)):
        op = ET.SubElement(delta_root, "Remove")
        op.set("Category", category)
        op.set("ID", str(obj_id))
        if witness:
            op.set("Name", base_objects[obj_id].get("Name", ""))
        ops += 1

    # Objects that survived, with changed attributes or variables
    for obj_id in sorted(set(base_objects) & set(modified_objects)):
        old, new = base_objects[obj_id], modified_objects[obj_id]

        # XML tags select the loader's object type; attributes cannot change it.
        if old.tag != new.tag:
            op = ET.SubElement(delta_root, "Remove", {"Category": category, "ID": str(obj_id)})
            if witness:
                op.set("Name", old.get("Name", ""))
            add = ET.SubElement(delta_root, "Add", {"Category": category})
            add.append(_copy_added_object(new, category, modified))
            ops += 2
            continue

        old_attrs = base.normalized_attributes(old, category)
        new_attrs = modified.normalized_attributes(new, category)
        changed = {k: v for k, v in new_attrs.items()
                   if k not in old_attrs or not values_equal(old_attrs[k], v)}
        # Attributes the modified file no longer has. ID is the match key and is
        # never removed. Ignored attributes never reach either map, so an editor
        # dropping a GUID or a FileIndex cannot produce a RemoveAttr.
        removed_attrs = sorted(k for k in old_attrs if k not in new_attrs and k != "ID")

        old_vars, new_vars = get_user_vars(old), get_user_vars(new)
        changed_vars = {k: v for k, v in new_vars.items()
                        if k not in old_vars or not values_equal(old_vars[k], v)}
        removed_vars = sorted(set(old_vars) - set(new_vars))

        if not changed and not removed_attrs and not changed_vars and not removed_vars:
            continue

        op = ET.SubElement(delta_root, "Modify")
        op.set("Category", category)
        op.set("ID", str(obj_id))
        if witness:
            op.set("Name", old.get("Name", ""))

        if changed:
            set_attr = ET.SubElement(op, "SetAttr")
            for name in sorted(changed):
                set_attr.set(name, normalize_asset_path(changed[name]))

        for name in removed_attrs:
            ET.SubElement(op, "RemoveAttr", {"Name": name})

        for name in sorted(changed_vars):
            ET.SubElement(op, "SetVar", {"Name": name, "Value": changed_vars[name]})
        for name in removed_vars:
            ET.SubElement(op, "RemoveVar", {"Name": name})

        ops += 1

    # Objects the modification introduced
    added = sorted(set(modified_objects) - set(base_objects))
    if added:
        add = ET.SubElement(delta_root, "Add")
        add.set("Category", category)
        for obj_id in added:
            add.append(_copy_added_object(modified_objects[obj_id], category, modified))
            ops += 1

    return ops


def _diff_root_data(base, modified, delta_root):
    """Attribute overrides on <MapData> (fog, skybox, ...)."""
    op = None
    for name, value in sorted(modified.data.attrib.items()):
        old = base.data.get(name)
        if old is not None and values_equal(old, value):
            continue
        if op is None:
            op = ET.SubElement(delta_root, "SetMapData")
        op.set(name, value)

    return 1 if op is not None else 0


def _diff_root_vars(base, modified, delta_root):
    """An .ent's <UserDefinedVariables> hang off the root, not off an object."""
    # The block's own attributes (EntityType / EntitySubType) select which engine
    # loader builds the entity. The format has no operation for them, so say so
    # rather than dropping the change on the floor.
    old_block, new_block = find_user_vars(base.data), find_user_vars(modified.data)
    if old_block is not None and new_block is not None:
        if dict(old_block.attrib) != dict(new_block.attrib):
            warn("%s: <%s> attributes changed (%s -> %s); a delta cannot express "
                 "this, ship the .ent itself"
                 % (modified.path, new_block.tag,
                    dict(old_block.attrib), dict(new_block.attrib)))

    old_vars, new_vars = get_user_vars(base.data), get_user_vars(modified.data)
    ops = 0

    for name in sorted(new_vars):
        if name not in old_vars or not values_equal(old_vars[name], new_vars[name]):
            ET.SubElement(delta_root, "SetVar", {"Name": name, "Value": new_vars[name]})
            ops += 1

    for name in sorted(set(old_vars) - set(new_vars)):
        ET.SubElement(delta_root, "RemoveVar", {"Name": name})
        ops += 1

    return ops


def diff_file(base_path, modified_path, name=None, priority=0, target=None, witness=True):
    """Returns (delta_root, op_count). op_count 0 means the files are equivalent."""
    return diff_documents(Document(base_path, pristine=True), Document(modified_path),
                          name, priority, target or os.path.basename(base_path), witness)


def diff_documents(base, modified, name=None, priority=0, target="", witness=True):
    if base.kind != modified.kind:
        raise DeltaError("'%s' and '%s' are different kinds of document"
                         % (base.path, modified.path))

    root = ET.Element("MapDelta" if base.kind == "map" else "EntDelta")
    root.set("Version", str(FORMAT_VERSION))
    root.set("Target", target)
    if name:
        root.set("Name", name)
    if priority:
        root.set("Priority", str(priority))

    ops = 0
    if base.kind == "map":
        ops += _diff_root_data(base, modified, root)
    else:
        ops += _diff_root_vars(base, modified, root)

    for category in base.categories:
        ops += _diff_category(category, base, modified, root, witness)

    return root, ops


# --------------------------------------------------------------------------
# Apply -- mirrors ApplyXmlDelta in HPL2/core/sources/resources/XmlDelta.cpp
# --------------------------------------------------------------------------

class Stats:
    def __init__(self):
        self.added = self.modified = self.removed = self.skipped = 0
        self.kept = 0  # removed-then-re-added shapes left as in the base file

    def add(self, other):
        self.added += other.added
        self.modified += other.modified
        self.removed += other.removed
        self.skipped += other.skipped
        self.kept += other.kept

    def __str__(self):
        text = "%d added, %d modified, %d removed, %d skipped" % (
            self.added, self.modified, self.removed, self.skipped)
        if self.kept:
            text += ", %d base shape(s) kept" % self.kept
        return text


def _resolve_op_target(document, op, op_name, objects_cache):
    """
    Resolve the object an op points at and check the optional Name / GUID
    witnesses. A mismatch means the base file has changed under the delta, so
    the op is refused rather than applied to the wrong object.
    """
    category = op.get("Category")
    raw_id = op.get("ID")
    if not category or raw_id is None:
        warn("<%s> needs both a Category and an ID" % op_name)
        return None, None, None

    try:
        obj_id = int(raw_id)
    except ValueError:
        warn("<%s> has a non-numeric ID '%s'" % (op_name, raw_id))
        return None, None, None

    if category not in objects_cache:
        objects_cache[category] = document.objects(category)
    obj = objects_cache[category].get(obj_id)

    if obj is None:
        warn("<%s> target %s ID %d does not exist in the base file" % (op_name, category, obj_id))
        return None, None, None

    wanted = op.get("Name")
    if wanted:
        actual = obj.get("Name", "")
        if actual.lower() != wanted.lower():
            warn("<%s> target %s ID %d is named '%s', delta expected '%s'. Skipping."
                 % (op_name, category, obj_id, actual, wanted))
            return None, None, None

    wanted = op.get("GUID")
    if wanted:
        actual = obj.get("GUID", "")
        if actual and actual.lower() != wanted.lower():
            warn("<%s> target %s ID %d has GUID '%s', delta expected '%s'. Skipping."
                 % (op_name, category, obj_id, actual, wanted))
            return None, None, None

    return category, obj_id, obj


def _remove_id_from_combos(document, obj_id):
    """A removed static object must also leave any combine group it was part of,
    or cWorldLoaderHplMap warns once per missing id."""
    combos = document.contents.find("StaticObjectCombos")
    if combos is None:
        return

    for combo in combos:
        raw = combo.get("ObjIds")
        if not raw:
            continue
        kept = [t for t in raw.split() if t != str(obj_id)]
        if len(kept) != len(raw.split()):
            combo.set("ObjIds", " ".join(kept))


def _apply_var_ops(target, op):
    for sub in op:
        if sub.tag == "SetVar":
            name = sub.get("Name")
            if not name:
                warn("<SetVar> without a Name")
                continue

            block = find_user_vars(target)
            if block is None:
                block = ET.SubElement(target, USER_VAR_TAGS[0])

            var = next((v for v in block.findall("Var") if v.get("Name") == name), None)
            if var is None:
                var = ET.SubElement(block, "Var", {"Name": name})
            var.set("Value", sub.get("Value", ""))

        elif sub.tag == "RemoveVar":
            name = sub.get("Name")
            block = find_user_vars(target)
            if not name or block is None:
                continue
            var = next((v for v in block.findall("Var") if v.get("Name") == name), None)
            if var is not None:
                block.remove(var)


def apply_delta(document, delta_root, next_add_id):
    """Applies one delta to a parsed Document, in place.
    Returns (stats, next_add_id)."""
    stats = Stats()

    try:
        version = int(delta_root.get("Version", FORMAT_VERSION))
    except ValueError:
        version = FORMAT_VERSION
    if version > FORMAT_VERSION:
        raise DeltaError("delta has format version %d, this tool understands %d"
                         % (version, FORMAT_VERSION))

    objects_cache = {}
    names_in_use = document.objects_by_name()
    # (category, lower-case name) -> ID of an object a <Remove> took out. An
    # <Add> of the same name in the same category is a replacement and keeps
    # that ID, so whatever refers to it (a body's shapes, a joint's bodies)
    # still resolves.
    removed_ids = {}
    # lower-case name -> (element, index) of a collision shape a <Remove> took
    # out. The generated .ent deltas remove and re-add shapes they never meant
    # to change, and the re-added copies carry an editor's garbage: denormal
    # or huge RelativeTranslation/RelativeScale (which the loader reads), a
    # box depth replaced by its width. Re-adding a removed shape by name keeps
    # the base game's shape.
    removed_shapes = {}

    for op in delta_root:
        tag = op.tag

        if tag == "SetMapData":
            document.data.attrib.update(op.attrib)
            stats.modified += 1

        elif tag in ("SetVar", "RemoveVar"):
            wrapper = ET.Element("Modify")
            wrapper.append(copy.deepcopy(op))
            _apply_var_ops(document.data, wrapper)
            stats.modified += 1

        elif tag == "Remove":
            category, obj_id, obj = _resolve_op_target(document, op, "Remove", objects_cache)
            if obj is None:
                stats.skipped += 1
                continue

            if category == "StaticObjects":
                _remove_id_from_combos(document, obj_id)

            shape_parent = document.category_element(category)
            if category == "Shapes" and obj.get("Name"):
                removed_shapes[obj.get("Name").lower()] = (obj, list(shape_parent).index(obj))
            shape_parent.remove(obj)
            del objects_cache[category][obj_id]
            if obj.get("Name"):
                removed_ids[(category, obj.get("Name").lower())] = obj_id
            same = names_in_use.get(obj.get("Name", "").lower(), [])
            if obj in same:
                same.remove(obj)
            stats.removed += 1

        elif tag == "Modify":
            category, obj_id, obj = _resolve_op_target(document, op, "Modify", objects_cache)
            if obj is None:
                stats.skipped += 1
                continue

            for set_attr in op.findall("SetAttr"):
                for name, value in set_attr.attrib.items():
                    if name != "ID":
                        obj.set(name, value)

                # Every loader prefers an object's file index over its literal
                # path attribute whenever the index is present, so repointing an
                # object at a different mesh/entity/material only takes effect
                # once the competing index is gone.
                if set_attr.get("Filename") is not None or set_attr.get("MeshFilename") is not None:
                    obj.attrib.pop("FileIndex", None)
                if set_attr.get("Material") is not None:
                    obj.attrib.pop("MaterialIndex", None)

            for remove_attr in op.findall("RemoveAttr"):
                name = remove_attr.get("Name")
                if not name or name == "ID":
                    warn("<RemoveAttr> needs a Name, and cannot remove ID")
                    continue
                obj.attrib.pop(name, None)

            _apply_var_ops(obj, op)
            stats.modified += 1

        elif tag == "Add":
            category = op.get("Category")
            if not category:
                warn("<Add> without a Category")
                stats.skipped += 1
                continue

            parent = document.category_element(category, create=True)

            # After="ID" inserts the added objects, in order, behind that object.
            anchor = None
            if op.get("After") is not None:
                anchor = next((o for o in parent if o.get("ID") == op.get("After")), None)
                if anchor is None:
                    warn("<Add After=\"%s\"> names no object in %s. Appending instead." % (op.get("After"), category))

            for new in op:
                # FileIndex/MaterialIndex refer to the base file's index tables,
                # which a delta must not renumber.
                if new.get("FileIndex") is not None or new.get("MaterialIndex") is not None:
                    warn("added '%s' uses FileIndex/MaterialIndex; use a literal "
                         "Filename/MeshFilename/Material instead. Skipping."
                         % new.get("Name", "?"))
                    stats.skipped += 1
                    continue

                name = new.get("Name", "")
                kept = removed_shapes.pop(name.lower(), None) if category == "Shapes" and name else None
                if kept is not None:
                    base_shape, index = kept
                    parent.insert(min(index, len(parent)), base_shape)
                    removed_ids.pop((category, name.lower()), None)
                    if category in objects_cache:
                        objects_cache[category][int(base_shape.get("ID"))] = base_shape
                    names_in_use.setdefault(name.lower(), []).append(base_shape)
                    stats.removed -= 1
                    stats.kept += 1
                    continue

                # A name still in use cannot be reused; <Remove> the old object first.
                same = names_in_use.get(name.lower(), []) if name else []
                if same:
                    warn("added object name '%s' is already used in the base file. Skipping." % name)
                    stats.skipped += 1
                    continue

                added = copy.deepcopy(new)
                reused_id = removed_ids.pop((category, name.lower()), None) if name else None
                if reused_id is not None:
                    added.set("ID", str(reused_id))
                else:
                    added.set("ID", str(next_add_id))
                    next_add_id += 1

                if anchor is not None:
                    parent.insert(list(parent).index(anchor) + 1, added)
                    anchor = added
                else:
                    parent.append(added)
                if category in objects_cache:
                    objects_cache[category][int(added.get("ID"))] = added
                if name:
                    names_in_use.setdefault(name.lower(), []).append(added)
                stats.added += 1

        else:
            warn("unknown operation <%s>" % tag)
            stats.skipped += 1

    # A later <Modify> can widen a mask after the <Add> was accepted.
    return stats, next_add_id


def apply_files(base_path, delta_paths, out_path):
    document = Document(base_path)
    next_add_id = FIRST_ADD_ID
    total = Stats()

    for delta_path in delta_paths:
        delta_root = parse_xml(delta_path).getroot()
        stats, next_add_id = apply_delta(document, delta_root, next_add_id)
        total.add(stats)

    document.save(out_path)
    return total


# --------------------------------------------------------------------------
# Tree walking
# --------------------------------------------------------------------------

PATCHABLE = {".map": "map_delta", ".hpm": "map_delta", ".ent": "ent_delta"}


def walk_patchable(root_dir):
    """{path relative to root_dir: absolute path} for every file a delta can
    describe. Backup stashes are skipped -- their extension is not patchable."""
    found = {}

    for dirpath, _, filenames in os.walk(root_dir):
        for filename in sorted(filenames):
            ext = os.path.splitext(filename)[1].lower()
            if ext not in PATCHABLE:
                continue

            full = os.path.join(dirpath, filename)
            found[os.path.relpath(full, root_dir)] = full

    return found


def delta_path_for(relative_path, delta_dir):
    base, ext = os.path.splitext(relative_path)
    return os.path.join(delta_dir, base + "." + PATCHABLE[ext.lower()])


# Text files carried as unified-diff patches instead of XML deltas.
TEXT_PATCHABLE = {".hps": "hps_patch"}


def walk_text_patchable(root_dir):
    """{path relative to root_dir: absolute path} for every text-patchable file."""
    found = {}
    for dirpath, _, filenames in os.walk(root_dir):
        for filename in sorted(filenames):
            if os.path.splitext(filename)[1].lower() in TEXT_PATCHABLE:
                full = os.path.join(dirpath, filename)
                found[os.path.relpath(full, root_dir)] = full
    return found


def text_patch_path_for(relative_path, delta_dir):
    base, ext = os.path.splitext(relative_path)
    return os.path.join(delta_dir, base + "." + TEXT_PATCHABLE[ext.lower()])


def text_source_path_for(patch_relative_path):
    """script/x/y.hps_patch -> script/x/y.hps, None for anything else."""
    base, ext = os.path.splitext(patch_relative_path)
    for source_ext, patch_ext in TEXT_PATCHABLE.items():
        if ext == "." + patch_ext:
            return base + source_ext
    return None


# Suffix of the pristine copy `apply --in-place --backup` stashes beside a file
# before overwriting it. It is the base every later diff and re-apply reads from,
# which is what keeps in-place patching repeatable.
BACKUP_SUFFIX = ".mapdelta-orig"


def backup_path_for(path):
    return path + BACKUP_SUFFIX


def pristine_path_for(path):
    """The unpatched version of a file: its stashed original if one exists,
    otherwise the file itself."""
    backup = backup_path_for(path)
    return backup if os.path.isfile(backup) else path


def source_path_for(delta_relative_path):
    """maps/x/y.map_delta -> maps/x/y.map"""
    base, ext = os.path.splitext(delta_relative_path)
    for source_ext, delta_ext in PATCHABLE.items():
        if ext == "." + delta_ext:
            return base + source_ext
    return None


# --------------------------------------------------------------------------
# Text patches
# --------------------------------------------------------------------------

TEXT_PATCH_MAGIC = "# mapdelta-text-patch"
TEXT_PATCH_VERSION = 1
TEXT_PATCH_CONTEXT = 3
NO_NEWLINE_MARKER = "\\ No newline at end of file"


def read_text_bytes(path):
    """A file as (text, sha256). latin-1 maps every byte to one character, so a
    script in any single-byte or UTF-8 encoding survives the round trip."""
    with open(path, "rb") as f:
        data = f.read()
    return data.decode("latin-1"), hashlib.sha256(data).hexdigest()


def split_text_lines(text):
    """Lines with their terminators, split on "\n" only (str.splitlines also
    breaks on form feeds and other bytes a script may hold mid-line)."""
    parts = text.split("\n")
    lines = [part + "\n" for part in parts[:-1]]
    if parts[-1]:
        lines.append(parts[-1])
    return lines


def _text_eol(lines):
    """'crlf' when every terminated line ends in CRLF, so the patch can drop the
    carriage returns; otherwise 'raw', which keeps each line's bytes as they are."""
    terminated = [line for line in lines if line.endswith("\n")]
    if terminated and all(line.endswith("\r\n") for line in terminated):
        return "crlf"
    return "raw"


def make_text_patch(base_path, modified_path, target):
    """The patch text turning base into modified, or None when they are equal.
    Returns (patch_text, added_lines, removed_lines)."""
    base_text, base_hash = read_text_bytes(base_path)
    modified_text, _ = read_text_bytes(modified_path)

    # An editor that rewrote the line endings changed every line without
    # changing the script. The patch keeps the base file's convention, so such
    # a file diffs as its real edits (or as nothing) instead of as a whole.
    base_lines = split_text_lines(base_text)
    if _text_eol(base_lines) == "crlf":
        modified_text = re.sub("\r?\n", "\r\n", modified_text)
    elif "\r\n" not in base_text:
        modified_text = modified_text.replace("\r\n", "\n")
    if base_text == modified_text:
        return None, 0, 0
    modified_hash = hashlib.sha256(modified_text.encode("latin-1")).hexdigest()

    modified_lines = split_text_lines(modified_text)
    eol = "crlf" if _text_eol(base_lines) == _text_eol(modified_lines) == "crlf" else "raw"
    terminator = "\r\n" if eol == "crlf" else "\n"

    def body(prefix, line):
        if line.endswith(terminator):
            return [prefix + line[:-len(terminator)]]
        if line.endswith("\n"):
            # A bare LF inside a CRLF file cannot be told apart once stripped.
            raise DeltaError("%s mixes line endings in a changed region" % target)
        return [prefix + line, NO_NEWLINE_MARKER]

    out = ["%s %d" % (TEXT_PATCH_MAGIC, TEXT_PATCH_VERSION),
           "# target %s" % target,
           "# eol %s" % eol,
           "# base-sha256 %s" % base_hash,
           "# result-sha256 %s" % modified_hash,
           "--- a/%s" % target,
           "+++ b/%s" % target]
    added = removed = 0
    matcher = difflib.SequenceMatcher(None, base_lines, modified_lines, autojunk=False)
    for group in matcher.get_grouped_opcodes(TEXT_PATCH_CONTEXT):
        a0, a1 = group[0][1], group[-1][2]
        b0, b1 = group[0][3], group[-1][4]
        out.append("@@ -%d,%d +%d,%d @@" % (a0 + 1, a1 - a0, b0 + 1, b1 - b0))
        for tag, i1, i2, j1, j2 in group:
            if tag == "equal":
                for line in base_lines[i1:i2]:
                    out.extend(body(" ", line))
                continue
            if tag in ("replace", "delete"):
                for line in base_lines[i1:i2]:
                    out.extend(body("-", line))
                    removed += 1
            if tag in ("replace", "insert"):
                for line in modified_lines[j1:j2]:
                    out.extend(body("+", line))
                    added += 1
    return "\n".join(out) + "\n", added, removed


class TextPatch:
    """A parsed text patch: header fields plus hunks of (old_start, old, new),
    where old and new are the full lines, terminators included."""

    def __init__(self, path):
        with open(path, "rb") as f:
            lines = f.read().decode("latin-1").split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        if not lines or not lines[0].startswith(TEXT_PATCH_MAGIC):
            raise DeltaError("%s is not a mapdelta text patch" % path)
        try:
            version = int(lines[0][len(TEXT_PATCH_MAGIC):])
        except ValueError:
            raise DeltaError("%s has a malformed header" % path)
        if version != TEXT_PATCH_VERSION:
            raise DeltaError("%s is text patch version %d; this tool reads version %d"
                             % (path, version, TEXT_PATCH_VERSION))

        self.fields, self.hunks = {}, []
        self.added = self.removed = 0
        index = 1
        while index < len(lines) and lines[index].startswith("# "):
            key, _, value = lines[index][2:].partition(" ")
            self.fields[key] = value
            index += 1
        terminator = "\r\n" if self.fields.get("eol") == "crlf" else "\n"

        hunk = None
        for line in lines[index:]:
            if line.startswith("@@"):
                match = re.match(r"@@ -(\d+),(\d+) \+(\d+),(\d+) @@", line)
                if not match:
                    raise DeltaError("%s: malformed hunk header '%s'" % (path, line))
                hunk = (int(match.group(1)), [], [])
                self.hunks.append(hunk)
            elif hunk is None:
                if not line.startswith(("--- ", "+++ ")):
                    raise DeltaError("%s: unexpected line before the first hunk" % path)
            elif line == NO_NEWLINE_MARKER:
                # Belongs to the line just read: take its terminator back off.
                for side in self._last_sides:
                    side[-1] = side[-1][:-len(terminator)]
            elif line[:1] in (" ", "-", "+"):
                text = line[1:] + terminator
                sides = {" ": [hunk[1], hunk[2]], "-": [hunk[1]], "+": [hunk[2]]}[line[0]]
                for side in sides:
                    side.append(text)
                self._last_sides = sides
                self.added += line[0] == "+"
                self.removed += line[0] == "-"
            else:
                raise DeltaError("%s: malformed patch line '%s'" % (path, line))

    def apply(self, text):
        """The patched text. Each hunk is placed where its old lines match:
        at the recorded line, or failing that at the nearest place they do."""
        lines = split_text_lines(text)
        result, cursor, offset = [], 0, 0
        for number, (old_start, old, new) in enumerate(self.hunks, 1):
            expected = old_start - 1 + offset
            position = self._locate(lines, old, expected, cursor)
            if position is None:
                raise DeltaError("hunk %d (line %d) does not match the script"
                                 % (number, old_start))
            result.extend(lines[cursor:position])
            result.extend(new)
            cursor = position + len(old)
            offset = position - (old_start - 1)
        result.extend(lines[cursor:])
        return "".join(result)

    @staticmethod
    def _locate(lines, old, expected, minimum):
        def matches(position):
            return (minimum <= position <= len(lines) - len(old)
                    and lines[position:position + len(old)] == old)
        if matches(expected):
            return expected
        if not old:
            return None
        for distance in range(1, len(lines) + 1):
            for position in (expected - distance, expected + distance):
                if matches(position):
                    return position
        return None


def apply_text_patch(base_path, patch_path, out_path, current_path=None):
    """Patch base_path with patch_path and write out_path. current_path is the
    file an in-place run is about to replace: when it already holds the
    patch's result nothing is written and "already applied" is returned.
    Otherwise returns a description of what was done."""
    patch = TextPatch(patch_path)
    result_hash = patch.fields.get("result-sha256")
    if current_path and os.path.isfile(current_path):
        if read_text_bytes(current_path)[1] == result_hash:
            return "already applied"

    text, base_hash = read_text_bytes(base_path)
    note = ""
    if patch.fields.get("base-sha256") != base_hash:
        if base_hash == result_hash:
            patched = text
            note = " (base already patched)"
        else:
            note = " (base differs from the one the patch was made from; matched by context)"
            patched = patch.apply(text)
    else:
        patched = patch.apply(text)

    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(patched.encode("latin-1"))
    return "+%d -%d line(s)%s" % (patch.added, patch.removed, note)


# --------------------------------------------------------------------------
# Commands
# --------------------------------------------------------------------------

REPORT_NAME = "generation-report.json"

# deploy.sh lists every file it copied from an overlay here; such files are not
# authored in the modified folder and must not be copied into another overlay.
OVERLAY_MANIFEST_NAME = ".redux_overlay_manifest"

# Editor and tool backups that sit beside a map's tracks but are not part of it.
TRACK_BACKUP_SUFFIXES = (BACKUP_SUFFIX, ".redux_bak", ".edited", ".redux_editor")

# Extensions of the resource files an .ent can point at.
RESOURCE_EXTENSIONS = (".dae", ".msh", ".mat", ".dds", ".png", ".tga", ".jpg",
                       ".ent", ".ps", ".snt", ".ogg", ".anim", ".fnt", ".lang")


def count_delta_ops(root):
    """{'added', 'modified', 'removed'} for a delta root, counting each object
    an <Add> carries -- the same tally `show` prints."""
    counts = {"added": 0, "modified": 0, "removed": 0}
    for op in root:
        if op.tag == "Add":
            counts["added"] += len(op)
        elif op.tag == "Modify":
            counts["modified"] += 1
        elif op.tag == "Remove":
            counts["removed"] += 1
    return counts


def read_overlay_manifest(modified_dir):
    path = os.path.join(modified_dir, OVERLAY_MANIFEST_NAME)
    if not os.path.isfile(path):
        return set()
    with open(path, encoding="utf-8") as f:
        return {os.path.normpath(line.strip()) for line in f if line.strip()}


def read_previous_report(out_dir):
    try:
        with open(os.path.join(out_dir, REPORT_NAME), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def new_file_assets(relative, modified_dir):
    """The files that make up a new file: itself, plus a new .hpm map's tracks."""
    assets = [relative]
    if relative.lower().endswith(".hpm"):
        source = Path(modified_dir) / relative
        for track in sorted(source.parent.glob(source.name + "_*")):
            if track.is_file() and not track.name.endswith(TRACK_BACKUP_SUFFIXES):
                assets.append(os.path.relpath(str(track), modified_dir))
    return assets


def copy_if_changed(source, destination):
    """Copy source to destination unless an identical file is already there.
    Returns True when a write happened."""
    if os.path.isfile(destination) and filecmp.cmp(source, destination, shallow=False):
        return False
    os.makedirs(os.path.dirname(destination) or ".", exist_ok=True)
    shutil.copy2(source, destination)
    return True


def resource_names(*roots):
    """Lower-case file names under the given roots. The engine resolves resources
    by file name alone (shipped .ent files still carry the authors' absolute
    source paths), so a name match is what makes a reference loadable."""
    names = set()
    for root_dir in roots:
        for _, _, filenames in os.walk(root_dir):
            names.update(name.lower() for name in filenames)
    return names


def unresolved_resources(ent_path, known_names):
    """Resource files an .ent references whose names no searched root provides."""
    try:
        root = parse_xml(ent_path).getroot()
    except Exception:  # a malformed file is reported elsewhere
        return []
    missing = set()
    for element in root.iter():
        for key, value in element.attrib.items():
            if not value or not (key == "File" or key.endswith(("Filename", "File", "Material"))):
                continue
            if not value.lower().endswith(RESOURCE_EXTENSIONS):
                continue
            name = value.replace("\\", "/").rsplit("/", 1)[-1].lower()
            if name not in known_names:
                missing.add(value)
    return sorted(missing)


def referenced_textures(path):
    """Resource-relative .dds paths a file names in any attribute. Baked light
    textures sit in attributes (EmissionProfile, GlassLobe, ...) that no fixed
    list would keep up with."""
    with open(path, encoding="latin-1") as f:
        found = re.findall(r'"([^"<>]+\.dds)"', f.read(), re.IGNORECASE)
    return {p for p in (os.path.normpath(f.replace("\\", "/")) for f in found)
            if not os.path.isabs(p) and not p.startswith("..") and ":" not in p}


class RetailContent:
    """Finds files whose content is a base game file's under any name. A delta
    tree is published, so none may go into it."""

    def __init__(self, base_dir):
        self.base_dir, self.by_size = base_dir, None

    def match(self, path):
        if self.by_size is None:
            self.by_size = {}
            for dirpath, _, filenames in os.walk(self.base_dir):
                for filename in filenames:
                    full = os.path.join(dirpath, filename)
                    if os.path.isfile(full):
                        self.by_size.setdefault(os.path.getsize(full), []).append(full)
        for candidate in self.by_size.get(os.path.getsize(path), []):
            if filecmp.cmp(path, candidate, shallow=False):
                return os.path.relpath(candidate, self.base_dir)
        return None


def command_diff(args):
    written, skipped, unchanged = [], [], 0
    malformed_same = []
    only_modified, only_base, kept_overlays = [], [], []
    report_patches = []

    # Walk both roots and work from the union of what they hold, so a file added
    # or deleted on one side is reported rather than silently passed over.
    base_files = walk_patchable(args.base_dir)
    modified_files = walk_patchable(args.modified_dir)

    for relative in sorted(set(base_files) | set(modified_files)):
        if relative not in modified_files:
            only_base.append(relative)
            continue
        if relative not in base_files:
            only_modified.append(relative)
            continue

        modified_path = modified_files[relative]

        # If the base folder was patched with `apply --in-place --backup`, the
        # unpatched file is the stash beside it -- diffing against the patched
        # one would quietly produce an empty delta.
        base_path = (base_files[relative] if relative.lower().endswith(".hpm")
                     else pristine_path_for(base_files[relative]))

        try:
            root, ops = diff_file(base_path, modified_path,
                                  name=args.name, priority=args.priority,
                                  target=relative.replace(os.sep, "/"),
                                  witness=not args.no_witness)
        except DeltaError as e:
            # A file expat cannot read but that is byte-for-byte the base file has
            # no edits to record (two retail .ent files ship malformed).
            if (not relative.lower().endswith(".hpm")
                    and filecmp.cmp(base_path, modified_path, shallow=False)):
                malformed_same.append(relative)
                root, ops = None, 0
            else:
                skipped.append((relative, str(e)))
                continue

        out_path = delta_path_for(relative, args.out)
        # apply and deploy.sh leave a map as it is and install its delta beside
        # it, so an unedited map there still stands for that delta.
        installed = delta_path_for(relative, args.modified_dir)
        has_overlay = relative.lower().endswith(".hpm") and os.path.isfile(installed)
        if has_overlay and ops:
            warn("%s was edited and also has %s beside it. The new delta holds only the "
                 "edits in the map itself, and the game would apply both; use 'bake' "
                 "before editing a patched map" % (relative, os.path.basename(installed)))
        if ops == 0:
            unchanged += 1
            if has_overlay:
                if os.path.isfile(out_path):
                    if not filecmp.cmp(installed, out_path, shallow=False):
                        warn("%s differs from the one installed in '%s'; keeping the delta "
                             "tree's" % (os.path.relpath(out_path, args.out), args.modified_dir))
                    kept_overlays.append(os.path.relpath(out_path, args.out))
                    continue
            # A previously generated delta that no longer describes a change is
            # stale: leaving it behind would silently re-apply old edits.
            if os.path.isfile(out_path):
                if args.prune:
                    os.remove(out_path)
                    print("  removed stale %s" % os.path.relpath(out_path, args.out))
                else:
                    warn("%s describes no changes any more but still exists "
                         "(pass --prune to delete it)" % os.path.relpath(out_path, args.out))
            continue

        write_xml(root, out_path)
        patch_relative = os.path.relpath(out_path, args.out)
        written.append((patch_relative, ops))
        report_patches.append(dict(patch=patch_relative.replace(os.sep, "/"),
                                   target=relative.replace(os.sep, "/"),
                                   **count_delta_ops(root)))

    # Scripts: a unified diff per changed file.
    report_text_patches = []
    base_texts = walk_text_patchable(args.base_dir)
    modified_texts = walk_text_patchable(args.modified_dir)
    for relative in sorted(set(base_texts) | set(modified_texts)):
        if relative not in modified_texts:
            only_base.append(relative)
            continue
        if relative not in base_texts:
            only_modified.append(relative)
            continue

        base_path = pristine_path_for(base_texts[relative])
        out_path = text_patch_path_for(relative, args.out)
        target = relative.replace(os.sep, "/")
        patch_text = None
        if not filecmp.cmp(base_path, modified_texts[relative], shallow=False):
            try:
                patch_text, added, removed = make_text_patch(base_path, modified_texts[relative], target)
            except DeltaError as e:
                skipped.append((relative, str(e)))
                continue
        if patch_text is None:
            unchanged += 1
            # The game patches scripts as it loads them, so an original with its
            # patch installed beside it still stands for that patch.
            installed = text_patch_path_for(relative, args.modified_dir)
            if os.path.isfile(installed) and os.path.isfile(out_path):
                if not filecmp.cmp(installed, out_path, shallow=False):
                    warn("%s differs from the one installed in '%s'; keeping the delta "
                         "tree's" % (os.path.relpath(out_path, args.out), args.modified_dir))
                kept_overlays.append(os.path.relpath(out_path, args.out))
                continue
            if os.path.isfile(out_path):
                if args.prune:
                    os.remove(out_path)
                    print("  removed stale %s" % os.path.relpath(out_path, args.out))
                else:
                    warn("%s describes no changes any more but still exists "
                         "(pass --prune to delete it)" % os.path.relpath(out_path, args.out))
            continue

        os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
        with open(out_path, "wb") as f:
            f.write(patch_text.encode("latin-1"))
        patch_relative = os.path.relpath(out_path, args.out)
        print("  %-60s +%d -%d line(s)" % (patch_relative, added, removed))
        report_text_patches.append(dict(patch=patch_relative.replace(os.sep, "/"),
                                        target=target, added_lines=added, removed_lines=removed))

    for relative, ops in written:
        print("  %-60s %d op(s)" % (relative, ops))
    for relative, reason in skipped:
        warn("skipped %s: %s" % (relative, reason))

    # A delta patches a file that already exists, so a file the base game lacks
    # cannot be expressed as one: it is copied into the delta tree as-is instead.
    # One deploy.sh placed from an overlay is only refreshed if this tree is the
    # overlay that ships it.
    overlay_manifest = read_overlay_manifest(args.modified_dir)
    previous = read_previous_report(args.out)
    retail = RetailContent(args.base_dir)
    copied, overlay_skipped, not_copied, refused = [], [], [], []

    def ship(asset):
        source, destination = os.path.join(args.modified_dir, asset), os.path.join(args.out, asset)
        if os.path.isfile(destination) and filecmp.cmp(source, destination, shallow=False):
            changed = False
        else:
            original = retail.match(source)
            if original:
                refused.append(asset)
                warn("%s is a copy of the base game's %s; not copied, because a delta tree "
                     "must not hold game files" % (asset, original))
                return
            changed = copy_if_changed(source, destination)
        copied.append(asset)
        print("  NEW      %-59s %s" % (asset, "copied" if changed else "copied (unchanged)"))

    for relative in only_modified:
        if (os.path.normpath(relative) in overlay_manifest
                and not os.path.isfile(os.path.join(args.out, relative))):
            overlay_skipped.append(relative)
            print("  OVERLAY  %-59s already shipped by an overlay; not copied" % relative)
            continue
        if args.no_new_files:
            not_copied.append(relative)
            print("  NEW      %-59s not in the base game; ship the file itself" % relative)
            continue
        for asset in new_file_assets(relative, args.modified_dir):
            ship(asset)

    # Textures the shipped files name and the base game lacks, such as baked
    # light textures, which nothing above looks at.
    textures = set()
    if not args.no_new_files:
        for relative in [a for a in copied if a.lower().endswith((".ent", ".hpm_entity", ".hpm_light"))]:
            textures |= referenced_textures(os.path.join(args.out, relative))
        for relative, _ in written:
            textures |= referenced_textures(os.path.join(args.out, relative))
    for texture in sorted(textures):
        if os.path.isfile(os.path.join(args.base_dir, texture)):
            continue
        if os.path.isfile(os.path.join(args.modified_dir, texture)):
            ship(texture)
        elif "/" in texture and not os.path.isfile(os.path.join(args.out, texture)):
            warn("texture '%s' is referenced but exists nowhere" % texture)

    copied_ents = [a for a in copied if a.lower().endswith(".ent")]
    known_names = resource_names(args.base_dir, args.out) if copied_ents else set()
    for asset in copied_ents:
        for resource in unresolved_resources(os.path.join(args.out, asset), known_names):
            warn("%s references '%s', which neither the base game nor the delta "
                 "tree provides" % (asset, resource))

    # New files an earlier run copied that are no longer new (or no longer exist)
    # are stale. Only files that report listed are touched, so hand-placed
    # files in the delta tree are never deleted.
    copied_set = {os.path.normpath(a) for a in copied}
    for stale in previous.get("new_files", []):
        if os.path.normpath(stale) in copied_set or os.path.normpath(stale) in overlay_manifest:
            continue
        stale_path = os.path.join(args.out, stale)
        if not os.path.isfile(stale_path):
            continue
        if args.prune:
            os.remove(stale_path)
            print("  removed stale %s" % stale)
        else:
            warn("%s was copied as a new file by an earlier run but is no longer one "
                 "(pass --prune to delete it)" % stale)

    for relative in only_base:
        print("  MISSING  %-59s in the base game but absent here" % relative)

    def slash(paths):
        return sorted(p.replace(os.sep, "/") for p in paths)

    report = {
        "base": args.base_dir,
        "modified": args.modified_dir,
        "patches": sorted(report_patches, key=lambda p: p["patch"]),
        "text_patches": sorted(report_text_patches, key=lambda p: p["patch"]),
        "new_files": slash(copied),
        "new_files_not_included": slash(not_copied),
        "overlay_files_skipped": slash(overlay_skipped),
        "installed_overlays_kept": slash(kept_overlays),
        "game_files_refused": slash(refused),
        "missing_from_modified": slash(only_base),
        "unchanged_malformed_files": slash(malformed_same),
        "skipped_files": slash(relative for relative, _ in skipped),
    }
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, REPORT_NAME), "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
        f.write("\n")

    print("%d delta(s) and %d text patch(es) written to '%s', %d unchanged, %d new (%d copied), "
          "%d missing, %d skipped"
          % (len(written), len(report_text_patches), args.out, unchanged, len(only_modified),
             len(copied), len(only_base), len(skipped)))
    return 1 if skipped else 0


def command_apply(args):
    if bool(args.out) == bool(args.in_place):
        print("ERROR: pass exactly one of --out or --in-place", file=sys.stderr)
        return 1

    applied, failed, backed_up = 0, 0, 0

    for dirpath, _, filenames in os.walk(args.delta_dir):
        for filename in sorted(filenames):
            full = os.path.join(dirpath, filename)
            delta_relative = os.path.relpath(full, args.delta_dir)

            text_relative = text_source_path_for(delta_relative)
            if text_relative is not None:
                target_path = os.path.join(args.base_dir, text_relative)
                base_path = pristine_path_for(target_path)
                if not os.path.isfile(base_path):
                    warn("skipped %s: '%s' does not exist in the base folder"
                         % (delta_relative, text_relative))
                    failed += 1
                    continue
                out_path = target_path if args.in_place else os.path.join(args.out, text_relative)
                try:
                    # Patch into a scratch file first: a hunk that does not fit
                    # must leave both the script and its stash as they were.
                    scratch = out_path + ".mapdelta-tmp"
                    try:
                        outcome = apply_text_patch(base_path, full, scratch,
                                                   target_path if args.in_place else None)
                        if outcome != "already applied":
                            if args.in_place and args.backup and not os.path.isfile(backup_path_for(target_path)):
                                shutil.copy2(target_path, backup_path_for(target_path))
                                backed_up += 1
                            os.replace(scratch, out_path)
                    finally:
                        if os.path.isfile(scratch):
                            os.remove(scratch)
                except (DeltaError, OSError) as error:
                    warn("skipped %s: %s" % (delta_relative, error))
                    failed += 1
                    continue
                print("  %-60s %s" % (text_relative, outcome))
                applied += 1
                continue

            if args.text_only:
                continue

            source_relative = source_path_for(delta_relative)
            if source_relative is None:
                continue

            # Both HPL2 .map and SOMA .hpm share the runtime overlay suffix.
            if source_relative.endswith(".map"):
                hpm_relative = source_relative[:-4] + ".hpm"
                if os.path.isfile(os.path.join(args.base_dir, hpm_relative)):
                    source_relative = hpm_relative
            target_path = os.path.join(args.base_dir, source_relative)
            if source_relative.endswith(".hpm"):
                try:
                    document = Document(target_path)
                    stats, _ = apply_delta(document, parse_xml(full).getroot(), FIRST_ADD_ID)
                    if stats.skipped:
                        raise DeltaError("overlay validation failed: %s" % stats)
                    destination = args.base_dir if args.in_place else args.out
                    overlay = os.path.join(destination, delta_relative)
                    os.makedirs(os.path.dirname(overlay), exist_ok=True)
                    if not args.in_place:
                        # Local preview only: copied game data must not be distributed.
                        source = Path(target_path)
                        for asset in [source, *source.parent.glob(source.name + "_*")]:
                            if asset.is_file() and not asset.name.endswith((BACKUP_SUFFIX, ".redux_bak")):
                                dest = Path(destination) / Path(source_relative).parent / asset.name
                                dest.parent.mkdir(parents=True, exist_ok=True)
                                if asset.resolve() != dest.resolve():
                                    shutil.copy2(asset, dest)
                    if args.backup and os.path.isfile(overlay) and not os.path.exists(backup_path_for(overlay)):
                        shutil.copy2(overlay, backup_path_for(overlay))
                        backed_up += 1
                    if os.path.realpath(full) != os.path.realpath(overlay):
                        shutil.copy2(full, overlay)
                    print("  %-60s installed runtime overlay (%s)" % (source_relative, stats))
                    applied += 1
                except (DeltaError, OSError) as error:
                    warn("skipped %s: %s" % (delta_relative, error))
                    failed += 1
                continue

            # Patch the unpatched file: the stash from an earlier --backup run if
            # there is one, otherwise the file itself. With --backup that makes
            # re-running idempotent; without it, re-running --in-place patches an
            # already patched map (noisy but not corrupting -- Remove reports a
            # missing target and Add is refused as a duplicate name).
            base_path = pristine_path_for(target_path)
            if not os.path.isfile(base_path):
                warn("skipped %s: '%s' does not exist in the base folder"
                     % (delta_relative, source_relative))
                failed += 1
                continue

            if args.in_place:
                if args.backup:
                    backup = backup_path_for(target_path)
                    if not os.path.isfile(backup):
                        shutil.copy2(target_path, backup)
                        backed_up += 1
                out_path = target_path
            else:
                out_path = os.path.join(args.out, source_relative)

            try:
                stats = apply_files(base_path, [full], out_path)
            except DeltaError as e:
                warn("skipped %s: %s" % (delta_relative, e))
                failed += 1
                continue

            print("  %-60s %s" % (source_relative, stats))
            if stats.skipped:
                failed += 1
            applied += 1

    where = "in place in '%s'" % args.base_dir if args.in_place else "to '%s'" % args.out
    print("%d file(s) written %s%s%s"
          % (applied, where,
             ", %d original(s) stashed" % backed_up if backed_up else "",
             ", %d with problems" % failed if failed else ""))

    return 1 if failed else 0



HPM_BACKUPS = (BACKUP_SUFFIX, ".redux_bak")
RETIRED_OVERLAY_SUFFIX = ".baked"


def editor_file_indices(document):
    """Turn the literal paths apply_delta sets back into file indices, the only
    form a SOMA track stores."""
    for category, (index_attr, table_tag, path_attr) in FILE_INDEX_RULES.items():
        parent = document.contents.find(category)
        for obj in parent if parent is not None else ():
            if obj.tag not in ("StaticObject", "Entity", "Decal") or index_attr in obj.attrib:
                continue
            path = obj.attrib.pop(path_attr, None)
            if path is None:
                continue
            table = document.contents.find(table_tag)
            if table is None:
                table = ET.SubElement(document.contents, table_tag)
            index = next((int(f.get("Id")) for f in table if f.get("Path") == path), None)
            if index is None:
                index = max([int(f.get("Id")) for f in table] or [-1]) + 1
                ET.SubElement(table, "File", {"Id": str(index), "Path": path})
            obj.set(index_attr, str(index))


def bake_map(map_path, delta_path, force=False):
    """Write a delta into the tracks of one .hpm. Nothing is replaced unless the
    written map reads back as exactly base + delta. Returns a description."""
    delta = parse_xml(delta_path).getroot()
    base = Document(map_path, pristine=True)

    def edits(document):
        return ET.tostring(diff_documents(base, document)[0])

    expected = Document(map_path, pristine=True)
    stats, _ = apply_delta(expected, delta, FIRST_ADD_ID)
    if stats.skipped:
        raise DeltaError("the delta does not fit this map: %s" % stats)
    current = Document(map_path)
    # Compare reloaded: apply_delta leaves literal paths where a file has indices.
    wanted, present = edits(expected), edits(current)
    if present == wanted:
        return "already baked"
    if present != edits(base) and not force:
        raise DeltaError("the map holds other edits, which baking would replace. Run 'diff' "
                         "first to keep them, or pass --force to drop them")

    folder, name = os.path.split(map_path)
    with tempfile.TemporaryDirectory() as scratch:
        edited = Document(map_path, tree=load_hpm(map_path, "editor"))
        apply_delta(edited, delta, FIRST_ADD_ID)
        editor_file_indices(edited)
        tree = os.path.join(scratch, "edited.xml")
        edited.save(tree)
        staged = os.path.join(scratch, "staged")
        os.mkdir(staged)
        run_hpm_converter(map_path, "write", tree, staged)
        # The editor's writer spells out default fog and sky settings; leave the
        # main file alone unless the delta sets some.
        main_file = os.path.join(staged, name)
        if delta.find("SetMapData") is None and os.path.isfile(main_file):
            os.remove(main_file)
        outputs = sorted(os.listdir(staged))

        def pristine_track(asset):
            path = os.path.join(folder, asset)
            return next((path + s for s in HPM_BACKUPS if os.path.isfile(path + s)), path)

        # Tracks the delta left alone stay byte for byte what they were.
        for asset in outputs:
            original = pristine_track(asset)
            if os.path.isfile(original) and same_xml(original, os.path.join(staged, asset)):
                shutil.copy2(original, os.path.join(staged, asset))
        # Whole map, so it can be read back.
        for path in Path(folder).glob(glob.escape(name) + "*"):
            if (path.is_file() and not path.name.endswith(TRACK_BACKUP_SUFFIXES)
                    and path.name not in outputs):
                shutil.copy2(pristine_track(path.name), os.path.join(staged, path.name))
        if edits(Document(os.path.join(staged, name))) != wanted:
            raise DeltaError("the baked map does not read back as the delta describes; "
                             "nothing was changed")

        replaced = 0
        for asset in sorted(os.listdir(staged)):
            target = os.path.join(folder, asset)
            source = os.path.join(staged, asset)
            if os.path.isfile(target):
                if filecmp.cmp(source, target, shallow=False):
                    continue
                if not any(os.path.isfile(target + s) for s in HPM_BACKUPS):
                    shutil.copy2(target, target + BACKUP_SUFFIX)
            else:
                # A track the map never had: its original is an empty one.
                with open(target + BACKUP_SUFFIX, "w", encoding="utf-8") as f:
                    f.write("<%s />\n" % parse_xml(source).getroot().tag)
            shutil.copyfile(source, target + ".mapdelta-tmp")
            os.replace(target + ".mapdelta-tmp", target)
            replaced += 1
    return "%s; %d file(s) written" % (stats, replaced)


def same_xml(a, b):
    try:
        return (ET.canonicalize(from_file=a, strip_text=True)
                == ET.canonicalize(from_file=b, strip_text=True))
    except ET.ParseError:
        return False


def command_bake(args):
    baked = failed = 0
    for dirpath, _, filenames in os.walk(args.delta_dir):
        for filename in sorted(filenames):
            if not filename.endswith(".map_delta"):
                continue
            full = os.path.join(dirpath, filename)
            relative = os.path.relpath(full, args.delta_dir)[:-len(".map_delta")] + ".hpm"
            if args.map and not any(m.lower() in relative.lower() for m in args.map):
                continue
            map_path = os.path.join(args.work_dir, relative)
            try:
                if not os.path.isfile(map_path):
                    raise DeltaError("'%s' is not in the work folder" % relative)
                outcome = bake_map(map_path, full, args.force)
                # The game would apply an installed delta on top of the baked map.
                overlay = delta_path_for(relative, args.work_dir)
                if os.path.isfile(overlay) and not os.path.samefile(overlay, full):
                    os.replace(overlay, overlay + RETIRED_OVERLAY_SUFFIX)
                    outcome += "; installed overlay retired"
            except (DeltaError, OSError, ET.ParseError) as error:
                warn("skipped %s: %s" % (relative, error))
                failed += 1
                continue
            print("  %-60s %s" % (relative, outcome))
            baked += 1
    print("%d map(s) baked in '%s'%s" % (baked, args.work_dir,
                                         ", %d with problems" % failed if failed else ""))
    if not baked and not failed:
        warn("no .map_delta matched")
        return 1
    return 1 if failed else 0


def command_show(args):
    paths = []
    if os.path.isdir(args.delta):
        for dirpath, _, filenames in os.walk(args.delta):
            for filename in sorted(filenames):
                if source_path_for(filename) or text_source_path_for(filename):
                    paths.append(os.path.join(dirpath, filename))
    else:
        paths.append(args.delta)

    for path in paths:
        if text_source_path_for(path):
            patch = TextPatch(path)
            print("%s  [TextPatch Version=%d Target='%s']"
                  % (path, TEXT_PATCH_VERSION, patch.fields.get("target", "")))
            print("    --- %d hunk(s), +%d -%d line(s)"
                  % (len(patch.hunks), patch.added, patch.removed))
            continue

        root = parse_xml(path).getroot()
        print("%s  [%s Version=%s Target='%s' Name='%s' Priority=%s]"
              % (path, root.tag, root.get("Version", "1"), root.get("Target", ""),
                 root.get("Name", ""), root.get("Priority", "0")))

        other = {}
        for op in root:
            if op.tag == "Add":
                for new in op:
                    print("    Add     %-14s %s" % (op.get("Category", "?"), new.get("Name", "?")))
            elif op.tag in ("Remove", "Modify"):
                print("    %-7s %-14s ID %-8s %s"
                      % (op.tag, op.get("Category", "?"), op.get("ID", "?"), op.get("Name", "")))
            else:
                print("    %s" % op.tag)
                other[op.tag] = other.get(op.tag, 0) + 1

        tally = count_delta_ops(root)
        counts = {"Add": tally["added"], "Modify": tally["modified"], "Remove": tally["removed"], **other}
        print("    --- " + ", ".join("%d x %s" % (n, t) for t, n in sorted(counts.items()) if n))

    return 0


# --------------------------------------------------------------------------

def main(argv):
    parser = argparse.ArgumentParser(
        prog="mapdelta.py",
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("diff", help="compare two game folders and write the deltas between them")
    p.add_argument("base_dir", help="pristine game folder")
    p.add_argument("modified_dir", help="folder holding your edited .hpm/.map/.ent files")
    p.add_argument("--out", required=True, help="directory to write the delta tree into")
    p.add_argument("--name", default=None, help="mod name recorded in each delta")
    p.add_argument("--priority", type=int, default=0,
                   help="apply order when several mods patch one file (low first)")
    p.add_argument("--no-witness", action="store_true",
                   help="omit the Name attributes copied from the base file onto "
                        "Remove/Modify (they exist to detect a changed base)")
    p.add_argument("--prune", action="store_true",
                   help="delete delta files that no longer describe a change, and "
                        "new files an earlier run copied that are no longer new")
    p.add_argument("--no-new-files", action="store_true",
                   help="only report files the base game lacks instead of copying "
                        "them into the delta tree")
    p.set_defaults(func=command_diff)

    p = sub.add_parser("apply", help="patch the files a delta tree covers")
    p.add_argument("base_dir", help="game folder holding the files to patch")
    p.add_argument("delta_dir", help="directory holding the delta tree")
    p.add_argument("--out", default=None,
                   help="write the patched files into this directory instead, "
                        "leaving base_dir untouched (only files with a delta are "
                        "written; feed this straight back to 'diff')")
    p.add_argument("--in-place", action="store_true",
                   help="overwrite the maps in base_dir with the patched versions. "
                        "Intended for a working copy of the game; diff against your "
                        "pristine copy afterwards to regenerate the deltas.")
    p.add_argument("--backup", action="store_true",
                   help="with --in-place, stash each pristine original as <file>%s "
                        "first. Later runs read the stash as the base, which makes "
                        "re-running --in-place idempotent and lets "
                        "'diff <dir> <dir>' work against a single folder."
                        % BACKUP_SUFFIX)
    p.add_argument("--text-only", action="store_true",
                   help="apply only the script text patches, leaving map and "
                        "entity deltas alone (deploy.sh uses this when the deltas "
                        "are loaded at runtime)")
    p.set_defaults(func=command_apply)

    p = sub.add_parser("bake", help="write map deltas into a working copy's .hpm tracks, "
                                    "so the level editor shows them")
    p.add_argument("work_dir", help="LOCAL working copy of the game (never the retail install)")
    p.add_argument("delta_dir", help="directory holding the delta tree")
    p.add_argument("--map", action="append", metavar="NAME",
                   help="only maps whose path contains NAME (repeatable)")
    p.add_argument("--force", action="store_true",
                   help="replace edits a map holds that the delta does not")
    p.set_defaults(func=command_bake)

    p = sub.add_parser("show", help="summarise a delta file or a whole delta tree")
    p.add_argument("delta")
    p.set_defaults(func=command_show)

    args = parser.parse_args(argv)

    try:
        return args.func(args)
    except DeltaError as e:
        print("ERROR: %s" % e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
