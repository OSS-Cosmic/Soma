#!/usr/bin/env python3
"""Bake a point-light cube-map gobo by ray tracing a lamp's own mesh.

The engine looks a point light's cube gobo up by the direction from the
light origin, but shades a tube light from the point of its segment closest
to the receiver. The bake does the same: for each cube direction it places
receivers at --distances along it, finds each one's closest tube point, and
traces from there (plus --spread either side along the tube, for soft
edges) to the receiver against every opaque triangle of the lamp model.
Triangles whose illumination texture is bright (the glowing glass) count as
clear, and a ray is lit only if it crosses one of them and meets no opaque
triangle; rays that meet nothing went out through a hole in the
model (an open back, a cut-out without backing) and count as blocked. Lamp shells are often single-sided, and shadow rays cull the faces
they meet from outside, so the gobo is then the only thing that blocks.

Coordinates: --origin is the light position in the model's local space;
--map gives each light-local axis (x, y, z) as a signed model axis, e.g.
"-x,z,y" means light +X = model -X, light +Y = model +Z, light +Z = model +Y.
The tube runs along light-local X.

Writes an uncompressed A8R8G8B8 DDS cube map with a full mip chain.
"""
import argparse
import re
import struct

import numpy as np
from PIL import Image


def load_dae(path, *, per_vertex=False):
    with open(path) as f:
        s = f.read()

    def arr(suffix):
        m = re.search(r'<float_array id="([^"]*%s[^"]*)"[^>]*>([^<]*)<' % suffix, s)
        return np.array(m.group(2).split(), dtype=float)

    pos = arr('positions').reshape(-1, 3)
    uvs = arr('(?:map1|Texture)').reshape(-1, 2)
    prim = re.search(r'<(?:triangles|polylist)[^>]*>(.*?)</(?:triangles|polylist)>', s, re.S).group(1)
    inputs = re.findall(r'<input semantic="(\w+)"[^>]*offset="(\d+)"', prim)
    stride = max(int(o) for _, o in inputs) + 1
    off = {sem: int(o) for sem, o in inputs}
    vcount = re.search(r'<vcount>([^<]*)</vcount>', prim)
    if vcount is not None:
        assert set(vcount.group(1).split()) == {'3'}, 'only triangulated meshes'
    idx = np.array(re.search(r'<p>([^<]*)</p>', prim).group(1).split(), dtype=int).reshape(-1, 3, stride)
    tris = pos[idx[:, :, off['VERTEX']]]
    tuv = uvs[idx[:, :, off['TEXCOORD']]]
    return tris, tuv if per_vertex else tuv.mean(axis=1)


def glass_mask(tuv, illum_path, threshold):
    img = np.asarray(Image.open(illum_path).convert('RGB'), dtype=float).max(axis=-1) / 255.0
    h, w = img.shape
    x = np.clip(((tuv[:, 0] % 1.0) * w).astype(int), 0, w - 1)
    y = np.clip(((1.0 - tuv[:, 1] % 1.0) * h).astype(int), 0, h - 1)
    return img[y, x] > threshold


def face_dirs(face, n):
    # D3D / Vulkan cube face order and orientation (+X, -X, +Y, -Y, +Z, -Z).
    c = (np.arange(n) + 0.5) / n * 2.0 - 1.0
    u, v = np.meshgrid(c, c)  # u right, v down
    one = np.ones_like(u)
    d = {
        0: (one, -v, -u),
        1: (-one, -v, u),
        2: (u, one, v),
        3: (u, -one, -v),
        4: (u, -v, one),
        5: (-u, -v, -one),
    }[face]
    d = np.stack(d, axis=-1).reshape(-1, 3)
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def parse_map(text):
    m = np.zeros((3, 3))
    for row, item in enumerate(text.split(',')):
        item = item.strip()
        sign = -1.0 if item.startswith('-') else 1.0
        m[row, 'xyz'.index(item.lstrip('+-'))] = sign
    return m  # model = light @ m


