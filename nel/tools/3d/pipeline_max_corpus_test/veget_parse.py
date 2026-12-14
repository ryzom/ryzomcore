#!/usr/bin/env python3
"""Reader and parsed comparison of .veget files (NL3D::CVegetableShape), for veget_corpus.py.

The layout read (nel/src/3d/vegetable_shape.cpp, nel/src/3d/vertex_buffer.cpp):
  uint8 version (0 or 1); the check NEL__VEGETABLE__; bool Lighted, DoubleSided, PreComputeLighting, AlphaBlend;
  sint32 BendCenterMode;
  CVertexBuffer: uint8 version (2); its header: uint8 version (1 to 4), uint16 value flags, uint8 type[16],
    uint32 vertex count, uint8 vertex color format (header version >= 2), then sint32 memory or usage and the
    buffer name (header version >= 3); its subset: uint8 version (0 to 2), for each vertex each value of the flags
    in the size of its type, uint8 uv routing[8] (subset version >= 2);
  uint32 count and uint32 triangle indices; bool BestSidedPreComputeLighting (version >= 1).

compare(a, b) compares two parsed files value by value: flags, value types, counts, the bools, the bend mode,
the indices, colours and other integer values exactly, float values within FLOAT_TOL (relative above 1). A float
that is not finite is equal to the same value only. The memory or usage and the name of the vertex buffer are no
content of the vegetable and are not compared; versions 3 and 4 of the vertex buffer header hold the same fields (4
writes the buffer usage where 3 writes the memory hint) and are no difference, other versions are. When the vertices
or the triangles are in another order, the vertices are matched by value (floats within the same tolerance) and the
triangles compared as triples of matched vertices.

    parse(path) -> dict          raises ValueError for a file that does not read to its end, holds a version this
                                 reader does not know, or has a triangle index outside its vertices
    compare(a, b) -> (verdict, worst, notes)
        verdict: 'exact'      every value equal
                 'float'      equal with floats within the tolerance (worst = largest float difference)
                 'reordered'  the same vertices and triangles in another order
                 'differ'     notes name what differs: a header field, or a vertex value ('Normal', ...) with the
                              count of vertices where it differs
"""

import math
import struct

# CVertexBuffer::TType (vertex_buffer.h) and CVertexBuffer::SizeType
TYPE_SIZE = [8, 4, 2, 16, 8, 4, 24, 12, 6, 32, 16, 8, 4]
TYPE_FLOATS = {0: ('d', 1), 1: ('f', 1), 3: ('d', 2), 4: ('f', 2), 6: ('d', 3), 7: ('f', 3), 9: ('d', 4), 10: ('f', 4)}
VALUE_NAMES = ['Position', 'Normal', 'TexCoord0', 'TexCoord1', 'TexCoord2', 'TexCoord3', 'TexCoord4', 'TexCoord5',
               'TexCoord6', 'TexCoord7', 'PrimaryColor', 'SecondaryColor', 'Weight', 'PaletteSkin', 'Fog', 'Tangent']
# two builds of the same mesh write floats that differ by their rounding, 1 to 2 ulp (some 1e-7 below 1)
FLOAT_TOL = 5e-7


class _Reader(object):
    def __init__(self, data):
        self.d = data
        self.o = 0

    def take(self, n):
        v = self.d[self.o:self.o + n]
        if len(v) != n:
            raise ValueError('file ends at byte %d, %d bytes wanted' % (self.o, n))
        self.o += n
        return v

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack('<H', self.take(2))[0]

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def i32(self):
        return struct.unpack('<i', self.take(4))[0]


def _version(what, v, lowest, highest):
    if v < lowest or v > highest:
        raise ValueError('%s version %d is not read here (versions %d to %d are)' % (what, v, lowest, highest))
    return v


def parse(path):
    with open(path, 'rb') as f:
        r = _Reader(f.read())
    s = {}
    s['version'] = _version('vegetable', r.u8(), 0, 1)
    if r.take(16) != b'NEL__VEGETABLE__':
        raise ValueError('not a vegetable shape (no NEL__VEGETABLE__ check)')
    s['lighted'] = r.u8()
    s['double_sided'] = r.u8()
    s['precompute_lighting'] = r.u8()
    s['alpha_blend'] = r.u8()
    s['bend_center_mode'] = r.i32()
    s['vb_version'] = _version('vertex buffer', r.u8(), 2, 2)
    header_version = _version('vertex buffer header', r.u8(), 1, 4)
    s['vb_header_version'] = header_version
    flags = r.u16()
    s['vb_flags'] = flags
    types = list(r.take(16))
    for i in range(16):
        if flags & (1 << i) and types[i] >= len(TYPE_SIZE):
            raise ValueError('value %d has the unknown type %d' % (i, types[i]))
    s['vb_types'] = tuple(types[i] if flags & (1 << i) else None for i in range(16))
    count = r.u32()
    s['vb_count'] = count
    if header_version >= 2:
        s['vb_color_format'] = r.u8()
    if header_version >= 3:
        s['meta_memory_or_usage'] = r.i32()
        s['meta_name'] = r.take(r.u32())
    subset_version = _version('vertex buffer subset', r.u8(), 0, 2)
    s['vb_subset_version'] = subset_version
    offsets, stride = {}, 0
    for i in range(16):
        if flags & (1 << i):
            offsets[i] = stride
            stride += TYPE_SIZE[types[i]]
    # the vertices in one piece, so that a count beyond the file fails at once
    block = r.take(count * stride)
    s['vb_values'] = dict((i, [block[k * stride + offsets[i]:k * stride + offsets[i] + TYPE_SIZE[types[i]]]
                               for k in range(count)]) for i in offsets)
    if subset_version >= 2:
        s['vb_uv_routing'] = tuple(r.take(8))
    n = r.u32()
    s['indices'] = struct.unpack('<%dI' % n, r.take(4 * n)) if n else ()
    if n % 3:
        raise ValueError('%d indices are no triangles' % n)
    if s['indices'] and max(s['indices']) >= count:
        raise ValueError('triangle index %d is beyond the %d vertices' % (max(s['indices']), count))
    if s['version'] >= 1:
        s['best_sided_precompute_lighting'] = r.u8()
    if r.o != len(r.d):
        raise ValueError('%d bytes after the end of the vegetable' % (len(r.d) - r.o))
    return s


