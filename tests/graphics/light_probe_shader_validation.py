"""Compile both probe consumers and validate their host/GPU buffer contracts."""

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "soma/slang"


class LightProbeShaderValidation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compilers = sorted(
            (ROOT / "build-premake/_deps/slang-prebuilt").glob("*/bin/slangc*")
        )
        if not compilers:
            raise unittest.SkipTest("slangc not present; run a build first")
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.outputs = {}
        for product in ("soma",):
            for shader in (
                "Probe/LightProbePass.cs",
                "Probe/TranslucentLightProbe.cs",
                "Translucent/Translucent.frag",
                "RC/RcProbe.cs",
                "RC/RcProbeDirect.cs",
                "Standard/Standard.translucent.3d",
                "Standard/Standard.particle.3d",
            ):
                output = Path(cls.temp.name) / f"{product}-{Path(shader).name}.spv"
                command = [
                    str(compilers[-1]), str(SHADERS / f"{shader}.slang"),
                    "-target", "spirv", "-profile", "sm_6_6",
                    "-emit-spirv-directly", "-fvk-use-entrypoint-name",
                    "-matrix-layout-column-major", "-fvk-use-scalar-layout",
                    "-I", str(SHADERS), "-o", str(output),
                ]
                result = subprocess.run(command, capture_output=True, text=True)
                if result.returncode:
                    raise AssertionError(f"{product} {shader}:\n{result.stderr}")
                cls.outputs[product, shader] = output

    def disassemble(self, output):
        tool = shutil.which("spirv-dis")
        if not tool:
            self.skipTest("spirv-dis not installed")
        return subprocess.check_output([tool, str(output)], text=True)

    def assert_offsets(self, text, struct, expected):
        names = dict(
            re.findall(rf'OpMemberName %{struct}\w* (\d+) "(\w+)"', text)
        )
        offsets = dict(
            re.findall(rf"OpMemberDecorate %{struct}\w* (\d+) Offset (\d+)", text)
        )
        actual = {names[index]: int(offset) for index, offset in offsets.items()}
        self.assertEqual(actual, expected)

    def test_spirv_validation(self):
        tool = shutil.which("spirv-val")
        if not tool:
            self.skipTest("spirv-val not installed")
        for key, output in self.outputs.items():
            with self.subTest(shader=key):
                result = subprocess.run(
                    [tool, "--scalar-block-layout", str(output)],
                    capture_output=True, text=True,
                )
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_probe_dispatch_and_buffer_layout(self):
        for key, output in self.outputs.items():
            if not key[1].startswith("Probe/"):
                continue
            with self.subTest(shader=key):
                text = self.disassemble(output)
                self.assertIn("OpExecutionMode %csMain LocalSize 64 1 1", text)
                self.assert_offsets(text, "LightProbeRequest", {
                    "posW": 0, "excludeId": 12, "halfExtent": 16, "flags": 28,
                })
                self.assert_offsets(text, "LightProbeResult", {"irradiance": 0, "padding": 12})
                for record, stride in (("LightProbeRequest", 32), ("LightProbeResult", 16)):
                    self.assertRegex(text, rf"OpDecorate %_runtimearr_{record}\w* ArrayStride {stride}")
                for binding, name in enumerate(("gProbeRequests", "gProbeResults")):
                    self.assertIn(f"OpDecorate %{name} Binding {binding}", text)
                    self.assertIn(f"OpDecorate %{name} DescriptorSet 2", text)
                # Upload heaps may only be read, whereas results must be writable.
                self.assertIn("OpDecorate %gProbeRequests NonWritable", text)
                self.assertNotIn("OpDecorate %gProbeResults NonWritable", text)
                if "Translucent" in key[1]:
                    self.assert_offsets(text, "TranslucentProbePC", {"probeBase": 0, "probeCount": 4})
                else:
                    self.assert_offsets(text, "LightProbePC", {"probeBase": 0, "probeCount": 4})

    def test_standard_sensor_shares_the_probe_contract(self):
        for key, output in self.outputs.items():
            if not key[1].startswith("RC/"):
                continue
            with self.subTest(shader=key):
                text = self.disassemble(output)
                self.assert_offsets(text, "LightProbeRequest", {
                    "posW": 0, "excludeId": 12, "halfExtent": 16, "flags": 28,
                })
                self.assert_offsets(text, "RcProbePush", {"probeBase": 0, "probeCount": 4, "resultsPerProbe": 8})
                self.assertIn("OpDecorate %gProbeRequests NonWritable", text)
                # The direct sensor runs on frames with no cascade cache.
                self.assertEqual("gRcCache" in text, "Direct" not in key[1])

    def ray_masks(self, text):
        """Every constant that can reach a ray query's cull mask."""
        defs = dict(re.findall(r"^ *(%\w+) = (Op.*)$", text, re.M))
        stores = {}
        for pointer, value in re.findall(r"OpStore (%\w+) (%\w+)", text):
            stores.setdefault(pointer, set()).add(value)
        masks, seen = set(), set()
        pending = re.findall(r"OpRayQueryInitializeKHR %\w+ %\w+ %\w+ (%\w+)", text)
        while pending:
            name = pending.pop()
            if name in seen:
                continue
            seen.add(name)
            op, _, *args = defs.get(name, "OpUndef -").split()
            if op == "OpConstant":
                masks.add(int(args[0]))
            elif op == "OpLoad":
                pending.extend(stores.get(args[0], ()))
            elif op == "OpSelect":
                pending.extend(args[1:])
            elif op == "OpPhi":
                pending.extend(args[::2])
            elif op in ("OpCopyObject", "OpBitcast"):
                pending.append(args[0])
        return masks

    def test_probe_rays_pass_held_models(self):
        """kRayMaskProbeOpaque / kRayMaskProbeShadow reach the probes' rays."""
        for key, output in self.outputs.items():
            if not key[1].startswith(("Probe/", "RC/")):
                continue
            with self.subTest(shader=key):
                masks = self.ray_masks(self.disassemble(output))
                self.assertIn(0x20, masks)
                if "Direct" not in key[1]:
                    self.assertIn(0x10, masks)

    def test_standard_fragments_read_the_light_level_probes(self):
        for shader in ("Standard/Standard.translucent.3d", "Standard/Standard.particle.3d"):
            with self.subTest(shader=shader):
                text = self.disassemble(self.outputs["soma", shader])
                for decoration in ("Binding 80", "DescriptorSet 2", "NonWritable"):
                    self.assertIn(f"OpDecorate %gLightLevelProbes {decoration}", text)

    def test_fragment_result_binding_and_push_layout(self):
        for product in ("soma",):
            with self.subTest(product=product):
                text = self.disassemble(self.outputs[product, "Translucent/Translucent.frag"])
                self.assert_offsets(text, "TranslucentPushConstants", {
                    "blendMode": 0, "sceneAlpha": 4, "options": 8, "lightProbeIndex": 12,
                })
                self.assert_offsets(text, "LightProbeResult", {"irradiance": 0, "padding": 12})
                for decoration in ("Binding 3", "DescriptorSet 2", "NonWritable"):
                    self.assertIn(f"OpDecorate %gTranslucentProbeResults {decoration}", text)


if __name__ == "__main__":
    unittest.main()
