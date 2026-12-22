"""Check the Standard renderer's shadow and material descriptor layouts."""

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

if __package__:
    from .standard_cull_shader_validation import SLANG_FLAGS, SLANG_ROOT, find_slangc
else:
    from standard_cull_shader_validation import SLANG_FLAGS, SLANG_ROOT, find_slangc


class StandardRadianceShaderValidation(unittest.TestCase):
    def compile_shader(self, source):
        compiler = find_slangc()
        disassembler = shutil.which("spirv-dis")
        if not compiler or not disassembler:
            self.skipTest("Slang and SPIR-V Tools required")
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "shader.spv"
            subprocess.run([compiler, SLANG_ROOT / source, *SLANG_FLAGS,
                            "-I", SLANG_ROOT, "-o", target], check=True)
            return subprocess.check_output([disassembler, target], text=True)

    def test_materials_have_no_atlas_bindings(self):
        for variant in ("light", "lightRc", "translucent", "waterReflection"):
            with self.subTest(variant=variant):
                shader = self.compile_shader(f"Standard/Standard.{variant}.3d.slang")
                self.assertNotRegex(shader, r"standard(?:Point|Area|Spot)?Shadow(?:Map|Tiles)")
                self.assertEqual("gRcLightLobe" in shader, variant == "lightRc")
                self.assertEqual("gRcCache" in shader, variant != "light")

    def test_light_visibility_rides_the_probe_rays(self):
        # Shadows of direct light: shadow rays from the probes' pixel rays,
        # stored in the probe cache. No separate shadow pass.
        shader = self.compile_shader("RC/RcSplit.cs.slang")
        self.assertIn("gRtAccel", shader)
        self.assertIn("gRcCache", shader)
        self.assertFalse((SLANG_ROOT / "RC/RcShadow.cs.slang").exists())


if __name__ == "__main__":
    unittest.main()
