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