def _floats(s, i, k):
    fmt, c = TYPE_FLOATS[s['vb_types'][i]]
    return struct.unpack('<%d%s' % (c, fmt), s['vb_values'][i][k])


def _float_close(p, q):
    """(difference, whether p and q are equal within FLOAT_TOL, relative above 1). A float that is not finite is
    equal to the same float only (the difference then 0), otherwise infinitely different."""
    if math.isfinite(p) and math.isfinite(q):
        d = abs(p - q)
        return d, d <= FLOAT_TOL * max(1.0, abs(q))
    if struct.pack('<d', p) == struct.pack('<d', q):
        return 0.0, True
    return math.inf, False


def _vertex_close(a, i_a, b, i_b):
    """(worst float difference, whether the vertex i_a of a and the vertex i_b of b are equal in every value)."""
    worst = 0.0
    for i in sorted(a['vb_values']):
        if a['vb_types'][i] in TYPE_FLOATS:
            for p, q in zip(_floats(a, i, i_a), _floats(b, i, i_b)):
                d, ok = _float_close(p, q)
                if not ok:
                    return math.inf, False
                worst = max(worst, d)
        elif a['vb_values'][i][i_a] != b['vb_values'][i][i_b]:
            return math.inf, False
    return worst, True


def _normal_triangles(ids, indices):
    out = []
    for k in range(0, len(indices), 3):
        vs = [ids[j] for j in indices[k:k + 3]]
        out.append(min(tuple(vs[j:] + vs[:j]) for j in range(3)))
    return sorted(out)


def _reordered(a, b):
    """(worst, True) when a and b hold the same vertices and triangles in another order, else (None, False). The
    vertices of b stand for themselves, or for the first earlier vertex of b they equal; each vertex of a is the
    first of those it equals; the multisets of vertices and the triangles, as triples of those, must agree."""
    count = a['vb_count']
    worst = 0.0
    leader_of_b = []
    leaders = []
    for j in range(count):
        for lj in leaders:
            if _vertex_close(b, j, b, lj)[1]:
                leader_of_b.append(lj)
                break
        else:
            leaders.append(j)
            leader_of_b.append(j)
    leader_of_a = []
    for i in range(count):
        for lj in leaders:
            d, ok = _vertex_close(a, i, b, lj)
            if ok:
                worst = max(worst, d)
                leader_of_a.append(lj)
                break
        else:
            return None, False
    if sorted(leader_of_a) != sorted(leader_of_b):
        return None, False
    if _normal_triangles(leader_of_a, a['indices']) != _normal_triangles(leader_of_b, b['indices']):
        return None, False
    return worst, True


def compare(a, b):
    notes = []
    for k in sorted(set(a) | set(b)):
        if k.startswith('meta_') or k == 'vb_values' or k == 'indices':
            continue
        if k == 'vb_header_version' and a.get(k) in (3, 4) and b.get(k) in (3, 4):
            continue  # the same fields: the memory hint of 3 is the buffer usage of 4, no content
        if a.get(k) != b.get(k):
            notes.append('%s %r vs %r' % (k, a.get(k), b.get(k)))
    if notes:
        return 'differ', 0.0, notes
    worst = 0.0
    value_notes = []
    for i in sorted(a['vb_values']):
        if a['vb_types'][i] in TYPE_FLOATS:
            bad = 0
            for k in range(a['vb_count']):
                over = False
                for p, q in zip(_floats(a, i, k), _floats(b, i, k)):
                    d, ok = _float_close(p, q)
                    worst = max(worst, d)
                    if not ok:
                        over = True
                bad += 1 if over else 0
            if bad:
                value_notes.append('%s on %d of %d vertices' % (VALUE_NAMES[i], bad, a['vb_count']))
        elif a['vb_values'][i] != b['vb_values'][i]:
            bad = sum(1 for x, y in zip(a['vb_values'][i], b['vb_values'][i]) if x != y)
            value_notes.append('%s on %d of %d vertices' % (VALUE_NAMES[i], bad, a['vb_count']))
    if a['indices'] != b['indices']:
        value_notes.append('indices')
    if not value_notes:
        exact = all(a['vb_values'][i] == b['vb_values'][i] for i in a['vb_values'])
        return ('exact' if exact else 'float'), worst, []
    reordered_worst, ok = _reordered(a, b)
    if ok:
        return 'reordered', reordered_worst, ['the same vertices and triangles in another order']
    return 'differ', worst, value_notes


def compare_files(path_a, path_b):
    """compare() of two files; a file that is not read (parse() raises ValueError for it) is a difference of the pair."""
    parsed = []
    for what, path in (('ours', path_a), ('reference', path_b)):
        try:
            parsed.append(parse(path))
        except ValueError as e:
            return 'differ', 0.0, ['unreadable (%s): %s' % (what, e)]
    return compare(parsed[0], parsed[1])