def nearest_hit(origins, dirs, tris, tmax, chunk=2048, *, hits=None):
    """Nearest hit distance of rays (origin, unit dir, max t per ray) against triangles
    (both sides); inf where nothing is hit before tmax."""
    out = np.full(len(dirs), np.inf)
    if len(tris) == 0:
        return out
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    e1, e2 = b - a, c - a
    for s in range(0, len(dirs), chunk):
        o = origins[s:s + chunk, None, :]
        d = dirs[s:s + chunk, None, :]
        p = np.cross(d, e2)
        det = np.einsum('rtk,tk->rt', p, e1)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        t0 = o - a
        u = np.einsum('rtk,rtk->rt', t0, p) * inv
        q = np.cross(t0, e1)
        v = np.einsum('rtk,rtk->rt', d, q) * inv
        t = np.einsum('rtk,tk->rt', q, e2) * inv
        h = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-5) & (t < tmax[s:s + chunk, None])
        valid = np.where(h, t, np.inf)
        out[s:s + chunk] = valid.min(axis=1)
        if hits is not None:
            rows = np.arange(len(valid))
            ids = valid.argmin(axis=1)
            hits[s:s + chunk] = np.column_stack((ids, u[rows, ids], v[rows, ids]))
    return out


def lit(origins, dirs, glass, opaque, tmax):
    """A ray is lit only if it crosses the glass and meets no metal on the way
    to the receiver (cage bars sit outside the glass).
    Rays that meet nothing went out through a hole in the model (an open
    back, a cut-out whose backing is missing): those count as blocked."""
    tg = nearest_hit(origins, dirs, glass, tmax)
    to = nearest_hit(origins, dirs, opaque, tmax)
    return np.isfinite(tg) & ~np.isfinite(to)


