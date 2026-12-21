"""Test the offline cover bake with synthetic geometry (no game data required)."""
from pathlib import Path
from types import SimpleNamespace
import struct
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
import bake_fixture_profile as profile
from make_mesh_gobo import face_dirs, downsample, write_dds


class FixtureProfiles(unittest.TestCase):
    def test_cube_orientation(self):
        for face in range(6):
            d = face_dirs(face, 8)
            np.testing.assert_array_equal(profile.cube_indices(d, 8),
                                          np.arange(64) + 64 * face)

    def test_two_interfaces(self):
        d = np.array([[0., 0., 1.], [.6, 0., .8]])
        n = np.array([[0., 0., 1.]])
        inside, t1 = profile.refract(d, n, 1 / 1.5)
        self.assertAlmostEqual(inside[1, 0], .4)
        out, t2 = profile.refract(inside, n, 1.5)
        np.testing.assert_allclose(out, d)
        self.assertAlmostEqual((t1*t2)[0, 0], .96**2)
        _, tir = profile.refract(np.array([[.8, 0., .6]]), n, 1.5)
        self.assertEqual(tir.item(), 0)

    def test_textured_lens_and_cage(self):
        lens = np.array([[-1., -1., 1.], [1., -1., 1.], [0., 1., 1.]])
        uv = np.array([[0., 0.], [1., 0.], [.5, 1.]])
        opts = SimpleNamespace(threshold=.3, ior=1.5, roughness=0,
                               tint=[1, .5, 1], normal_strength=1)
        def shoot(mask, normal=None, cage=False):
            count = 2 if cage else 1
            return profile.trace(np.zeros((1, 3)), np.array([[0., 0., 1.]]),
                                 np.stack([lens, lens*2])[:count], np.stack([uv]*count),
                                 np.full((1, 1, 3), mask), normal, np.array([[[.5, .5, 1.]]]),
                                 opts, np.random.default_rng(0))
        self.assertEqual(len(shoot(0)[0]), 0)
        np.testing.assert_allclose(shoot(1)[2], np.array([[.5, .25, 1.]])*.96**2)
        self.assertFalse(shoot(1, cage=True)[2].any())
        self.assertLess(shoot(1, np.array([[[.65, .5, 1.]]]))[1][0, 0], 0)

    def test_tube_coordinates(self):
        # Shared with tests/scene/light_parameters.cpp (TubeProfileUV).
        points = np.array([[0, 1, 0], [.3, 0, 1], [-.6, -1, 0], [.6, 0, -1],
                           [1.6, 1, 0], [-5, 0, 0], [5, 0, 0]], dtype=float)
        u, v = profile.tube_profile_uv(points, 1.2)
        np.testing.assert_allclose(u, [.5, .6875, .125, .875, .9375, 0, 1], atol=1e-6)
        np.testing.assert_allclose(v[:5], [.5, .75, 1, .25, .5], atol=1e-6)
        # Continuous where the body meets an end.
        near = np.array([[.6 - 1e-6, 1, 0], [.6 + 1e-6, 1, 0]])
        self.assertAlmostEqual(*profile.tube_profile_uv(near, 1.2)[0], places=5)

    def test_capsule_exit(self):
        p = np.zeros((3, 3))
        d = np.array([[0., 1., 0.], [1., 0., 0.], [.6, .8, 0.]])
        np.testing.assert_allclose(profile.capsule_exit(p, d, 2, .5),
                                   [[0, .5, 0], [1.5, 0, 0], [.375, .5, 0]], atol=1e-9)

    def tube(self, tris, **extra):
        opts = SimpleNamespace(threshold=.3, ior=1.5, roughness=0, tint=[1, 1, 1],
                               normal_strength=1, size=8, samples=4, tube=1.2, radius=.02,
                               emit_ends=False, receiver_distance=.5, layers=2,
                               origin=np.zeros(3))
        opts.__dict__.update(extra)
        tris = np.array(tris, dtype=float).reshape(-1, 3, 3)
        uvs = np.zeros((len(tris), 3, 2))
        # A black illumination map: every triangle is opaque housing.
        return profile.bake_tube(opts, tris, uvs, np.zeros((1, 1, 3)), None, None,
                                 np.eye(3), np.random.default_rng(0))

    def test_tube_without_fixture(self):
        np.testing.assert_allclose(self.tube([]), 1)

    def test_tube_housing_and_bracket(self):
        def quad(a, b, c, d):
            return [a, b, c, a, c, d]
        # A plate above the tube: +Y is v = 0.5, -Y the wrap at v = 0 and 1.
        plate = quad([-2, .1, -2], [2, .1, -2], [2, .1, 2], [-2, .1, 2])
        image = self.tube(plate).mean(axis=2)
        rows = len(image)
        up = image[rows // 2 - 2:rows // 2 + 2, 2:6]      # +Y
        down = np.vstack([image[:2, 2:6], image[-2:, 2:6]])  # -Y
        self.assertLess(up.max(), .05)
        self.assertGreater(down.min(), .95)
        # A bracket under the tube's centre shadows the middle of the body only.
        bracket = quad([-.15, -.1, -.3], [.15, -.1, -.3], [.15, -.1, .3], [-.15, -.1, .3])
        image = self.tube(bracket, size=16, receiver_distance=.15).mean(axis=2)
        below = np.vstack([image[:2], image[-2:]]).mean(axis=0)
        self.assertLess(below[7:9].mean(), .3)
        self.assertGreater(below[3], .9)
        self.assertGreater(below[12], .9)

    def test_dds_layout(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'filter.dds'
            image = np.full((2, 2, 3), [1., .5, 0.])
            chain = [image, downsample(image)]
            write_dds(path, [chain], 2)
            with Image.open(path) as source:
                self.assertEqual(source.getpixel((0, 0)), (255, 128, 0, 255))
            write_dds(path, [chain]*6, 2)
            data = path.read_bytes()
            self.assertEqual(struct.unpack_from('<I', data, 112)[0], 0xfe00)
            self.assertEqual(len(data), 128 + 6 * (4+1)*4)
            self.assertEqual(data[-4:], bytes([0, 128, 255, 255]))
            # Non-square capsule map: 2 wide, 8 tall, full chain to 1x1.
            tall = np.zeros((8, 2, 3))
            chain = [tall]
            while max(chain[-1].shape[:2]) > 1:
                chain.append(downsample(chain[-1]))
            write_dds(path, [chain], 2)
            data = path.read_bytes()
            self.assertEqual(struct.unpack_from('<II', data, 12), (8, 2))
            self.assertEqual([m.shape[:2] for m in chain], [(8, 2), (4, 1), (2, 1), (1, 1)])
            self.assertEqual(len(data), 128 + 4 * (16 + 4 + 2 + 1))


if __name__ == '__main__':
    unittest.main()
