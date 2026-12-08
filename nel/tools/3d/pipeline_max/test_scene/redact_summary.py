"""Blank the user name and the computer name in the document summary stream of a .max file.

The modelling program writes, at each save, a stream '\\x05DocumentSummaryInformation' into the compound file. Its
first property set holds, as property 13 (the titles of the document parts, a vector of strings), the strings
"User Name=<name>" and "Computer Name=<name>" under the heading "Render Data". This script copies the input file to
the output file with those two values blanked: each character of the two values is set to zero, so that the strings
read "User Name=" and "Computer Name=". The labels, every stored length and every other byte of the file stay as
they are, so no stream or sector moves.

    python redact_summary.py <input.max> <output.max>     write the redacted copy, then check it
    python redact_summary.py --show <file.max>            say where the two values are and how long they are

The values themselves are never printed. The script refuses, with the reason, and writes nothing when:
- the input is not a compound file, or the stream, the property set, the code page or property 13 is not where and
  of the kind it expects;
- a label is missing, or there is more than one string with it;
- the output path is the input path or already exists.

A value that is already blank is said so and left as it is.

After writing, the script reads the output again and checks that:
- the two values are blank;
- every stream of the file other than the document summary stream is byte for byte the input's;
- within that stream, the only bytes that differ are those of the two values;
- the file differs from the input in no other byte.

It exits 0 when all of that holds, 1 on a refusal, 2 when a check after writing fails (the output is then deleted).

Run it with the externals' Python (C:/2026q4_external_v143_x64/python315/python.exe -I). It needs nothing beyond
the standard library.
"""

import os
import struct
import sys

SIGNATURE = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"
ENDOFCHAIN = 0xFFFFFFFE
FREESECT = 0xFFFFFFFF
STREAM_NAME = "\x05DocumentSummaryInformation"
# FMTID_DocSummaryInformation, D5CDD502-2E9C-101B-9397-08002B2CF9AE, as stored
FMTID_DOCSUMMARY = bytes.fromhex("02d5cdd59c2e1b10939708002b2cf9ae")
PID_CODEPAGE = 1
PID_DOCPARTS = 13
VT_I2 = 0x0002
VT_VECTOR_LPSTR = 0x101E
LABELS = ("User Name=", "Computer Name=")


class Refusal(Exception):
    pass


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