def downsample(img):
    # Halve each dimension that is still above one texel (non-square chains).
    h, w = img.shape[:2]
    fh, fw = min(h, 2), min(w, 2)
    return img.reshape(h // fh, fh, w // fw, fw, *img.shape[2:]).mean(axis=(1, 3))


def write_dds(path, faces_mips, size):
    mips = len(faces_mips[0])
    flags = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000
    pf = struct.pack('<II4sIIIII', 32, 0x41, b'\0\0\0\0', 32,
                     0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    caps = 0x1000 | 0x8 | 0x400000
    caps2 = (0x200 | 0xFC00) if len(faces_mips) == 6 else 0
    # `size` is the width; the height comes from the top mip (cube faces are square).
    height = faces_mips[0][0].shape[0]
    header = struct.pack('<4sIIIIIII', b'DDS ', 124, flags, height, size, size * 4, 0, mips)
    header += b'\0' * 44 + pf + struct.pack('<IIIII', caps, caps2, 0, 0, 0)
    with open(path, 'wb') as f:
        f.write(header)
        for face in faces_mips:
            for m in face:
                g = np.clip(np.round(m * 255.0), 0, 255).astype(np.uint8)
                rgb = np.repeat(g[..., None], 3, axis=-1) if g.ndim == 2 else g
                alpha = np.full((*g.shape[:2], 1), 255, dtype=np.uint8)
                f.write(np.concatenate((rgb[..., ::-1], alpha), axis=-1).tobytes())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('dae')
    p.add_argument('illum')
    p.add_argument('out')
    p.add_argument('--origin', type=float, nargs=3, required=True, help='light position, model space')
    p.add_argument('--map', default='x,y,z', help='light-local axes as signed model axes')
    p.add_argument('--length', type=float, default=0.0, help='tube length (light-local X)')
    p.add_argument('--distances', type=float, nargs='*', default=[0.12, 0.25, 0.5, 1.0],
                   help='receiver distances from the origin (m) averaged per direction')
    p.add_argument('--plane', type=float, nargs=4, metavar=('NX', 'NY', 'NZ', 'D'), action='append',
                   help='mounting surface in model space (n.p = D, n pointing away from it); repeatable. '
                        'Directions that reach it within --plane-max get that receiver too')
    p.add_argument('--combine', choices=['planes', 'mean', 'min'], default='planes',
                   help='planes: directions that reach a --plane use the darkest of those planes, the '
                        'rest average --distances; mean: average every receiver; min: darkest receiver')
    p.add_argument('--plane-max', type=float, default=2.0)
    p.add_argument('--spread', type=float, default=0.02,
                   help='extra tube samples this far either side of the closest point (m)')
    p.add_argument('--size', type=int, default=128)
    p.add_argument('--element-radius', type=float, nargs=3, metavar=('R', 'TOL', 'HALF'),
                   help='emitter cylinder around the tube axis through --origin projected to the model axis: '
                        'triangles within TOL of radius R and HALF of the centre along the axis are the clear '
                        'element (instead of the illum texture)')
    p.add_argument('--element-center', type=float, nargs=3, default=[0.0, 0.0, 0.0],
                   help='a point on the emitter cylinder axis, model space')
    p.add_argument('--threshold', type=float, default=0.3, help='illum brightness that counts as glass')
    p.add_argument('--floor', type=float, default=0.0, help='minimum transmission (fakes thin-metal bounce)')
    p.add_argument('--cut', type=float, nargs=3, metavar=('NX', 'NY', 'NZ'),
                   help='model-space normal of the lamp back: directions behind it get no light, '
                        'whatever is (or is not) mounted there')
    p.add_argument('--cut-angle', type=float, default=0.0,
                   help='degrees behind the --cut plane where the cut starts; the light origin sits in '
                        'front of the lamp back, so rays to the mounting wall lean slightly backwards')
    p.add_argument('--cut-soft', type=float, default=3.0, help='--cut edge softness, degrees')
    args = p.parse_args()

    tris, tuv = load_dae(args.dae)
    m = parse_map(args.map)
    if args.element_radius is not None:
        # The emitter is a cylinder about the tube axis: pick its triangles by shape.
        R, tol, halfx = args.element_radius
        ax = np.array([1.0, 0.0, 0.0]) @ m
        rel = tris - np.array(args.element_center)
        along_t = rel @ ax
        radial = np.linalg.norm(rel - along_t[..., None] * ax, axis=-1)
        glass = (np.abs(radial - R) < tol).all(axis=1) & (np.abs(along_t) < halfx).all(axis=1)
    else:
        glass = glass_mask(tuv, args.illum, args.threshold)
    opaque = tris[~glass]
    clear = tris[glass]
    print(f'{len(tris)} triangles, {glass.sum()} glass, {len(opaque)} opaque')

    origin = np.array(args.origin)
    axis = np.array([1.0, 0.0, 0.0]) @ m
    half = 0.5 * args.length
    shifts = [0.0] if args.spread <= 0 else [-args.spread, 0.0, args.spread]

    faces = []
    for face in range(6):
        dirs = face_dirs(face, args.size) @ m
        vis = np.zeros(len(dirs))
        count = 0
        # Each receiver: (points, mask of directions it applies to).
        receivers = [(origin + dirs * r, np.ones(len(dirs), dtype=bool), False) for r in args.distances]
        for plane in args.plane or []:
            n = np.array(plane[:3]) / np.linalg.norm(plane[:3])
            dn = dirs @ n
            t = (plane[3] - origin @ n) / np.where(dn < -1e-6, dn, -1e-6)
            onplane = (dn < -1e-6) & (t > 0) & (t < args.plane_max)
            receivers.append((origin + dirs * t[:, None], onplane, True))
        total = np.zeros(len(dirs))
        weight = np.zeros(len(dirs))
        lowest = np.ones(len(dirs))
        plane_low = np.ones(len(dirs))
        plane_any = np.zeros(len(dirs), dtype=bool)
        free_total = np.zeros(len(dirs))
        free_count = 0
        for recv, use, is_plane in receivers:
            along = np.clip((recv - origin) @ axis, -half, half)
            acc = np.zeros(len(dirs))
            for shift in shifts:
                q = origin + np.clip(along + shift, -half, half)[:, None] * axis
                seg = recv - q
                dist = np.linalg.norm(seg, axis=1)
                acc += lit(q, seg / np.maximum(dist, 1e-9)[:, None], clear, opaque, dist)
            acc /= len(shifts)
            total += np.where(use, acc, 0.0)
            weight += use
            lowest = np.where(use, np.minimum(lowest, acc), lowest)
            if is_plane:
                plane_low = np.where(use, np.minimum(plane_low, acc), plane_low)
                plane_any |= use
            else:
                free_total += acc
                free_count += 1
        if args.combine == 'min':
            vis = lowest
        elif args.combine == 'mean':
            vis = total / np.maximum(weight, 1.0)
        else:
            vis = np.where(plane_any, plane_low, free_total / max(free_count, 1))
        vis = np.maximum(vis, args.floor)
        if args.cut is not None:
            n = np.array(args.cut) / np.linalg.norm(args.cut)
            vis = vis * np.clip(((dirs @ n) + np.sin(np.radians(args.cut_angle))) / np.sin(np.radians(args.cut_soft)), 0.0, 1.0)
        img = vis.reshape(args.size, args.size)
        chain = [img]
        while chain[-1].shape[0] > 1:
            chain.append(downsample(chain[-1]))
        faces.append(chain)
        print(f'face {face}: mean visibility {img.mean():.3f}')
    write_dds(args.out, faces, args.size)
    print(f'wrote {args.out}: {args.size}^2 x6, {len(faces[0])} mips')


if __name__ == '__main__':
    main()
