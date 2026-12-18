"""Compile the actual Camera translation unit with its vendored math headers."""
import pathlib
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

class CameraExtendedCompileTest(unittest.TestCase):
    def test_camera_compiles(self):
        math_header = next(ROOT.glob('HPL2/**/ml.h'))
        subprocess.run(['g++', '-std=c++17', '-fsyntax-only',
                        '-I' + str(ROOT / 'HPL2/core/include'),
                        '-I' + str(math_header.parent),
                        str(ROOT / 'HPL2/core/sources/scene/Camera.cpp')], check=True)

if __name__ == '__main__':
    unittest.main()
