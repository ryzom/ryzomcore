#!/usr/bin/env python3
"""Exercise the converter's actual DDS output, precision, mipmaps and cache."""
import collections
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile


def tga(path, width, height, rgb):
    header = bytearray(18)
    header[2] = 2
    struct.pack_into('<HHBB', header, 12, width, height, 24, 0x20)
    path.write_bytes(header + bytes(reversed(rgb)) * (width * height))


def run(tool, source, dest, algo='rgb565', *extra):
    subprocess.run([tool, str(source), '-o', str(dest), '-a', algo, *extra], check=True)


def dds(path):
    data = path.read_bytes()
    assert data[:4] == b'DDS '
    h = struct.unpack_from('<31I', data, 4)
    assert h[0] == 124 and h[18] == 32
    assert h[19:26] == (0x40, 0, 16, 0xf800, 0x7e0, 0x1f, 0)
    return h, struct.unpack_from('<' + 'H' * ((len(data) - 128) // 2), data, 128)


def main(tool):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source, dest = root / 'light.tga', root / 'light.dds'
        tga(source, 4, 4, (0, 126, 255))
        run(tool, source, dest)
        h, pixels = dds(dest)
        assert h[2:5] == (4, 4, 8) and len(pixels) == 16
        assert {v >> 11 for v in pixels} == {0}
        assert {v & 31 for v in pixels} == {31}
        # Halfway between adjacent six-bit green levels. Five-bit green
        # or a mistakenly unchanged 0..7 threshold cannot pass this.
        assert collections.Counter((v >> 5) & 63 for v in pixels) == {31: 8, 32: 8}
        # Same-timestamp legacy output must be replaced when format changes.
        run(tool, source, dest, 'tga16')
        assert dest.read_bytes()[16] == 16 and dest.read_bytes()[:4] != b'DDS '
        stamp = source.stat().st_mtime
        os.utime(dest, (stamp, stamp))
        run(tool, source, dest)
        dds(dest)
        # A matching output is left alone.
        before = dest.stat().st_mtime_ns
        run(tool, source, dest)
        assert dest.stat().st_mtime_ns == before
        # Existing output must not make a multi-input invocation stop early.
        second = root / 'second.tga'
        tga(second, 4, 4, (255, 255, 255))
        subprocess.run([tool, str(source), str(second), '-o', str(root), '-a', 'rgb565'], check=True)
        assert set(dds(root / 'second.dds')[1]) == {0xffff}
        # Every mip is dithered after filtering; rectangular chain reaches 1x1.
        mips = root / 'mips.dds'
        tga(second, 8, 4, (255, 255, 255))
        run(tool, second, mips, 'rgb565', '-m')
        h, pixels = dds(mips)
        assert h[6] == 4 and h[1] & 0x20000
        assert len(pixels) == 32 + 8 + 2 + 1 and set(pixels) == {0xffff}
        # Exercise the production loader through another converter invocation.
        loaded = root / 'loaded.tga'
        run(tool, mips, loaded, 'tga8')
        assert loaded.read_bytes()[16] == 8
        # Existing DXT formats still load through the shared DDS header path.
        for algo in ('1', '3', '5'):
            compressed = root / ('dxt' + algo + '.dds')
            run(tool, source, compressed, algo)
            assert compressed.read_bytes()[84:88] == ('DXT' + algo).encode()
            run(tool, compressed, root / ('dxt' + algo + '.tga'), 'tga8')
    print('RGB565 converter integration passed')


if __name__ == '__main__':
    main(sys.argv[1])
