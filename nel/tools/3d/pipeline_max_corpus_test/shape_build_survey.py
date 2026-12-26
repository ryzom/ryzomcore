#!/usr/bin/env python3
"""shape_build_survey.py: builds the shapes of every .max of a graphics checkout in memory, one child process per
file, and resolves the texture strings of its NeL materials through the path rules of NLPIPELINE::CAssetPaths.

    shape_build_survey.py --bin <dir of nel_max_shape_build_test> [--graphics <dir>] [-j N] [--match SUBSTR]
                          [--limit N] [--tsv <file>] [--textures-only] [--tex-tsv <file>]

-j (--jobs): the files probed at once (default: the processors less two).

The graphics folder is --graphics, or the default of corpus_folders.py. Run it with the externals the test executable needs on PATH. Each
file is probed by the test executable's probe mode (CUTMaxShapeProbe.File with NEL_SHAPE_PROBE_FILE): the
pipeline_max library aborts on input it does not expect, so a child process per file keeps one abort from ending
the survey. NL_REPORT_TOOL=0 keeps the crash report tool off. The probe builds twice: with the exporter's node
selection, then every geometry node rigid without lightmaps (the material editor's view).

--textures-only skips the builds. --tex-tsv writes one line per texture string (file, rule, failure, failure and rule
of the authored path, string).

Prints the summary; --tsv writes one line per file (path, exit code, outcome, shapes of each build, what the export
build made, last output line).
Exit 77 (skip) without a graphics folder.
"""
import argparse
import collections
import concurrent.futures
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the default of the graphics folder and the skip lines

GTEST_PREFIXES = ('[==========]', '[----------]', '[ RUN      ]', '[       OK ]', '[  PASSED  ]', '[  FAILED  ]',
                  '[  SKIPPED ]', 'Running main()', 'Note: Google Test filter')


def list_max(graphics, match):
    res = []
    for root, dirs, files in os.walk(graphics):
        dirs.sort()
        for name in sorted(files):
            if name.lower().endswith('.max'):
                rel = os.path.relpath(os.path.join(root, name), graphics).replace(os.sep, '/')
                if match is None or match.lower() in rel.lower():
                    res.append(rel)
    return res


def probe(args):
    exe, graphics, rel, textures_only = args
    env = dict(os.environ)
    env['NEL_SHAPE_PROBE_FILE'] = graphics + '/' + rel
    env['NEL_GRAPHICS_DIR'] = graphics
    env['NL_REPORT_TOOL'] = '0'
    if textures_only:
        env['NEL_SHAPE_PROBE_TEXTURES_ONLY'] = '1'
    try:
        p = subprocess.run([exe, '--gtest_filter=CUTMaxShapeProbe.File'], env=env, stdin=subprocess.DEVNULL,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=900)
        code = p.returncode
        text = p.stdout.decode('utf-8', errors='replace')
    except subprocess.TimeoutExpired as e:
        code = 'timeout'
        text = (e.stdout or b'').decode('utf-8', errors='replace')
    return rel, code, text


def last_line(text):
    # The last line the code under test printed: not the test banners, not the probe's own lines, not the copy of
    # the log NeL appends when it stops on an assertion or an error
    for line in reversed(text.splitlines()):
        s = line.strip()
        if not s or s.startswith(GTEST_PREFIXES) or s.startswith(('PROBE', 'BUILD', 'Log ')):
            continue
        if s.strip('-') == '' or re.match(r'^\d{4}/\d\d/\d\d ', s):
            continue
        return s[-300:]
    return ''


def authored_form(s):
    """The form of an authored texture string, for the breakdown of the misses."""
    t = s.replace('\\', '/')
    if not t.strip():
        return 'empty'
    if t.startswith('//'):
        return 'network path'
    if len(t) >= 2 and t[1] == ':':
        first = t[2:].lstrip('/').split('/')[0].lower()
        return 'drive path, first folder ' + (first if first in ('graphics', 'database') else 'other')
    if '/' in t:
        return 'relative path'
    return 'bare name'


