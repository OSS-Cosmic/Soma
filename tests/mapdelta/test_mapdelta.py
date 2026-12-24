"""SOMA delta integration tests using the runtime converter."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
import xml.etree.ElementTree as ET

spec = importlib.util.spec_from_file_location('mapdelta', Path(__file__).resolve().parents[2] / 'scripts/mapdelta.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


class SomaDeltaTests(unittest.TestCase):
    def test_section_indices_and_runtime_overlay(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            base, work, patches, preview = [root / x for x in ('base', 'work', 'patches', 'preview')]
            for tree in (base, work):
                tree.mkdir()
                (tree / 'test.hpm').write_text('<HPLMap><GlobalSettings/></HPLMap>')
                (tree / 'test.hpm_Entity').write_text('''<HPLMapTrack_Entity>
<Section Name="a"><FileIndex_Entities><File Id="0" Path="entities/a.ent"/></FileIndex_Entities>
<Objects><Entity ID="1" Name="a" FileIndex="0" Active="true"/></Objects></Section>
<Section Name="b"><FileIndex_Entities><File Id="0" Path="entities/b.ent"/></FileIndex_Entities>
<Objects><Entity ID="2" Name="b" FileIndex="0" Active="true"/></Objects></Section>
</HPLMapTrack_Entity>''')
            track = work / 'test.hpm_Entity'
            original = track.read_bytes()
            track.write_bytes(original.replace(b'ID="2" Name="b" FileIndex="0" Active="true"',
                                                b'ID="2" Name="b" FileIndex="0" Active="false"'))
            delta, count = m.diff_file(base / 'test.hpm', work / 'test.hpm')
            self.assertEqual(count, 1)
            self.assertEqual(delta.find('Modify/SetAttr').attrib, {'Active': 'false'})
            doc = m.Document(base / 'test.hpm')
            self.assertEqual(doc.normalized_attributes(doc.objects('Entities')[2], 'Entities')['Filename'], 'entities/b.ent')
            m.write_xml(delta, patches / 'test.map_delta')
            self.assertEqual(m.main(['apply', str(base), str(patches), '--out', str(preview)]), 0)
            self.assertEqual((preview / 'test.hpm_Entity').read_bytes(), original)
            self.assertTrue((preview / 'test.map_delta').exists())
            # Backups are resolved per track even when the main file is untouched.
            Path(str(track) + '.redux_bak').write_bytes(original)
            delta, count = m.diff_file(work / 'test.hpm', work / 'test.hpm')
            self.assertEqual(count, 1)

    def test_light_type_change(self):
        with tempfile.TemporaryDirectory() as folder:
            base, work = Path(folder) / 'base.ent', Path(folder) / 'work.ent'
            base.write_text('<Entity><ModelData><Entities><PointLight ID="5" Name="lamp"/></Entities></ModelData></Entity>')
            work.write_text('<Entity><ModelData><Entities><CylinderLight ID="5" Name="lamp" SourceLength="1"/></Entities></ModelData></Entity>')
            delta, count = m.diff_file(base, work)
            self.assertEqual(count, 2)
            doc = m.Document(base)
            stats, _ = m.apply_delta(doc, delta, m.FIRST_ADD_ID)
            self.assertEqual(stats.skipped, 0)
            self.assertEqual(list(doc.objects('Entities').values())[0].tag, 'CylinderLight')

    def test_diff_copies_new_files(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            base, work, out = root / 'base', root / 'work', root / 'out'
            lamp = 'entities/lamp/lamp.ent'
            for tree in (base, work):
                (tree / 'entities/lamp').mkdir(parents=True)
                (tree / lamp).write_text('<Entity><ModelData><Entities>'
                                         '<PointLight ID="5" Name="light" Radius="1"/>'
                                         '</Entities></ModelData></Entity>')
            (work / lamp).write_text((work / lamp).read_text().replace('Radius="1"', 'Radius="2"'))
            # A new prefab referencing a mesh nobody provides, and one deploy.sh placed.
            new = 'entities/lamp/lamp_area.ent'
            (work / new).write_text('<Entity><ModelData><Mesh Filename="entities/lamp/missing.dae"/>'
                                    '</ModelData></Entity>')
            (work / 'entities/lamp/overlay.ent').write_text('<Entity/>')
            (work / '.redux_overlay_manifest').write_text('entities/lamp/overlay.ent\n')

            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(out)]), 0)
            self.assertTrue((out / 'entities/lamp/lamp.ent_delta').is_file())
            self.assertEqual((out / new).read_bytes(), (work / new).read_bytes())
            self.assertFalse((out / 'entities/lamp/overlay.ent').exists())
            report = json.loads((out / 'generation-report.json').read_text())
            self.assertEqual(report['new_files'], [new])
            self.assertEqual(report['overlay_files_skipped'], ['entities/lamp/overlay.ent'])
            self.assertEqual(report['patches'][0]['modified'], 1)

            # A hand-placed file is never pruned; a copy that stopped being new is.
            (out / 'entities/lamp/hand_placed.ent').write_text('<Entity/>')
            (work / new).unlink()
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(out), '--prune']), 0)
            self.assertFalse((out / new).exists())
            self.assertTrue((out / 'entities/lamp/hand_placed.ent').exists())
            self.assertEqual(json.loads((out / 'generation-report.json').read_text())['new_files'], [])

            # --no-new-files only reports.
            (work / new).write_text('<Entity/>')
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(out), '--no-new-files']), 0)
            self.assertFalse((out / new).exists())
            self.assertEqual(json.loads((out / 'generation-report.json').read_text())['new_files_not_included'],
                             [new])

    def bake_trees(self, root):
        """base and work trees with one map, and a delta that adds, retargets,
        removes and gives an object a variable it never had."""
        base, work, patches = root / 'base', root / 'work', root / 'patches'
        for tree in (base, work):
            (tree / 'maps').mkdir(parents=True)
            (tree / 'maps/test.hpm').write_text('<HPLMap><GlobalSettings/></HPLMap>')
            (tree / 'maps/test.hpm_Entity').write_text('''<HPLMapTrack_Entity><Section Name="a">
<FileIndex_Entities NumOfFiles="1"><File Id="0" Path="entities/a.ent"/></FileIndex_Entities>
<Objects><Entity ID="1" Name="a" FileIndex="0" Active="true"/><Entity ID="2" Name="b" FileIndex="0" Active="true"/></Objects>
</Section></HPLMapTrack_Entity>''')
            (tree / 'maps/test.hpm_Sound').write_text('<HPLMapTrack_Sound><Section Name="a"><Objects/></Section></HPLMapTrack_Sound>')
        delta = '''<MapDelta Version="1" Target="maps/test.hpm">
<Remove Category="Entities" ID="2" Name="b"/>
<Modify Category="Entities" ID="1" Name="a"><SetAttr Filename="entities/new.ent" Extra="x"/><SetVar Name="Glow" Value="2"/></Modify>
<Add Category="Entities"><PointLight Name="lamp" WorldPos="1 2 3" Radius="4"/></Add></MapDelta>'''
        for tree in (patches, work):
            (tree / 'maps').mkdir(parents=True, exist_ok=True)
            (tree / 'maps/test.map_delta').write_text(delta)
        return base, work, patches

    def test_bake_round_trip(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            base, work, patches = self.bake_trees(root)
            original = (work / 'maps/test.hpm_Entity').read_bytes()
            self.assertEqual(m.main(['bake', str(work), str(patches)]), 0)
            doc = m.Document(work / 'maps/test.hpm')
            entity = doc.objects('Entities')[1]
            attrs = doc.normalized_attributes(entity, 'Entities')
            self.assertEqual((attrs['Filename'], attrs['Extra']), ('entities/new.ent', 'x'))
            self.assertEqual(m.get_user_vars(entity), {'Glow': '2'})
            self.assertNotIn(2, doc.objects('Entities'))
            self.assertIn('lamp', doc.all_names())
            self.assertEqual((work / 'maps/test.hpm_Entity.mapdelta-orig').read_bytes(), original)
            # Untouched tracks are not rewritten, and the overlay cannot apply twice.
            self.assertFalse((work / 'maps/test.hpm_Sound.mapdelta-orig').exists())
            self.assertFalse((work / 'maps/test.hpm.mapdelta-orig').exists())
            self.assertFalse((work / 'maps/test.map_delta').exists())
            baked = (work / 'maps/test.hpm_Entity').read_bytes()
            self.assertEqual(m.main(['bake', str(work), str(patches)]), 0)
            self.assertEqual((work / 'maps/test.hpm_Entity').read_bytes(), baked)
            # diff gives the same delta back.
            before = m.parse_xml(patches / 'maps/test.map_delta').getroot()
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches), '--prune']), 0)
            after = m.parse_xml(patches / 'maps/test.map_delta').getroot()
            self.assertEqual(m.count_delta_ops(before), m.count_delta_ops(after))

    def test_bake_refuses_to_drop_edits(self):
        with tempfile.TemporaryDirectory() as folder:
            _, work, patches = self.bake_trees(Path(folder))
            track = work / 'maps/test.hpm_Entity'
            Path(str(track) + '.redux_bak').write_bytes(track.read_bytes())
            edited = track.read_bytes().replace(b'Name="b" FileIndex="0" Active="true"',
                                                b'Name="b" FileIndex="0" Active="false"')
            track.write_bytes(edited)
            self.assertEqual(m.main(['bake', str(work), str(patches)]), 1)
            self.assertEqual(track.read_bytes(), edited)
            self.assertEqual(m.main(['bake', str(work), str(patches), '--force']), 0)
            self.assertNotEqual(track.read_bytes(), edited)

    def test_prune_keeps_what_deploy_installed(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            base, work, patches = self.bake_trees(root)
            for tree in (work, patches):
                (tree / 'lamp.ent').write_text('<Entity/>')
            (work / '.redux_overlay_manifest').write_text('lamp.ent\nmaps/test.map_delta\n')
            (patches / 'generation-report.json').write_text(json.dumps({'new_files': ['lamp.ent']}))
            for _ in range(2):
                self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches), '--prune']), 0)
                self.assertTrue((patches / 'maps/test.map_delta').is_file())
                self.assertTrue((patches / 'lamp.ent').is_file())
            # A shipped file edited in the working copy is refreshed.
            (work / 'lamp.ent').write_text('<Entity Edited="1"/>')
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches), '--prune']), 0)
            self.assertIn('Edited', (patches / 'lamp.ent').read_text())

    def test_textures_ship_and_game_files_do_not(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            base, work, out = root / 'base', root / 'work', root / 'out'
            for tree in (base, work):
                (tree / 'lights').mkdir(parents=True)
                (tree / 'lights/stock.dds').write_bytes(b'stock')
            (work / 'lights/baked.dds').write_bytes(b'baked')
            (work / 'lights/renamed.dds').write_bytes(b'stock')
            (work / 'lamp.ent').write_text('<Entity><ModelData><Entities><PointLight EmissionProfile="lights/baked.dds" '
                                           'Gobo="lights/stock.dds" GlassLobe="lights/renamed.dds"/></Entities></ModelData></Entity>')
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(out)]), 0)
            self.assertTrue((out / 'lights/baked.dds').is_file())
            self.assertFalse((out / 'lights/stock.dds').exists())
            self.assertFalse((out / 'lights/renamed.dds').exists())
            report = json.loads((out / 'generation-report.json').read_text())
            self.assertEqual(report['game_files_refused'], ['lights/renamed.dds'])

    def test_hpm_delta_suffix(self):
        self.assertEqual(m.delta_path_for('maps/example.hpm', 'out'), 'out/maps/example.map_delta')


class TextPatchTests(unittest.TestCase):
    BASE = b''.join(b'line %d\r\n' % i for i in range(1, 41))

    def trees(self, folder, modified):
        root = Path(folder)
        base, work, patches = root / 'base', root / 'work', root / 'patches'
        for tree, data in ((base, self.BASE), (work, modified)):
            (tree / 'script').mkdir(parents=True)
            (tree / 'script' / 'menu.hps').write_bytes(data)
        return base, work, patches

    def edited(self):
        return (self.BASE.replace(b'line 5\r\n', b'line five\r\n')
                         .replace(b'line 30\r\n', b'line 30\r\nline 30b\r\n'))

    def test_round_trip_keeps_crlf_and_backs_up(self):
        with tempfile.TemporaryDirectory() as folder:
            base, work, patches = self.trees(folder, self.edited())
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches)]), 0)
            patch = patches / 'script' / 'menu.hps_patch'
            text = patch.read_bytes()
            self.assertNotIn(b'\r', text)
            # Only the edits and their context travel, never the whole script.
            self.assertNotIn(b'line 15', text)
            report = json.loads((patches / m.REPORT_NAME).read_text())
            self.assertEqual(report['text_patches'], [dict(
                patch='script/menu.hps_patch', target='script/menu.hps', added_lines=2, removed_lines=1)])

            script = base / 'script' / 'menu.hps'
            args = ['apply', str(base), str(patches), '--in-place', '--backup', '--text-only']
            self.assertEqual(m.main(args), 0)
            self.assertEqual(script.read_bytes(), self.edited())
            self.assertEqual(Path(str(script) + m.BACKUP_SUFFIX).read_bytes(), self.BASE)
            # Re-running is a no-op, and a patched folder still diffs against its stash.
            self.assertEqual(m.main(args), 0)
            self.assertEqual(script.read_bytes(), self.edited())
            self.assertEqual(m.main(['diff', str(base), str(base), '--out', str(patches)]), 0)
            self.assertEqual(patch.read_bytes(), text)

    def test_line_ending_only_change_is_not_a_patch(self):
        with tempfile.TemporaryDirectory() as folder:
            base, work, patches = self.trees(folder, self.edited().replace(b'\r\n', b'\n'))
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches)]), 0)
            patch = m.TextPatch(patches / 'script' / 'menu.hps_patch')
            self.assertEqual((patch.added, patch.removed), (2, 1))
            (work / 'script' / 'menu.hps').write_bytes(self.BASE.replace(b'\r\n', b'\n'))
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches), '--prune']), 0)
            self.assertFalse((patches / 'script' / 'menu.hps_patch').exists())

    def test_prune_keeps_a_patch_installed_beside_an_original_script(self):
        with tempfile.TemporaryDirectory() as folder:
            base, work, patches = self.trees(folder, self.edited())
            args = ['diff', str(base), str(work), '--out', str(patches), '--prune']
            self.assertEqual(m.main(args), 0)
            patch = patches / 'script' / 'menu.hps_patch'
            expected = patch.read_bytes()
            # What a default deploy leaves: the original script and its patch.
            (work / 'script' / 'menu.hps').write_bytes(self.BASE)
            installed = work / 'script' / 'menu.hps_patch'
            installed.write_bytes(expected)
            self.assertEqual(m.main(args), 0)
            self.assertEqual(patch.read_bytes(), expected)
            installed.unlink()
            self.assertEqual(m.main(args), 0)
            self.assertFalse(patch.exists())

    def test_shifted_base_applies_by_context_and_mismatch_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            base, work, patches = self.trees(folder, self.edited())
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches)]), 0)
            script = base / 'script' / 'menu.hps'

            shifted = b'new first line\r\n' + self.BASE
            script.write_bytes(shifted)
            self.assertEqual(m.main(['apply', str(base), str(patches), '--in-place']), 0)
            self.assertEqual(script.read_bytes(), b'new first line\r\n' + self.edited())

            broken = self.BASE.replace(b'line 29\r\n', b'something else\r\n')
            script.write_bytes(broken)
            self.assertEqual(m.main(['apply', str(base), str(patches), '--in-place', '--backup']), 1)
            self.assertEqual(script.read_bytes(), broken)
            self.assertFalse(Path(str(script) + m.BACKUP_SUFFIX).exists())

    def test_missing_final_newline(self):
        with tempfile.TemporaryDirectory() as folder:
            modified = self.BASE + b'tail without newline'
            base, work, patches = self.trees(folder, modified)
            preview = Path(folder) / 'preview'
            self.assertEqual(m.main(['diff', str(base), str(work), '--out', str(patches)]), 0)
            self.assertEqual(m.main(['apply', str(base), str(patches), '--out', str(preview)]), 0)
            self.assertEqual((preview / 'script' / 'menu.hps').read_bytes(), modified)


if __name__ == '__main__':
    unittest.main()
