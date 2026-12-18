"""Execute the production control calculations without a physics-world fixture."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

class CharacterBodyControls(unittest.TestCase):
    def test_retail_calculations(self):
        source = (ROOT / 'HPL2/core/sources/physics/CharacterBody.cpp').read_text()
        start = source.index('\tvoid iCharacterBody::SetGroundAngleMin')
        end = source.index('\tvoid iCharacterBody::AlignPosAddAccordingToGroundNormal', start)
        program = '''#include <cmath>
#include <cassert>
using std::cos; using std::acos;
struct iCharacterBody {
 float mfGroundAngleMinCos, mfPushForce, mfPushImpulse;
 bool mbMassScaledPush;
 void SetGroundAngleMin(float);
 float GetGroundAngleMin();
 float GetBodyPushForce(float) const;
};
''' + source[start:end] + '''
int main() {
 iCharacterBody b{};
 b.mbMassScaledPush=true; b.mfPushForce=100; b.mfPushImpulse=3;
 assert(b.GetBodyPushForce(10)==30);
 assert(b.GetBodyPushForce(100)==100);
 assert(b.GetBodyPushForce(0)==0);
 b.mbMassScaledPush=false; assert(b.GetBodyPushForce(10)==100);
 b.SetGroundAngleMin(0.6f);
 assert(std::abs(b.GetGroundAngleMin()-0.6f)<1e-6f);
 assert(0.9f >= b.mfGroundAngleMinCos);
 assert(!(0.5f >= b.mfGroundAngleMinCos));
 b.SetGroundAngleMin(0); assert(b.mfGroundAngleMinCos==1);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = pathlib.Path(tmp)/'test.cpp'
            cpp.write_text(program)
            exe = pathlib.Path(tmp)/'test'
            subprocess.run(['c++', '-std=c++20', str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == '__main__':
    unittest.main()
