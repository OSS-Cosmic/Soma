"""SOMA delta integration tests using the runtime converter."""
import importlib.util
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

    def test_hpm_delta_suffix(self):
        self.assertEqual(m.delta_path_for('maps/example.hpm', 'out'), 'out/maps/example.map_delta')


if __name__ == '__main__':
    unittest.main()