class CompoundFile:
    """The parts of a compound file (MS-CFB) needed to read a stream and to know where each of its bytes lies."""

    def __init__(self, data):
        if data[:8] != SIGNATURE:
            raise Refusal("not a compound file (no compound file signature)")
        self.data = data
        self.sector_size = 1 << u16(data, 0x1E)
        self.mini_size = 1 << u16(data, 0x20)
        self.mini_cutoff = u32(data, 0x38)
        # the FAT: the sectors the DIFAT names (109 in the header, then the DIFAT chain)
        fat_sectors = [u32(data, 0x4C + 4 * i) for i in range(109)]
        difat = u32(data, 0x44)
        per = self.sector_size // 4 - 1
        guard = 0
        while difat not in (ENDOFCHAIN, FREESECT):
            off = self.offset(difat)
            fat_sectors += [u32(data, off + 4 * i) for i in range(per)]
            difat = u32(data, off + 4 * per)
            guard += 1
            if guard > 100000:
                raise Refusal("the DIFAT chain does not end")
        fat_sectors = [s for s in fat_sectors if s not in (ENDOFCHAIN, FREESECT)][: u32(data, 0x2C)]
        self.fat = []
        for s in fat_sectors:
            off = self.offset(s)
            self.fat += list(struct.unpack_from("<%dI" % (self.sector_size // 4), data, off))
        # the directory
        dir_bytes = b"".join(data[self.offset(s): self.offset(s) + self.sector_size] for s in self.chain(u32(data, 0x30)))
        self.entries = []
        for i in range(len(dir_bytes) // 128):
            e = dir_bytes[128 * i: 128 * (i + 1)]
            nlen = u16(e, 0x40)
            name = e[: max(nlen - 2, 0)].decode("utf-16-le", "replace")
            self.entries.append({"name": name, "type": e[0x42], "start": u32(e, 0x74), "size": u32(e, 0x78)})
        root = self.entries[0]
        if root["type"] != 5:
            raise Refusal("the first directory entry is not the root entry")
        # the mini stream and the mini FAT
        self.mini_stream_sectors = self.chain(root["start"]) if root["size"] else []
        mf = []
        mfs = u32(data, 0x3C)
        if mfs not in (ENDOFCHAIN, FREESECT):
            for s in self.chain(mfs):
                off = self.offset(s)
                mf += list(struct.unpack_from("<%dI" % (self.sector_size // 4), data, off))
        self.minifat = mf

    def offset(self, sector):
        return (sector + 1) * self.sector_size

    def chain(self, start, table=None):
        table = self.fat if table is None else table
        out = []
        s = start
        while s not in (ENDOFCHAIN, FREESECT):
            if s >= len(table) or len(out) > len(table):
                raise Refusal("a sector chain leaves its table or does not end")
            out.append(s)
            s = table[s]
        return out

    def stream_offsets(self, entry):
        """The file offset of every byte of a stream, in order."""
        size = entry["size"]
        offs = []
        if size < self.mini_cutoff:
            for m in self.chain(entry["start"], self.minifat):
                for k in range(self.mini_size):
                    pos = m * self.mini_size + k  # position in the mini stream
                    sec = self.mini_stream_sectors[pos // self.sector_size]
                    offs.append(self.offset(sec) + pos % self.sector_size)
        else:
            for s in self.chain(entry["start"]):
                base = self.offset(s)
                offs.extend(range(base, base + self.sector_size))
        if len(offs) < size:
            raise Refusal("the stream '%s' is shorter than its stored size" % entry["name"].encode("unicode_escape").decode())
        return offs[:size]

    def streams(self):
        return [e for e in self.entries if e["type"] == 2]

    def find(self, name):
        found = [e for e in self.streams() if e["name"] == name]
        if len(found) != 1:
            raise Refusal("%d streams named '%s' (one expected)" % (len(found), name.encode("unicode_escape").decode()))
        return found[0]

    def read(self, entry):
        offs = self.stream_offsets(entry)
        return bytes(self.data[o] for o in offs), offs


def locate_values(stream):
    """The two values in the stream: for each label, (label, start, length in bytes, characters, already blank)."""
    if len(stream) < 48 or u16(stream, 0) != 0xFFFE:
        raise Refusal("the document summary stream is not a property set (byte order mark)")
    if u32(stream, 24) < 1:
        raise Refusal("the document summary stream holds no property set")
    if stream[28:44] != FMTID_DOCSUMMARY:
        raise Refusal("the first property set of the stream is not the document summary set")
    sec = u32(stream, 44)
    count = u32(stream, sec + 4)
    props = {}
    for i in range(count):
        pid = u32(stream, sec + 8 + 8 * i)
        props[pid] = sec + u32(stream, sec + 12 + 8 * i)
    if PID_CODEPAGE not in props or u16(stream, props[PID_CODEPAGE]) != VT_I2:
        raise Refusal("the property set has no code page property")
    codepage = struct.unpack_from("<H", stream, props[PID_CODEPAGE] + 4)[0]
    if codepage == 1200:
        enc, unit = "utf-16-le", 2
    elif codepage == 1252:
        enc, unit = "cp1252", 1
    else:
        raise Refusal("code page %d: only 1200 (UTF-16) and 1252 are read" % codepage)
    if PID_DOCPARTS not in props:
        raise Refusal("the property set has no property 13 (the titles of the document parts)")
    o = props[PID_DOCPARTS]
    if u16(stream, o) != VT_VECTOR_LPSTR:
        raise Refusal("property 13 is of type 0x%04x, not a vector of strings (0x101e)" % u16(stream, o))
    n = u32(stream, o + 4)
    o += 8
    strings = []
    for i in range(n):
        size = u32(stream, o)
        start = o + 4
        if start + size > len(stream):
            raise Refusal("string %d of property 13 runs past the end of the stream" % i)
        strings.append((start, size))
        o = start + size
        o += (-o) % 4  # padded to four bytes
    found = []
    for label in LABELS:
        lab = label.encode(enc)
        hits = [(s, z) for (s, z) in strings if stream[s: s + len(lab)] == lab]
        if len(hits) != 1:
            raise Refusal("%d strings of property 13 begin with '%s' (one expected)" % (len(hits), label))
        s, z = hits[0]
        vstart = s + len(lab)
        # the value runs to the first zero character
        v = vstart
        while v + unit <= s + z and stream[v: v + unit] != b"\0" * unit:
            v += unit
        if v + unit > s + z:
            raise Refusal("the string '%s...' has no terminating zero" % label)
        length = v - vstart
        found.append((label, vstart, length, length // unit, length == 0))
    return codepage, found


def show(path):
    data = open(path, "rb").read()
    cf = CompoundFile(data)
    stream, offs = cf.read(cf.find(STREAM_NAME))
    codepage, found = locate_values(stream)
    print("%s: code page %d" % (path, codepage))
    for label, vstart, length, chars, blank in found:
        where = "file offsets %d..%d" % (offs[vstart], offs[vstart + length - 1]) if length else "-"
        print("  %-15s %s (%d characters, %s)" % (label, "blank" if blank else "set", chars, where))


def redact(src, dst):
    if os.path.abspath(src).lower() == os.path.abspath(dst).lower():
        raise Refusal("the output path is the input path: the input is never changed")
    if os.path.exists(dst):
        raise Refusal("the output file %s already exists" % dst)
    data = bytearray(open(src, "rb").read())
    original = bytes(data)
    cf = CompoundFile(original)
    entry = cf.find(STREAM_NAME)
    stream, offs = cf.read(entry)
    codepage, found = locate_values(stream)
    changed = []
    print("%s -> %s: code page %d" % (src, dst, codepage))
    for label, vstart, length, chars, blank in found:
        if blank:
            print("  %-15s already blank, left as it is" % label)
            continue
        for k in range(vstart, vstart + length):
            data[offs[k]] = 0
            changed.append(offs[k])
        print("  %-15s %d characters blanked (file offsets %d..%d)" % (label, chars, offs[vstart], offs[vstart + length - 1]))
    with open(dst, "wb") as f:
        f.write(data)
    # the check, on the file as written
    ok, ndiff = check(original, open(dst, "rb").read(), set(changed))
    if not ok:
        os.remove(dst)
        print("the check failed: %s deleted" % dst)
        return 2
    print("checked: the two values are blank, every other stream is the input's, and the file differs from the input "
          "in %d bytes, all of them in the two values (in UTF-16 the high byte of a plain letter is zero already)" % ndiff)
    return 0


def check(before, after, allowed):
    """(ok, number of bytes that differ)"""
    ok = True
    if len(before) != len(after):
        print("  CHECK the sizes differ: %d against %d" % (len(before), len(after)))
        return False, -1
    diff = [i for i in range(len(before)) if before[i] != after[i]]
    outside = [i for i in diff if i not in allowed]
    if outside:
        print("  CHECK %d bytes differ outside the two values, the first at %d" % (len(outside), outside[0]))
        ok = False
    cb, ca = CompoundFile(before), CompoundFile(after)
    names_b = [e["name"] for e in cb.streams()]
    names_a = [e["name"] for e in ca.streams()]
    if names_b != names_a:
        print("  CHECK the streams differ in name or order")
        return False, len(diff)
    for eb, ea in zip(cb.streams(), ca.streams()):
        sb, _ = cb.read(eb)
        sa, _ = ca.read(ea)
        if eb["name"] != STREAM_NAME and sb != sa:
            print("  CHECK the stream '%s' differs" % eb["name"].encode("unicode_escape").decode())
            ok = False
    _, found = locate_values(ca.read(ca.find(STREAM_NAME))[0])
    for label, vstart, length, chars, blank in found:
        if not blank:
            print("  CHECK '%s' is not blank in the output" % label)
            ok = False
    return ok, len(diff)


def main(argv):
    try:
        if len(argv) == 3 and argv[1] == "--show":
            show(argv[2])
            return 0
        if len(argv) == 3:
            return redact(argv[1], argv[2])
        print(__doc__)
        return 1
    except Refusal as r:
        print("REFUSED: %s; nothing written" % r)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
