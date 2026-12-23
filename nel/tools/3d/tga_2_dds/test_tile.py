#!/usr/bin/env python3
"""The landscape tile mode of the converter: repeated lines, and equal pixels after compression.

Tiles are authored at 127 pixels a side (254 for a 256). The converter adds the lines the landscape
lays on each other, and compresses the blocks on them so they come out equal: within a picture,
between the variations of a tile, and between a 128 and the 256 of its set.
"""
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def tga(path, size, pixels):
    """pixels: rows of (r, g, b) from the top."""
    header = bytearray(18)
    header[2] = 2
    struct.pack_into('<HHBB', header, 12, size, size, 24, 0x20)
    path.write_bytes(header + b''.join(bytes((b, g, r)) for row in pixels for r, g, b in row))


def decode(path):
    """The first level of a DXT5 file as rows of (r, g, b, a)."""
    data = path.read_bytes()
    assert data[:4] == b'DDS '
    header = struct.unpack_from('<31I', data, 4)
    height, width = header[2], header[3]
    assert data[84:88] == b'DXT5'
    rows = [[None] * width for _ in range(height)]
    at = 128
    for by in range(height // 4):
        for bx in range(width // 4):
            a0, a1 = data[at], data[at + 1]
            abits = int.from_bytes(data[at + 2:at + 8], 'little')
            if a0 > a1:
                alphas = [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
            else:
                alphas = [a0, a1] + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]
            c0, c1, bits = struct.unpack_from('<HHI', data, at + 8)
            ends = []
            for c in (c0, c1):
                r, g, b = c >> 11, (c >> 5) & 63, c & 31
                ends.append(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
            colors = ends + [tuple((2 * p + q) // 3 for p, q in zip(*ends)), tuple((p + 2 * q) // 3 for p, q in zip(*ends))]
            for i in range(16):
                rows[by * 4 + i // 4][bx * 4 + i % 4] = colors[(bits >> (2 * i)) & 3] + (alphas[(abits >> (3 * i)) & 7],)
            at += 16
    return rows


def column(rows, x):
    return [row[x] for row in rows]


def picture(rng, size, top, left):
    """A picture with noise inside and the given first line and first column."""
    def near(base):
        return tuple(min(255, max(0, v + rng.randint(-40, 40))) for v in base)
    rows = [[near((110, 140, 70)) for _ in range(size)] for _ in range(size)]
    for i in range(size):
        rows[0][i] = top[i % len(top)]
        rows[i][0] = left[i % len(left)]
    return rows


def main(tool):
    rng = random.Random(20261223)
    # the line and the column on which the tiles of the set meet, with one pixel at their corner
    top = [tuple(rng.randint(60, 200) for _ in range(3)) for _ in range(127)]
    left = [top[0]] + [tuple(rng.randint(60, 200) for _ in range(3)) for _ in range(126)]

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        def convert(name, size, rows, kind, *extra):
            source, dest = root / (name + '.tga'), root / (name + '.dds')
            tga(source, size, rows)
            subprocess.run([tool, str(source), '-o', str(dest), '-a', '5', '-m', '--tile', kind, *extra], check=True)
            return decode(dest)

        # two variations of a 128 tile
        a = convert('a', 127, picture(rng, 127, top, left), '128')
        b = convert('b', 127, picture(rng, 127, top, left), '128')
        for t in (a, b):
            assert len(t) == 128 and len(t[0]) == 128
            # the last line lies on the first line of the next tile
            assert t[127] == t[0]
            assert column(t, 127) == column(t, 0)
        # the variations meet each other on the same pixels
        assert a[0] == b[0]
        assert column(a, 0) == column(b, 0)
        # and the compression kept the line recognisable
        error = sum(abs(p - q) for got, want in zip(a[0], top) for p, q in zip(got[:3], want)) / (127 * 3)
        assert error < 30, error

        # the 256 of the set: its outer lines are those of the 128 twice
        c = convert('c', 254, picture(rng, 254, top, left), '256')
        assert len(c) == 256 and len(c[0]) == 256
        assert c[255] == c[0]
        assert column(c, 255) == column(c, 0)
        # its two middle lines are equal: it is mapped as four 128 pictures
        assert c[128] == c[127]
        assert column(c, 128) == column(c, 127)
        # it meets the 128 tiles on the same pixels
        assert c[0][:128] == a[0] and c[0][128:] == a[0]
        assert column(c, 0)[:128] == column(a, 0) and column(c, 0)[128:] == column(a, 0)

        # a picture that comes with its repeated lines, which differ: they are set to their mean
        d = convert('d', 128, [[(x, y, 90) for x in range(128)] for y in range(128)], '128')
        assert d[127] == d[0]
        assert column(d, 127) == column(d, 0)

        # a size that is no tile is told, and converted as any picture
        source, dest = root / 'e.tga', root / 'e.dds'
        tga(source, 100, [[(90, 90, 90)] * 100 for _ in range(100)])
        result = subprocess.run([tool, str(source), '-o', str(dest), '-a', '5', '--tile', '128', '--strict'], capture_output=True, text=True)
        assert result.returncode == 1
        assert 'ASSET ERROR' in result.stderr and '127x127' in result.stderr
        assert dest.exists()


if __name__ == '__main__':
    main(sys.argv[1])
