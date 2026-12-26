"""Exercise SOMA's actual Slang attenuation and glow fade functions on the CPU."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

SHADER = """
import Underwater;
import TranslucentFade;
RWStructuredBuffer<float4> result;

[shader("compute")]
[numthreads(1,1,1)]
void probe()
{
    float3 tint = float3(0.1, 0.4, 0.5);
    result[0] = float4(waterAbsorption(tint, 0), fogRamp(10, 10, 80, 0.5, true));
    result[1] = float4(waterAbsorption(tint, 1), fogRamp(20, 0, 80, 0.5, true));
    result[2] = float4(fogRamp(20, 0, 80, 0.5, false), fogRamp(100, 0, 80, 0.5, true),
                       fogRamp(10, 0, 0, 1, true), fogRamp(40, 0, 80, 1, true));
    // A 512 m glow plane 40 m away fades out at all four vertices.
    float3 n = float3(0,0,1);
    result[3] = float4(translucentAngleFade(n, float3(256,256,40)),
                       translucentAngleFade(n, float3(-256,-256,40)),
                       translucentAngleFade(n, float3(0,0,40)),
                       translucentAngleFade(n, float3(0,0,-40)));
}
"""

DRIVER = """
#include "probe.cpp"
#include <cassert>
#include <cmath>
int main() {
    Vector<float, 4> values[4]{};
    GlobalParams_0 params{};
    params.result_0 = {values, 4};
    ComputeVaryingInput range{};
    range.endGroupID = {1,1,1};
    probe(&range, nullptr, &params);
    auto near = [](float a, float b) { return std::abs(a-b) < 1e-5f; };
    assert(values[0].x == 1 && values[0].y == 1 && values[0].z == 1 && values[0].w == 0);
    assert(near(values[1].x, std::pow(0.1f, 1.2f)));
    assert(near(values[1].y, std::pow(0.4f, 1.2f)));
    assert(near(values[1].z, std::pow(0.5f, 1.2f)));
    assert(near(values[1].w, std::sqrt((0.103515625f + 0.25f) / 2)));
    assert(values[2].x == 0.5f && values[2].y == 1 && values[2].z == 0 && values[2].w == 0.5f);
    assert(values[3].x == 0 && values[3].y == 0 && values[3].z == 1 && values[3].w == 1);
}
"""


class UnderwaterTest(unittest.TestCase):
    def test_attenuation(self):
        compiler = next((ROOT / "build-premake/_deps/slang-prebuilt").glob("*/bin/slangc"),
                        shutil.which("slangc"))
        if not compiler:
            self.skipTest("slangc unavailable")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path / "probe.slang").write_text(SHADER)
            (path / "driver.cpp").write_text(DRIVER)
            subprocess.run([compiler, "probe.slang", "-I", ROOT / "soma/slang", "-target",
                            "cpp", "-entry", "probe", "-o", "probe.cpp"], cwd=tmp, check=True)
            subprocess.run(["c++", "-std=c++17", "driver.cpp", "-o", "test"], cwd=tmp, check=True)
            subprocess.run([path / "test"], cwd=tmp, check=True)


if __name__ == "__main__":
    unittest.main()