def analyse(rel, code, text, stats):
    lines = text.splitlines()
    modes_started = set()
    modes_done = set()
    loaded = None
    shapes = {'export': 0, 'viewer': 0}
    summary = collections.Counter()
    for line in lines:
        f = line.split('\t')
        tag = f[0]
        if tag == 'LOAD' and len(f) > 1:
            loaded = f[1] == 'ok'
        elif tag == 'BUILD' and len(f) > 2:
            (modes_started if f[2] == 'start' else modes_done).add(f[1])
        elif tag == 'TEX' and len(f) > 5:
            stats['tex'][(f[1], f[2], f[3], f[4])] += 1
            stats['tex_examples'].setdefault((f[1], f[2], f[3], f[4]), []).append(f[5])
            stats['tex_forms'][(f[2] == 'none', authored_form(f[5]))] += 1
            stats['tex_lines'].append((rel, f[1], f[2], f[3], f[4], f[5]))
        elif tag == 'SHAPE' and len(f) >= 11:
            mode = f[1]
            shapes[mode] += 1
            stats['class'][(mode, f[3])] += 1
            stats['materials'][mode] += int(f[5])
            stats['multi'][mode] += int(f[6])
            stats['dropped'][mode] += int(f[7])
            stats['skinned'][mode] += int(f[4])
            stats['animated'][mode] += int(f[9])
            stats['problems'][mode] += int(f[10])
            if mode == 'export':
                summary[f[3]] += 1
                summary['multi'] += int(f[6]) > 0
                summary['skinned'] += int(f[4])
                summary['anim'] += int(f[9])
        elif tag == 'PROBLEM' and len(f) > 2:
            stats['problem_lines'].append(rel + ': ' + f[2])
        elif tag == 'SKIP' and len(f) > 3:
            stats['skip'][(f[1], f[3])] += 1
        elif tag == 'XREFOBJ' and len(f) > 1 and int(f[1]) > 0:
            stats['xref_files'].append((rel, int(f[1])))
            summary['xref'] += int(f[1])
        elif tag == 'CACHED' and len(f) > 1:
            stats['cached'] += int(f[1])
    done = any(l.startswith('PROBE\tdone') for l in lines)
    if loaded is False:
        outcome = 'load-failed'
    elif done:
        outcome = 'ok'
    elif 'export' in modes_started and 'export' not in modes_done:
        outcome = 'abort-export-build'
    elif 'viewer' in modes_started and 'viewer' not in modes_done:
        outcome = 'abort-viewer-build'
    elif loaded is None:
        outcome = 'abort-load'
    else:
        outcome = 'abort-textures'
    shapes['summary'] = ','.join('%s=%d' % kv for kv in sorted(summary.items()) if kv[1])
    return outcome, shapes


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', required=True)
    ap.add_argument('--graphics', default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument('--match')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--tsv')
    ap.add_argument('--textures-only', action='store_true')
    ap.add_argument('--tex-tsv')
    a = ap.parse_args()
    skip = corpus_folders.skip_missing_folders([(a.graphics, '--graphics')])
    if skip:
        print(skip)
        return 77
    graphics = a.graphics.replace('\\', '/').rstrip('/')
    exe = os.path.join(a.bin, 'nel_max_shape_build_test' + ('.exe' if os.name == 'nt' else ''))
    files = list_max(graphics, a.match)
    if a.limit:
        files = files[:a.limit]
    stats = {
        'tex': collections.Counter(), 'tex_examples': {}, 'tex_forms': collections.Counter(), 'tex_lines': [],
        'class': collections.Counter(),
        'materials': collections.Counter(), 'multi': collections.Counter(), 'dropped': collections.Counter(),
        'skinned': collections.Counter(), 'animated': collections.Counter(), 'problems': collections.Counter(),
        'problem_lines': [], 'skip': collections.Counter(), 'xref_files': [], 'cached': 0,
    }
    outcomes = collections.Counter()
    failures = []
    rows = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
        for n, (rel, code, text) in enumerate(pool.map(probe, [(exe, graphics, rel, a.textures_only) for rel in files])):
            outcome, shapes = analyse(rel, code, text, stats)
            if outcome == 'ok' and code != 0:
                outcome = 'test-failed'
            outcomes[outcome] += 1
            ll = last_line(text)
            if outcome != 'ok':
                failures.append((rel, code, outcome, ll))
            rows.append((rel, code, outcome, shapes['export'], shapes['viewer'], shapes['summary'], ll))
            if (n + 1) % 500 == 0:
                print('%d / %d' % (n + 1, len(files)), flush=True)

    print('files: %d' % len(files))
    for k, v in sorted(outcomes.items()):
        print('  %-22s %d' % (k, v))
    print('shapes by build and class:')
    for (mode, cls), v in sorted(stats['class'].items()):
        print('  %-7s %-12s %d' % (mode, cls, v))
    for mode in ('export', 'viewer'):
        print('%s build: %d built materials (%d sub-materials of a Multi/Sub-Object, %d dropped by the optimisation), '
              '%d skinned shapes, %d nodes with a default animation, %d mapping problems'
              % (mode, stats['materials'][mode], stats['multi'][mode], stats['dropped'][mode], stats['skinned'][mode],
                 stats['animated'][mode], stats['problems'][mode]))
    print('skipped nodes by build and reason:')
    for (mode, reason), v in sorted(stats['skip'].items()):
        print('  %-7s %-20s %d' % (mode, reason, v))
    for line in stats['problem_lines'][:40]:
        print('  PROBLEM ' + line)
    print('files with XRef objects: %d (referenced scenes loaded by the export builds: %d)' % (len(stats['xref_files']), stats['cached']))
    total = sum(stats['tex'].values())
    print('texture strings of NeL materials (distinct per file): %d' % total)
    for key, v in sorted(stats['tex'].items(), key=lambda kv: -kv[1]):
        rule, failure, path_failure, path_rule = key
        ex = stats['tex_examples'][key][:2]
        print('  %6d  rule=%s  failure=%s  path=%s/%s  e.g. %s' % (v, rule, failure, path_rule, path_failure, ' | '.join(ex)))
    print('texture strings by authored form:')
    for (found, form), v in sorted(stats['tex_forms'].items()):
        print('  %6d  %-9s %s' % (v, 'found' if found else 'not found', form))
    if failures:
        print('files that did not complete (%d):' % len(failures))
        for rel, code, outcome, ll in failures:
            print('  %s  exit=%s  %s  last: %s' % (rel, code, outcome, ll))
    if a.tex_tsv:
        with open(a.tex_tsv, 'w', encoding='utf-8', newline='\n') as f:
            for r in stats['tex_lines']:
                f.write('\t'.join(r) + '\n')
    if a.tsv:
        with open(a.tsv, 'w', encoding='utf-8', newline='\n') as f:
            for r in rows:
                f.write('\t'.join(str(x) for x in r) + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
