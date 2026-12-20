#!/usr/bin/env python3
"""Exercise the DDS loader against the existing Linux Release build."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2] / "build-premake"


def fixture(fourcc=113, faces=0xfe00, height=4, mips=3):
    header = bytearray(128)
    struct.pack_into("<4s7I", header, 0, b"DDS ", 124, 0x21007, height, 4, 0, 0, mips)
    struct.pack_into("<3I", header, 76, 32, 4, fourcc)
    struct.pack_into("<2I", header, 108, 0x401008, faces)
    if fourcc == 113:
        return header + b"".join(
            struct.pack("<4H", 0x3c00 + face, 0x4000 + mip, 0xbc00, 0x3c00) * (4 >> mip)**2
            for face in range(6) for mip in range(3))
    return header + bytes(6 * 8)


DDPF_ALPHAPIXELS, DDPF_ALPHA, DDPF_FOURCC, DDPF_RGB, DDPF_LUMINANCE = 0x1, 0x2, 0x4, 0x40, 0x20000


def dds(width, height, payload, pf_flags=0, bits=0, masks=(0, 0, 0, 0), fourcc=b"\0\0\0\0",
        mips=1, depth=0, caps2=0, dx10=None):
    """Minimal DDS writer: header, optional DX10 header, raw payload."""
    header = bytearray(128)
    flags = 0x1007 | (0x20000 if mips > 1 else 0) | (0x800000 if depth else 0)
    struct.pack_into("<4s7I", header, 0, b"DDS ", 124, flags, height, width, 0, depth, mips)
    struct.pack_into("<2I4s5I", header, 76, 32, pf_flags, fourcc, bits, *masks)
    struct.pack_into("<2I", header, 108, 0x1000 | (0x400008 if mips > 1 else 0), caps2)
    if dx10 is not None:
        header += struct.pack("<5I", *dx10)
    return bytes(header) + payload


def pixels(count, size):
    """Pixel i holds bytes i*16 + channel."""
    return bytes(i * 16 + c for i in range(count) for c in range(size))


def bc7_solid_red():
    """BC7 mode 6, both endpoints R=127 G=B=0 A=127, p-bits 0: decodes to (254, 0, 0, 254)."""
    bits = 1 << 6                       # mode 6
    for i, value in enumerate([127, 127, 0, 0, 0, 0, 127, 127]):
        bits |= value << (7 + 7 * i)     # R0 R1 G0 G1 B0 B1 A0 A1
    return bits.to_bytes(16, "little")


def extra_fixtures():
    bgra = (0xff0000, 0xff00, 0xff, 0xff000000)
    rgba = (0xff, 0xff00, 0xff0000, 0xff000000)
    bc5_payload = bytes(range(64))
    return {
        "a8.dds": dds(2, 2, pixels(4, 1), DDPF_ALPHA, 8, (0, 0, 0, 0xff)),
        "l8.dds": dds(2, 2, pixels(4, 1), DDPF_LUMINANCE, 8, (0xff, 0, 0, 0)),
        "bgra.dds": dds(2, 2, pixels(4, 4), DDPF_RGB | DDPF_ALPHAPIXELS, 32, bgra),
        "rgba.dds": dds(2, 2, pixels(4, 4), DDPF_RGB | DDPF_ALPHAPIXELS, 32, rgba),
        "bgrx.dds": dds(2, 2, pixels(4, 4), DDPF_RGB, 32, bgra[:3] + (0,)),
        # Shipped content: 24-bit BGR with a stray alpha mask.
        "bgr24.dds": dds(2, 2, pixels(4, 3), DDPF_RGB, 24, bgra),
        "rgb24.dds": dds(2, 2, pixels(4, 3), DDPF_RGB, 24, rgba[:3] + (0,)),
        "bc5u.dds": dds(8, 8, bc5_payload, DDPF_FOURCC, fourcc=b"BC5U"),
        "ati2.dds": dds(8, 8, bc5_payload, DDPF_FOURCC, fourcc=b"ATI2"),
        "volume.dds": dds(4, 4, b"".join(bytes([mip]) * ((4 >> mip) ** 3 * 4) for mip in range(3)),
                          DDPF_RGB | DDPF_ALPHAPIXELS, 32, bgra, mips=3, depth=4, caps2=0x200000),
        # DXGI_FORMAT_BC7_UNORM = 98, TEXTURE2D = 3, array size 1.
        "bc7.dds": dds(4, 4, bc7_solid_red(), DDPF_FOURCC, fourcc=b"DX10", dx10=(98, 3, 0, 1, 0)),
        "dxt3.dds": dds(4, 4, bytes(16), DDPF_FOURCC, fourcc=b"DXT3"),
        # DXGI_FORMAT_B8G8R8A8_UNORM = 87.
        "dx10_bgra.dds": dds(2, 2, pixels(4, 4), DDPF_FOURCC, fourcc=b"DX10", dx10=(87, 3, 0, 1, 0)),
        # DXGI_FORMAT_BC1_UNORM = 71, RESOURCE_MISC_TEXTURECUBE = 4, caps2 = 0.
        "dx10_cube.dds": dds(4, 4, bytes([0, 0xf8, 0, 0, 0, 0, 0, 0]) * 6, DDPF_FOURCC,
                             fourcc=b"DX10", dx10=(71, 3, 4, 1, 0)),
        "unknown_fourcc.dds": dds(4, 4, bytes(16), DDPF_FOURCC, fourcc=b"ZZZZ"),
        "unknown_dxgi.dds": dds(4, 4, bytes(16), DDPF_FOURCC, fourcc=b"DX10", dx10=(9999, 3, 0, 1, 0)),
    }


def main():
    commands = subprocess.check_output(
        ["make", "-f", "Soma.make", "-Bn", "verbose=1", "config=release"],
        cwd=BUILD, text=True).splitlines()
    compile_args = shlex.split(next(line for line in commands if line.startswith("g++ ")
                                    and line.endswith('/Main.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        obj, exe = tmp / "dds.o", tmp / "dds"
        subprocess.run([*compile_args[:compile_args.index("-o")], "-g0", "-o", obj,
                        "-c", HERE / "dds_loader.cpp"], cwd=BUILD, check=True)
        subprocess.run([*link[:2], exe, obj, *(arg for arg in link[3:] if not arg.endswith(".o"))],
                       cwd=BUILD, check=True)
        (tmp / "half.dds").write_bytes(fixture())
        (tmp / "short.dds").write_bytes(fixture()[:-1])
        (tmp / "partial.dds").write_bytes(fixture(faces=0x7e00))
        (tmp / "rect.dds").write_bytes(fixture(height=2))
        (tmp / "mips.dds").write_bytes(fixture(mips=4))
        # Six pure-red DXT1 blocks (color0 = 0xf800, all indices 0).
        red = bytes([0, 0xf8, 0, 0, 0, 0, 0, 0]) * 6
        (tmp / "bc.dds").write_bytes(fixture(fourcc=int.from_bytes(b"DXT1", "little"), mips=1)[:128] + red)
        for name, data in extra_fixtures().items():
            (tmp / name).write_bytes(data)
        subprocess.run([exe], cwd=tmp, check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs")))


if __name__ == "__main__":
    main()
