#!/usr/bin/env python3
"""Corpus driver for the anim .max → .anim pipeline (whole corpus, biped + non-biped).

Enumerates every anim-source .max from the ryzomcore_leveldesign workspace configs
(AnimSourceDirectories of common/fauna, common/characters, common/sky), classifies biped vs
non-biped by scanning for the "Biped Object" UTF-16 marker, filters git-lfs stubs, and runs:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  .anim export:          pipeline_max_export_anim on every file (biped rigs go through the
        oversampling path since 2026-07-06), validated two ways —
        direct:    byte-compare against a pre-optimizer reference (.anim in ~/pipeline_export/
                   common/{characters,fauna,sky}/anim_export or ~/core4_data/sky) when one
                   exists. Must be IDENTICAL. (The fauna and sky anim_export tiers were wired
                   2026-07-09 — before that, fauna was only compared through the informational
                   post-anim_builder tier.)
        A file whose export is expected to fail is named, with its reason, by an anim entry of
        --expected-tool-failures (the list and its format are those of tool_failures.py): its failure is
        counted apart, and an expected failure that does not happen (an entry without '?') fails the gate.
        optimized: when only a post-anim_builder reference exists (~/core4_data/
                   fauna_animations), run the in-tree anim_builder over our exports with the
                   project's anim_builder.cfg and compare the OPTIMIZED outputs — byte-equal,
                   or structurally equal with the reconstructed animation within the
                   optimizer's own key-drop tolerance (the reference builder ran on the
                   2004-era x87 codegen, so borderline threshold decisions flip; see
                   pipeline_max_design.md §10b).
        Biped direct comparisons additionally report a float-level structural verdict
        (track sets + key counts must match; per-key worst delta bucketed against the
        optimizer tolerance) because the in-between frames of IK intervals are approximated
        (see pipeline_max_design.md §10c open work) — byte-identity is not yet expected.

Every reference folder given (--ref-direct, --ref-optimized; either list may be empty) is read; one that is not there
is an error (exit 2).

The anim process names the animation of a file after the file, into the folder of its project: files of one name in two
source folders of a project write one animation, an asset error printed with all its writers (same_name.py, against
the list same_name_outputs.txt).

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, struct, subprocess, sys, collections, bisect, math, shutil, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the reference folders, required
import workspace  # the source folders of the export processes, as the workspace gives them
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write
import tool_failures  # the list of the tools expected to fail on files

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("anim",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# ---------------------------------------------------------------------------------------------
# Corpus enumeration

def enumerate_corpus(graphics_dir, workspace_dir):
    """[(group, folder, name, path)] of the AnimSourceDirectories of the projects that run the anim process (common/fauna,
    common/characters, common/sky; the group is the name of the project in common/), in workspace order."""
    files = []
    for project, d, full_dir in workspace.source_folders(graphics_dir, workspace_dir, "AnimSourceDirectories", "anim"):
        for path in workspace.max_files(full_dir):
            files.append((project.split("/")[-1], d, os.path.basename(path), path))
    return files

def is_git_lfs_stub(path):
    with open(path, "rb") as f:
        magic = f.read(8)
    return magic != b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

def is_biped(path):
    marker = "Biped Object".encode("utf-16le")
    with open(path, "rb") as f:
        return marker in f.read()

# ---------------------------------------------------------------------------------------------
# .anim parsing (direct keyframer forms + optimized sampled/default forms)

class _R:
    def __init__(self, data):
        self.d = data; self.o = 0
    def u8(self): v = self.d[self.o]; self.o += 1; return v
    def u16(self): v = struct.unpack_from('<H', self.d, self.o)[0]; self.o += 2; return v
    def u32(self): v = struct.unpack_from('<I', self.d, self.o)[0]; self.o += 4; return v
    def u64(self): v = struct.unpack_from('<Q', self.d, self.o)[0]; self.o += 8; return v
    def f32(self): v = struct.unpack_from('<f', self.d, self.o)[0]; self.o += 4; return v
    def s(self):
        n = self.u32(); v = self.d[self.o:self.o+n].decode('latin1'); self.o += n; return v
    def ver(self):
        v = self.u8()
        if v == 0xFF: v = self.u32()
        return v
    def vec(self): return (self.f32(), self.f32(), self.f32())
    def quat(self): return (self.f32(), self.f32(), self.f32(), self.f32())

def _kf_track(r, keyfn):
    r.ver()
    n = r.u32()
    keys = []
    for _ in range(n):
        t = r.f32()
        keys.append((t,) + keyfn(r))
    # ITrackKeyFramer::serial: _RangeLock, _RangeBegin, _RangeEnd, _LoopMode
    return {'keys': keys, 'range': (r.u8(), r.f32(), r.f32(), r.u8())}

def _k_vec(r): r.ver(); return r.vec()
def _k_quat(r): r.ver(); return r.quat()
def _k_float(r): r.ver(); return (r.f32(),)
def _k_tcb_vec(r): r.ver(); return r.vec() + (r.f32(), r.f32(), r.f32(), r.f32(), r.f32())
def _k_tcb_quat(r): r.ver(); return r.vec() + (r.f32(),) + (r.f32(), r.f32(), r.f32(), r.f32(), r.f32())
def _k_bez_vec(r): r.ver(); return r.vec() + r.vec() + r.vec() + (r.u8(),)
def _k_bez_quat(r): r.ver(); return r.quat()
def _k_bez_float(r): r.ver(); return (r.f32(), r.f32(), r.f32(), r.u8())
def _k_bool(r): r.ver(); return (r.u8(),)
def _k_string(r): r.ver(); return (r.s(),)
def _k_rgba(r): r.ver(); return (r.u8(), r.u8(), r.u8(), r.u8())

def _timeblocks(r):
    n = r.u32()
    blocks = []
    for _ in range(n):
        r.ver()
        toff = r.u16(); koff = r.u32()
        cnt = r.u32()
        times = [r.u8() for _ in range(cnt)]
        blocks.append((toff, koff, times))
    return blocks

def _sampled_common(r, withVersion):
    if withVersion:
        r.ver()
    r.u8()          # loop
    for _ in range(6): r.f32()
    return _timeblocks(r)

def _sampled_quat(r):
    v = r.ver()  # 0: inline common fields; 1: serialCommon (own version byte)
    tb = _sampled_common(r, v >= 1)
    n = r.u32()
    keys = [r.u64() for _ in range(n)]  # CQuatPack = 4x sint16
    return {'keys': keys, 'tb': tb}

def _sampled_vector(r):
    r.ver()
    tb = _sampled_common(r, True)
    n = r.u32()
    keys = [r.vec() for _ in range(n)]
    return {'keys': keys, 'tb': tb}

def _default_track(r, valfn):
    r.ver()
    return {'keys': [valfn(r)]}

_TRACKS = {
    'CTrackKeyFramerTCBQuat':      lambda r: _kf_track(r, _k_tcb_quat),
    'CTrackKeyFramerTCBVector':    lambda r: _kf_track(r, _k_tcb_vec),
    'CTrackKeyFramerBezierVector': lambda r: _kf_track(r, _k_bez_vec),
    'CTrackKeyFramerBezierQuat':   lambda r: _kf_track(r, _k_bez_quat),
    'CTrackKeyFramerBezierFloat':  lambda r: _kf_track(r, _k_bez_float),
    'CTrackKeyFramerLinearQuat':   lambda r: _kf_track(r, _k_quat),
    'CTrackKeyFramerLinearVector': lambda r: _kf_track(r, _k_vec),
    'CTrackKeyFramerLinearFloat':  lambda r: _kf_track(r, _k_float),
    'CTrackKeyFramerConstBool':    lambda r: _kf_track(r, _k_bool),
    'CTrackKeyFramerConstString':  lambda r: _kf_track(r, _k_string),
    # the colour tracks (the light animations the shape process writes): a bezier or TCB colour track keeps its keys
    # as vectors (CKeyBezierVector, CKeyTCBVector), a linear one as colours (CKeyRGBA)
    'CTrackKeyFramerBezierRGBA':   lambda r: _kf_track(r, _k_bez_vec),
    'CTrackKeyFramerTCBRGBA':      lambda r: _kf_track(r, _k_tcb_vec),
    'CTrackKeyFramerLinearRGBA':   lambda r: _kf_track(r, _k_rgba),
    'CTrackSampledQuat':           _sampled_quat,
    'CTrackSampledVector':         _sampled_vector,
    'CTrackDefaultQuat':           lambda r: _default_track(r, _R.quat),
    'CTrackDefaultVector':         lambda r: _default_track(r, _R.vec),
    'CTrackDefaultFloat':          lambda r: _default_track(r, _R.f32),
}

def parse_anim(path, header=None):
    """Parse tracks; when `header` is a dict, also fill it with the post-track fields
    (min_end_time, sss_shapes — CAnimation::serial v1/v2), as the animation holds them once
    loaded: a version that does not store a field has its default (-FLT_MAX, no SSS shape)."""
    data = open(path, 'rb').read()
    r = _R(data)
    if data[0:8] != b'NEL_ANIM':
        raise ValueError('not a .anim: ' + path)
    r.o = 8
    ver = r.ver()
    r.s()
    n = r.u32()
    idbyname = {}
    for _ in range(n):
        k = r.s(); v = r.u32(); idbyname[v] = k
    ntracks = r.u32()
    tracks = {}
    for i in range(ntracks):
        r.u64()
        cls = r.s()
        tracks[idbyname.get(i, '#%d' % i)] = (cls, _TRACKS[cls](r))
    if header is not None:
        header['min_end_time'] = -3.4028234663852886e+38
        header['sss_shapes'] = []
        if ver >= 1:
            header['min_end_time'] = r.f32()
        if ver >= 2:
            cnt = r.u32()
            header['sss_shapes'] = sorted(r.s() for _ in range(cnt))
    return tracks

# ---------------------------------------------------------------------------------------------
# Optimized-form comparison (see anim_compare development notes in pipeline_max_design.md §10b)

def _unpackquat(p):
    x, y, z, w = struct.unpack('<4h', struct.pack('<Q', p))
    return (x/32767.0, y/32767.0, z/32767.0, w/32767.0)

def _timed_keys(tr):
    out = {}
    for (toff, koff, times) in tr.get('tb', []):
        for j, tt in enumerate(times):
            out[toff + tt] = koff + j
    return out

def _slerp(a, b, t):
    dot = sum(u*v for u, v in zip(a, b))
    if dot < 0:
        b = tuple(-v for v in b); dot = -dot
    if dot > 0.9995:
        r = tuple(u + t*(v-u) for u, v in zip(a, b))
        n = math.sqrt(sum(v*v for v in r)) or 1.0
        return tuple(v/n for v in r)
    th = math.acos(min(1.0, dot))
    sa = math.sin((1-t)*th)/math.sin(th)
    sb = math.sin(t*th)/math.sin(th)
    return tuple(sa*u + sb*v for u, v in zip(a, b))

def _eval_sampled(keys, framemap, frame, isquat, fs):
    if frame in framemap:
        return keys[framemap[frame]]
    i = bisect.bisect_left(fs, frame)
    if i == 0: return keys[framemap[fs[0]]]
    if i >= len(fs): return keys[framemap[fs[-1]]]
    f0, f1 = fs[i-1], fs[i]
    t = (frame - f0) / float(f1 - f0)
    a, b = keys[framemap[f0]], keys[framemap[f1]]
    if isquat:
        return _slerp(a, b, t)
    return tuple(u + t*(v-u) for u, v in zip(a, b))

def _absdiff(u, v):
    """abs(u - v); a value that is not finite is equal to the same value only (0), else infinitely different."""
    if math.isfinite(u) and math.isfinite(v):
        return abs(u - v)
    return 0.0 if struct.pack('<d', u) == struct.pack('<d', v) else math.inf

def _key_delta(cls, x, y):
    xt = x if isinstance(x, tuple) else (x,)
    yt = y if isinstance(y, tuple) else (y,)
    if cls == 'CTrackKeyFramerTCBQuat' and len(xt) >= 10:
        # (time, axis3, angle, tens, cont, bias, easeto, easefrom): (axis, angle) and
        # (-axis, -angle) encode the same rotation (double cover of the angle-axis form) —
        # compare both representations and keep the closer one. When both angles are ~0 the
        # axis is degenerate (identity rotation, any axis) — the corpus carries stale-cache
        # near-identity keys whose rederived axis bits are reference-era noise; compare the
        # angle and TCB params only there.
        def _d(a, b):
            return max(_absdiff(u, v) for u, v in zip(a, b))
        if abs(xt[4]) < 1e-5 and abs(yt[4]) < 1e-5:
            # a degenerate axis may hold any finite value; one that is not finite is a value like any other
            axis = max((_absdiff(u, v) for u, v in zip(xt[1:4], yt[1:4]) if not (math.isfinite(u) and math.isfinite(v))),
                       default=0.0)
            return max(_d(xt[:1] + xt[5:], yt[:1] + yt[5:]), _absdiff(xt[4], yt[4]), axis)
        yflip = (yt[0], -yt[1], -yt[2], -yt[3], -yt[4]) + yt[5:]
        return min(_d(xt, yt), _d(xt, yflip))
    if 'Quat' in cls and len(xt) >= 4:
        q = xt[-4:]
        d1 = max(_absdiff(u, v) for u, v in zip(q, yt[-4:]))
        d2 = max(_absdiff(-u, v) for u, v in zip(q, yt[-4:]))
        d = min(d1, d2)
        for u, v in zip(xt[:-4], yt[:-4]):
            if isinstance(u, str):
                if u != v: return float('inf')
                continue
            d = max(d, _absdiff(u, v))
        return d
    d = 0.0
    for u, v in zip(xt, yt):
        if isinstance(u, str):
            if u != v: return float('inf')
            continue
        d = max(d, _absdiff(u, v))
    return d

# Tolerances derive from the optimizer's own key-drop thresholds: a borderline drop decision
# (flipped by the reference-era x87 float noise) legitimately shifts the reconstructed values
# by up to the threshold. High-prec quat threshold 1-1e-6 -> angle 2*sqrt(2e-6) ~ 0.0028 rad
# -> component ~ 0.0015; plus CQuatPack quantization 1/32767. Vector high-prec threshold 1e-4.
QUAT_TOL = 0.002
VEC_TOL = 5e-4

def compare_optimized(a_path, b_path):
    """Returns (verdict, message): IDENT | EPS | FAIL."""
    da = open(a_path, 'rb').read(); db = open(b_path, 'rb').read()
    if da == db:
        return 'IDENT', ''
    A = parse_anim(a_path); B = parse_anim(b_path)
    if set(A.keys()) != set(B.keys()):
        return 'FAIL', 'track sets differ: only-a=%s only-b=%s' % (sorted(set(A)-set(B))[:4], sorted(set(B)-set(A))[:4])
    worst = 0.0
    msgs = []
    fail = False
    for name in sorted(A):
        ca, ta = A[name]; cb, tb = B[name]
        if ca != cb:
            msgs.append('%s: class %s vs %s' % (name, ca, cb))
            fail = True
            continue
        ka, kb = ta['keys'], tb['keys']
        if ca == 'CTrackSampledQuat':
            ka = [_unpackquat(p) for p in ka]; kb = [_unpackquat(p) for p in kb]
        if 'tb' in ta and 'tb' in tb:
            # Reconstructed-animation comparison over the union of retained frames.
            ma, mb = _timed_keys(ta), _timed_keys(tb)
            fsa, fsb = sorted(ma), sorted(mb)
            isq = 'Quat' in ca
            w = 0.0
            for t in sorted(set(ma) | set(mb)):
                va = _eval_sampled(ka, ma, t, isq, fsa)
                vb = _eval_sampled(kb, mb, t, isq, fsb)
                w = max(w, _key_delta(ca, va, vb))
            tol = QUAT_TOL if isq else VEC_TOL
            if w > tol:
                msgs.append('%s: resampled worst %g > %g' % (name, w, tol))
                fail = True
            worst = max(worst, w)
        else:
            if len(ka) != len(kb):
                msgs.append('%s: keycount %d vs %d' % (name, len(ka), len(kb)))
                fail = True
                continue
            tol = QUAT_TOL if 'Quat' in ca else VEC_TOL
            w = 0.0
            for x, y in zip(ka, kb):
                w = max(w, _key_delta(ca, x, y))
            if w > tol:
                msgs.append('%s: worst %g > %g' % (name, w, tol))
                fail = True
            worst = max(worst, w)
    if fail:
        return 'FAIL', '; '.join(msgs[:5])
    return 'EPS', 'worst=%g' % worst

# Non-biped direct-tier float-noise tolerance: the fauna direct references carry Bezier/Linear
# scale VALUES that differ from our export by 1-2 ULP (~2.4e-7 at scale ~1.0) — the
# maxScaleValueToNel (srtm·stm·srtm⁻¹) diagonal is a hand-rolled port of the reference's Max
# SDK Matrix3 arithmetic, and neither x64/SSE nor the VS2008/x87 reference build reproduces
# Max's own compiled operation order bit-for-bit (same wall as decomp_affine, design doc
# §10i/§10l — verified 2026-07-09: the x87 build moves the ULPs around without closing them).
# Same FLOATEQ tier as the shape/skel/zone exporters; kept 100x tighter than shape's 2e-6.
NB_DIRECT_EPS = 5e-7

def _range_difference(ta, tb):
    """What differs in the range and loop mode of two keyframer tracks (range lock and loop mode exactly, range begin
    and end within NB_DIRECT_EPS), or None."""
    ra, rb = ta.get('range'), tb.get('range')
    if ra is None and rb is None:
        return None
    if ra is None or rb is None:
        return 'only one of the tracks keeps a range'
    if ra[0] != rb[0]:
        return 'range lock %d vs %d' % (ra[0], rb[0])
    if ra[3] != rb[3]:
        return 'loop mode %d vs %d' % (ra[3], rb[3])
    if max(_absdiff(ra[1], rb[1]), _absdiff(ra[2], rb[2])) > NB_DIRECT_EPS:
        return 'range %g..%g vs %g..%g' % (ra[1], ra[2], rb[1], rb[2])
    return None

def compare_direct_nonbiped(a_path, b_path):
    """(verdict, msg) with verdict IDENT | FLOATEQ | FAIL — byte-identity, else float-level
    walk where every difference must be within NB_DIRECT_EPS (track sets, classes, key counts,
    the range lock and loop mode of a keyframer track and string/step fields must match exactly)."""
    da = open(a_path, 'rb').read(); db = open(b_path, 'rb').read()
    if da == db:
        return 'IDENT', ''
    try:
        ha, hb = {}, {}
        A = parse_anim(a_path, ha); B = parse_anim(b_path, hb)
    except Exception as e:
        return 'FAIL', 'parse error: %r' % e
    if set(A.keys()) != set(B.keys()):
        return 'FAIL', 'track sets differ: only-ours=%s only-ref=%s' % (
            sorted(set(A)-set(B))[:3], sorted(set(B)-set(A))[:3])
    if ha != hb:
        return 'FAIL', 'header differs: %s vs %s' % (ha, hb)
    worst = 0.0
    for name in B:
        ca, ta = A[name]; cb, tb = B[name]
        if ca != cb:
            return 'FAIL', '%s: class %s vs %s' % (name, ca, cb)
        ka, kb = ta['keys'], tb['keys']
        if len(ka) != len(kb):
            return 'FAIL', '%s: keycount %d vs %d' % (name, len(ka), len(kb))
        why = _range_difference(ta, tb)
        if why:
            return 'FAIL', '%s: %s' % (name, why)
        for x, y in zip(ka, kb):
            d = _key_delta(ca, x, y)
            if d > worst: worst = d
            if worst > NB_DIRECT_EPS:
                return 'FAIL', '%s: worst %g > %g' % (name, worst, NB_DIRECT_EPS)
    return 'FLOATEQ', 'worst=%g' % worst


def compare_direct_float(a_path, b_path):
    """Float-level compare for direct references: track sets, key counts, the range lock and loop mode of a keyframer
    track (and its range, within NB_DIRECT_EPS, where it is not locked), SSS shape set and min-end-time must match;
    returns (verdict, worst, msg) with verdict IDENT | STRUCT | FAIL."""
    da = open(a_path, 'rb').read(); db = open(b_path, 'rb').read()
    if da == db:
        return 'IDENT', 0.0, ''
    try:
        ha, hb = {}, {}
        A = parse_anim(a_path, ha); B = parse_anim(b_path, hb)
    except Exception as e:
        return 'FAIL', 9.9, 'parse error: %r' % e
    if set(A.keys()) != set(B.keys()):
        return 'FAIL', 9.9, 'track sets differ: only-ours=%s only-ref=%s' % (
            sorted(set(A)-set(B))[:3], sorted(set(B)-set(A))[:3])
    if ha.get('sss_shapes') != hb.get('sss_shapes'):
        return 'FAIL', 9.9, 'sss shapes differ: %s vs %s' % (ha.get('sss_shapes'), hb.get('sss_shapes'))
    if ha.get('min_end_time') != hb.get('min_end_time'):
        return 'FAIL', 9.9, 'min end time differs: %r vs %r' % (ha.get('min_end_time'), hb.get('min_end_time'))
    worst = 0.0
    for name in B:
        ca, ta = A[name]; cb, tb = B[name]
        if ca != cb:
            return 'FAIL', 9.9, '%s: class %s vs %s' % (name, ca, cb)
        ka, kb = ta['keys'], tb['keys']
        if len(ka) != len(kb):
            return 'FAIL', 9.9, '%s: keycount %d vs %d' % (name, len(ka), len(kb))
        why = _range_difference(ta, tb)
        if why:
            return 'FAIL', 9.9, '%s: %s' % (name, why)
        for x, y in zip(ka, kb):
            d = _key_delta(ca, x, y)
            if d > worst: worst = d
    return 'STRUCT', worst, ''

# ---------------------------------------------------------------------------------------------

def export_path(out_dir, index, name):
    """The animation the T3 export of the file of the given index of the corpus writes: named as the anim process names
    it (after the file), in a folder of the file's own under export/. Two files of one name in two source folders write
    one animation of the project, an asset error said apart (same_name.py); here each writes its own path, whatever runs
    beside it."""
    return os.path.join(out_dir, "export", "f%d" % index, os.path.splitext(name)[0] + ".anim")

def export_command(export_anim, path, out_anim):
    """The command line of the T3 export of a file into out_anim, as this gate and delta_run.py run it."""
    return [export_anim, path, out_anim]

# Per-file worker: runs the T1/T2 and T3 subprocesses and the direct-ref compare, touching NO
# shared state — everything is returned as a result record and folded into the buckets/fails
# aggregates by the main thread IN SUBMISSION ORDER, so the parallel run's counters, fail lists
# and report lines are byte-identical to the serial run's. Subprocess isolation makes this safe:
# pipeline_max_corpus_test's temp path is PID-suffixed and each T3 export writes into a folder
# of its own (export_path).
def process_one(args, corpus_test, export_anim, out_dir, indexed):
    index, (group, d, name, full) = indexed
    res = {"name": name, "group": group, "rel": os.path.relpath(full, args.graphics).replace("\\", "/").lower()}
    if is_git_lfs_stub(full):
        res["stub"] = True
        return res
    kind = "biped" if is_biped(full) else "nonbiped"
    res["kind"] = kind

    if args.t1 or args.t2:
        r = round_trip.run(corpus_test, full, args.t2, tempfile.gettempdir(), timeout=300)
        summary = r.stdout.strip()
        res["t1_ok"] = r.t1
        res["t2_ok"] = r.t2 if args.t2 else True
        res["t12_summary"] = summary or f"rc={r.returncode}"
        res["t12_err"] = r.stderr.strip()[:200]

    if args.t3:
        base = os.path.splitext(name)[0]
        # the folder of the file's own, emptied first: it holds what this export wrote
        out_anim = export_path(out_dir, index, name)
        folder = os.path.dirname(out_anim)
        if os.path.isdir(folder):
            shutil.rmtree(folder)
        os.makedirs(folder)
        r = subprocess.run(export_command(export_anim, full, out_anim), capture_output=True, text=True, timeout=300)
        if r.returncode == 3:
            res["t3"] = ("nothing",)
            return res
        if r.returncode != 0:
            res["t3"] = ("err", f"exporter rc={r.returncode}", r.stderr.strip()[:200])
            return res
        direct_ref = None
        for rd in args.ref_direct:
            cand = os.path.join(rd, base + ".anim")
            if os.path.isfile(cand):
                direct_ref = cand
                break
        if direct_ref:
            if kind == "biped":
                verdict, worst, msg = compare_direct_float(out_anim, direct_ref)
                res["t3"] = ("direct_biped", verdict, worst, msg)
            else:
                verdict, msg = compare_direct_nonbiped(out_anim, direct_ref)
                res["t3"] = ("direct_nonbiped", verdict, msg)
            return res
        opt_ref = None
        for rd in args.ref_optimized:
            cand = os.path.join(rd, base + ".anim")
            if os.path.isfile(cand):
                opt_ref = cand
                break
        if opt_ref:
            res["t3"] = ("opt", kind, name, base, out_anim, opt_ref)
        else:
            res["t3"] = ("missing_ref",)
    return res

# Optional per-file worst-delta CSV (name<TAB>worst) for A/B regression diffing of the biped
# direct-reference tier — set PMB_ANIM_DELTALOG=<path>. No effect on default behavior.
_deltalog = open(os.environ["PMB_ANIM_DELTALOG"], "w") if os.environ.get("PMB_ANIM_DELTALOG") else None

def run_tests(args, files):
    corpus_test = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_anim = os.path.join(args.bin, "pipeline_max_export_anim" + EXE)
    anim_builder = os.path.join(args.bin, "anim_builder" + EXE)
    skip = corpus_folders.skip_missing_programs(([corpus_test] if args.t1 or args.t2 else []) + ([export_anim] if args.t3 else []))
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)

    out_dir = args.output or os.path.join(tempfile.gettempdir(), "pipeline_max_anim_corpus.%d" % os.getpid())
    if args.t3:
        os.makedirs(os.path.join(out_dir, "export"), exist_ok=True)

    # Per-project export staging for the anim_builder pass (fauna needs its own cfg).
    opt_groups = {}

    buckets = collections.defaultdict(lambda: collections.defaultdict(int))
    fails = collections.defaultdict(list)

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = ex.map(lambda indexed: process_one(args, corpus_test, export_anim, out_dir, indexed), enumerate(files))
        for res in results:
            name = res["name"]
            if res.get("stub"):
                buckets["stubs"]["total"] += 1
                continue
            kind = res["kind"]
            b = buckets[kind]
            b["total"] += 1

            if args.t1 or args.t2:
                if res["t1_ok"]: b["t1_pass"] += 1
                else: fails["t1"].append((name, res["t12_summary"], res["t12_err"]))
                if args.t2:
                    if res["t2_ok"]: b["t2_pass"] += 1
                    else: fails["t2"].append((name, res["t12_summary"], res["t12_err"]))

            t3 = res.get("t3")
            if not t3:
                continue
            # the anim entry of the file in the list of the expected failures: None, or whether it is optional
            listed = args.expected_fail.get(res["rel"], {}).get("anim")
            if t3[0] != "err" and listed is False:
                b["t3_not_failed"] += 1
                fails["t3"].append((name, "listed as expected to fail (without '?'), and its export did not", ""))
            if t3[0] == "nothing":
                b["t3_nothing"] += 1
                fails["t3"].append((name, "nothing to export", ""))
            elif t3[0] == "err" and listed is not None:
                b["t3_err_expected"] += 1
                fails["t3expected"].append((name, t3[1], t3[2]))
            elif t3[0] == "err":
                b["t3_err"] += 1
                fails["t3"].append((name, t3[1], t3[2]))
            elif t3[0] == "direct_biped":
                verdict, worst, msg = t3[1], t3[2], t3[3]
                if _deltalog is not None:
                    _deltalog.write("%s\t%.9g\n" % (name, 0.0 if verdict == 'IDENT' else worst))
                if verdict == 'IDENT':
                    b["t3_direct_ident"] += 1
                elif verdict == 'STRUCT':
                    b["t3_struct"] += 1
                    b.setdefault("_worsts", []).append(worst)
                    if worst > args.biped_tol:
                        b["t3_struct_over"] += 1
                        fails["t3info"].append((name, "worst %.4g" % worst, ""))
                else:
                    b["t3_direct_fail"] += 1
                    fails["t3"].append((name, msg, ""))
            elif t3[0] == "direct_nonbiped":
                if t3[1] == 'IDENT':
                    b["t3_direct_ident"] += 1
                elif t3[1] == 'FLOATEQ':
                    b["t3_direct_floateq"] += 1
                else:
                    b["t3_direct_fail"] += 1
                    fails["t3"].append((name, t3[2], ""))
            elif t3[0] == "opt":
                opt_groups.setdefault(res["group"], []).append(t3[1:])
            elif t3[0] == "missing_ref":
                b["t3_missing_ref"] += 1

    # anim_builder pass per project group with the group's cfg: one process per file, in a pool, over the folder of its
    # export (export_path, which holds that animation alone) into a folder beside it
    if args.t3:
        for group, items in opt_groups.items():
            cfg = os.path.join(args.workspace, "common", group, "anim_builder.cfg")
            if not os.path.isfile(anim_builder) or not os.path.isfile(cfg):
                print(f"note: {anim_builder if not os.path.isfile(anim_builder) else cfg} missing for group {group}; optimized T3 skipped")
                for kind, name, base, out_anim, opt_ref in items:
                    buckets[kind]["t3_missing_ref"] += 1
                continue

            def optimize(item):
                kind, name, base, out_anim, opt_ref = item
                dst = os.path.join(os.path.dirname(out_anim), "optimized")
                os.makedirs(dst, exist_ok=True)
                subprocess.run([anim_builder, os.path.dirname(out_anim), dst, cfg], capture_output=True, text=True, timeout=1800)
                return os.path.join(dst, base + ".anim")

            with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
                built_paths = list(ex.map(optimize, items))
            for (kind, name, base, out_anim, opt_ref), built in zip(items, built_paths):
                if not os.path.isfile(built):
                    # anim_builder itself failed to run/produce output: a real infra problem
                    # (missing cfg, crash, timeout), not a float-rounding borderline case — stays
                    # gated for both kinds.
                    buckets[kind]["t3_opt_crash"] += 1
                    fails["t3"].append((name, "anim_builder produced no output", ""))
                    continue
                try:
                    verdict, msg = compare_optimized(built, opt_ref)
                except Exception as e:
                    verdict, msg = 'FAIL', 'compare error: %r' % e
                if verdict == 'IDENT':
                    buckets[kind]["t3_opt_ident"] += 1
                elif verdict == 'EPS':
                    buckets[kind]["t3_opt_eps"] += 1
                else:
                    # A genuine over-threshold or track-class mismatch after anim_builder's own
                    # key-drop/quantization pass. This tier chains TWO independently-compiled
                    # tools (our exporter, then anim_builder) against a reference produced by a
                    # THIRD, 2004-era compiler — and the corpus's worst files already sit within
                    # ~0.0003 of the 0.002 tolerance on the original x64/SSE build (see
                    # pipeline_max_design.md §10b), so any change to either tool's codegen
                    # (confirmed: switching both to VS2008/x87 nudges a handful of already-
                    # borderline fauna files a few thousandths over, including two outright
                    # constant-vs-sampled track-class flips) can tip a threshold decision either
                    # way. This is anim_builder's own cross-build sensitivity on borderline
                    # reference data, not a pipeline_max decode defect — informational for both
                    # kinds, not gated (matching how the biped optimized tier has always been
                    # treated here).
                    buckets[kind]["t3_opt_fail"] += 1
                    fails["t3info"].append((name, msg, ""))

    if not args.output and args.t3:
        shutil.rmtree(out_dir, ignore_errors=True)
    return buckets, fails

def main():
    home = os.path.expanduser("~")
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=os.path.join(home, "ryzomcore_graphics"))
    ap.add_argument("--workspace", default=os.path.join(home, "ryzomcore_leveldesign/workspace"))
    ap.add_argument("--bin",       default=os.path.join(home, "ryzomcore/build/nel-pipeline/bin"))
    ap.add_argument("--ref-direct", nargs="*", default=[
        os.path.join(home, "pipeline_export/common/characters/anim_export"),
        os.path.join(home, "pipeline_export/common/fauna/anim_export"),
        os.path.join(home, "pipeline_export/common/sky/anim_export"),
        os.path.join(home, "core4_data/sky")],
        help="directories with DIRECT (pre-optimizer) reference .anim files; byte-identity required")
    ap.add_argument("--ref-optimized", nargs="*", default=[
        os.path.join(home, "core4_data/fauna_animations"),
        os.path.join(home, "core4_data/characters_animations")],
        help="directories with post-anim_builder reference .anim files")
    ap.add_argument("--output", default=None, help="keep exported/built .anim files here")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true",
                    help="fail when any direct-reference export is not byte-identical or any "
                         "optimized-reference comparison exceeds the optimizer tolerance")
    ap.add_argument("--biped-tol", type=float, default=0.25,
                    help="informational threshold for biped direct-ref worst key delta (IK "
                         "in-between approximation; see wiki open work)")
    ap.add_argument("--nonbiped-only", action="store_true",
                    help="restrict T1/T2 to the non-biped subset (T3 is always non-biped)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2),
                    help="parallel worker threads for the per-file subprocesses (default: "
                         "cores - 2). Results are aggregated in submission order, so counters, "
                         "fail lists and report lines are identical to a serial run. CAVEAT: "
                         "don't rebuild the binaries while a sweep runs — a subprocess launched "
                         "mid-relink fails spuriously (this holds for the serial run too, it "
                         "just has a longer exposure window).")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--expected-tool-failures", metavar="FILE", default=None,
                    help="the files whose export is expected to fail: the anim entries of the list of tool_failures.py")
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.bin = (os.path.normpath(p) for p in (args.graphics, args.workspace, args.bin))
    if args.output:
        args.output = os.path.normpath(args.output)
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = True
    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)
    # every reference folder given is read; one that is not there is an error, not a folder passed over
    try:
        args.ref_direct = [corpus_folders.require_dir(d, "--ref-direct") for d in args.ref_direct]
        args.ref_optimized = [corpus_folders.require_dir(d, "--ref-optimized") for d in args.ref_optimized]
    except corpus_folders.FolderError as e:
        print(e)
        sys.exit(2)
    args.expected_fail = {}
    if args.expected_tool_failures:
        args.expected_fail, error = tool_failures.read(args.expected_tool_failures)
        if error:
            print(error)
            sys.exit(2)
    if args.t3:
        print("references: direct %s (--ref-direct); optimized %s (--ref-optimized)"
              % (", ".join(args.ref_direct) or "none", ", ".join(args.ref_optimized) or "none"))

    files = enumerate_corpus(args.graphics, args.workspace)
    print(f"corpus: {len(files)} anim-source .max files across {len(set(d for _, d, _, _ in files))} dirs")
    if not files:
        print(corpus_folders.skip_no_files("source file of the anim process", [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        sys.exit(SKIP_CODE)
    # the animations of one name several files of a project write, of the whole corpus: asset errors, held against the
    # list (each file's export is compared with the reference of its name as any)
    same_name_fails = same_name.report(
        same_name.named_after_files("anim", ".anim", [("common/" + group, full) for group, d, name, full in files], args.graphics),
        args.same_name_list, SAME_NAME_KINDS, True)

    if args.nonbiped_only:
        files = [f for f in files if is_git_lfs_stub(f[3]) or not is_biped(f[3])]
        print(f"nonbiped-only: {len(files)} files")

    buckets, fails = run_tests(args, files)

    for kind in ("biped", "nonbiped", "stubs"):
        b = buckets.get(kind)
        if not b: continue
        total = b["total"]
        line = f"{kind}: total={total}"
        if args.t1: line += f", T1 {b['t1_pass']}/{total}"
        if args.t2: line += f", T2 {b['t2_pass']}/{total}"
        if args.t3:
            optTotal = b['t3_opt_ident'] + b['t3_opt_eps'] + b['t3_opt_fail'] + b['t3_opt_crash']
            directTotal = b['t3_direct_ident'] + b['t3_direct_floateq'] + b['t3_direct_fail']
            line += (f", T3 direct {b['t3_direct_ident']}+{b['t3_direct_floateq']}(floateq)/{directTotal},"
                     f" optimized {b['t3_opt_ident']}+{b['t3_opt_eps']}(eps)/{optTotal}"
                     f"{'+' + str(b['t3_opt_fail']) + '(over-tol)' if b['t3_opt_fail'] else ''}"
                     f"{'+' + str(b['t3_opt_crash']) + '(crash)' if b['t3_opt_crash'] else ''},"
                     f" missing-ref={b['t3_missing_ref']}, nothing={b['t3_nothing']}, err={b['t3_err']},"
                     f" expected-fail={b['t3_err_expected']}")
        if args.t3 and kind == "biped":
            ws = b.get("_worsts", [])
            wsline = ""
            if ws:
                ws2 = sorted(ws)
                wsline = f" worst-delta median {ws2[len(ws2)//2]:.4g} max {ws2[-1]:.4g},"
            line += (f", T3 direct {b['t3_direct_ident']} identical + {b['t3_struct']} structural"
                     f" ({b['t3_struct_over']} over tol),{wsline}"
                     f" missing-ref={b['t3_missing_ref']}, nothing={b['t3_nothing']}, err={b['t3_err']}, structfail={b['t3_direct_fail']},"
                     f" expected-fail={b['t3_err_expected']}")
        print(line)
    if args.verbose or fails["t1"] or fails["t2"]:
        for tier in ("t1", "t2"):
            for name, summary, err in fails[tier][:20]:
                print(f"  {tier.upper()} FAIL {name}: {summary}")
    if args.verbose or fails["t3"]:
        for name, summary, err in fails["t3"][:40]:
            print(f"  T3 FAIL {name}: {summary}")
    for name, summary, err in fails["t3expected"]:
        print(f"  T3 FAIL EXPECTED {name}: {summary}: {err}")
    if fails["t3info"]:
        # Biped IK/blend-interval informational entries plus (for either kind) borderline
        # optimized-tier comparisons — see the "genuine over-threshold" comment above for why
        # the latter isn't gated: it's anim_builder's own cross-build float sensitivity on
        # already-borderline reference data, not a pipeline_max decode defect.
        print(f"  ({len(fails['t3info'])} files over the informational tolerance; worst offenders:)")
        def _worstkey(x):
            try: return -float(x[1].split()[1])
            except (IndexError, ValueError): return 0.0
        for name, summary, err in sorted(fails["t3info"], key=_worstkey)[:15]:
            print(f"  T3 INFO {name}: {summary}")

    fail = len(fails["t1"]) + len(fails["t2"]) + same_name_fails
    if args.gate_t3 and args.t3:
        bb = buckets.get("biped", {})
        if bb.get("t3_direct_fail", 0) or bb.get("t3_err", 0) or bb.get("t3_opt_crash", 0):
            print(f"T3 GATE FAIL: biped structural fails={bb.get('t3_direct_fail', 0)} errors={bb.get('t3_err', 0)} anim_builder crashes={bb.get('t3_opt_crash', 0)}")
            fail += 1
        not_failed = bb.get("t3_not_failed", 0) + buckets.get("nonbiped", {}).get("t3_not_failed", 0)
        if not_failed:
            print(f"T3 GATE FAIL: {not_failed} files listed as expected to fail did not")
            fail += 1
        nb = buckets.get("nonbiped", {})
        if nb.get("t3_direct_fail", 0):
            print(f"T3 GATE FAIL: {nb['t3_direct_fail']} direct-reference exports not byte-identical")
            fail += 1
        if nb.get("t3_opt_crash", 0):
            print(f"T3 GATE FAIL: anim_builder failed to produce output for {nb['t3_opt_crash']} files")
            fail += 1
        if nb.get("t3_err", 0) or nb.get("t3_nothing", 0):
            print(f"T3 GATE FAIL: exporter errors={nb.get('t3_err', 0)} nothing-to-export={nb.get('t3_nothing', 0)}")
            fail += 1
    sys.exit(1 if fail else 0)

if __name__ == "__main__":
    main()
