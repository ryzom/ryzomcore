#!/usr/bin/env python3
"""Parsed comparison of two XML files written by the exporters (.pacs_prim, .ligozone).

The two documents are parsed and their trees compared: tag names, attribute names and the order of the children
exactly; attribute values and texts as numbers where both sides read as numbers (equal within a relative or
absolute tolerance, the files print about 6 significant digits), else as text. A byte comparison of such a file
says nothing about its content where the writer's number formatting or whitespace changed.

    compare_files(path_a, path_b, tol=1e-5) -> (verdict, worst, notes)
        verdict: 'exact'     the parsed trees are equal value for value
                 'tolerance' equal with numbers within tol (worst = the largest difference)
                 'differ'    a structural or value difference (notes name the first ones)
                 'error'     a file does not parse (notes say why)
"""

import xml.etree.ElementTree as ET


def _number(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return None


class _State(object):
    def __init__(self, tol):
        self.tol = tol
        self.worst = 0.0
        self.notes = []

    def same(self, a, b):
        if a == b:
            return True
        x, y = _number(a), _number(b)
        if x is None or y is None:
            return False
        d = abs(x - y)
        if d > self.worst:
            self.worst = d
        return d <= max(self.tol, self.tol * abs(y))


def _walk(a, b, path, st):
    if a.tag != b.tag:
        st.notes.append('%s: element %s vs %s' % (path, a.tag, b.tag))
        return
    if set(a.attrib) != set(b.attrib):
        st.notes.append('%s: attributes %s vs %s' % (path, sorted(a.attrib), sorted(b.attrib)))
    for k in sorted(a.attrib):
        if k in b.attrib and not st.same(a.attrib[k], b.attrib[k]):
            st.notes.append('%s@%s: %s vs %s' % (path, k, a.attrib[k], b.attrib[k]))
    ta, tb = (a.text or '').strip(), (b.text or '').strip()
    if not st.same(ta, tb):
        st.notes.append('%s: text %s vs %s' % (path, ta[:40], tb[:40]))
    ca, cb = list(a), list(b)
    if len(ca) != len(cb):
        st.notes.append('%s: %d vs %d children' % (path, len(ca), len(cb)))
    for i, (x, y) in enumerate(zip(ca, cb)):
        _walk(x, y, '%s/%s[%d]' % (path, x.tag, i), st)


def compare_files(path_a, path_b, tol=1e-5):
    try:
        ra = ET.parse(path_a).getroot()
        rb = ET.parse(path_b).getroot()
    except (ET.ParseError, OSError) as e:
        return 'error', 0.0, [str(e)]
    st = _State(tol)
    _walk(ra, rb, '', st)
    if st.notes:
        return 'differ', st.worst, st.notes
    return ('tolerance' if st.worst > 0.0 else 'exact'), st.worst, []
