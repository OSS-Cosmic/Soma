"""Compile the actual Camera translation unit on its own."""
import pathlib
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

class CameraExtendedCompileTest(unittest.TestCase):
    def test_camera_compiles(self):
        subprocess.run(['g++', '-std=c++20', '-fsyntax-only',
                        '-I' + str(ROOT / 'HPL2/core/include'),
                        '-I' + str(ROOT / 'HPL2/extern/AngelScript_2.38.0/include'),
                        str(ROOT / 'HPL2/core/sources/scene/Camera.cpp')], check=True)

if __name__ == '__main__':
    unittest.main()
