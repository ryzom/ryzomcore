#!/usr/bin/env python3
"""The time census over a graphics folder: pipeline_max_corpus_test --time-census on every .max file.

Says at which time each file was saved (the files not at tick 0 by name), and counts the controllers with keys the
nodes reach, by what of the node they drive (the transform's position, rotation and scale, the object by its class, a
modifier by its class, the visibility, the material and the map placements) and by the class of the controller: the
nodes and the files that have one, and of those whose value the file stores, how many hold it at the time of the file.

  time_census.py --bin <dir of pipeline_max_corpus_test> [--graphics <dir>] [-j N] [--out <file>]

Without the graphics folder (--graphics, or the default of corpus_folders.py) the run is skipped (exit 77).
-j: the processes run at once (default: the processors less two). Exit 1 when a file fails to load.
"""

import argparse
import collections
import concurrent.futures
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the default of the graphics folder and the skip lines

SKIP_CODE = 77
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"


def list_max(root):
	res = []
	for d, dirs, files in os.walk(root):
		dirs.sort()
		for n in sorted(files):
			if n.lower().endswith('.max'):
				p = os.path.join(d, n)
				try:
					with open(p, 'rb') as f:
						if f.read(8) != OLE_MAGIC:
							continue
				except OSError:
					continue
				res.append(p)
	return res


def run_one(exe, path):
	try:
		r = subprocess.run([exe, '--time-census', path], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=900)
	except subprocess.TimeoutExpired:
		return path, None, ''
	return path, r.returncode, r.stdout


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--graphics', default=corpus_folders.DEFAULT_GRAPHICS, help='the graphics folder (default: %(default)s)')
	ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
	ap.add_argument('--out', default='')
	args = ap.parse_args()
	skip = corpus_folders.skip_missing_folders([(args.graphics, '--graphics')])
	if skip:
		print(skip)
		return SKIP_CODE
	exe = os.path.join(args.bin, 'pipeline_max_corpus_test' + ('.exe' if os.name == 'nt' else ''))
	files = list_max(args.graphics)
	times = collections.Counter()
	not_at_0 = []
	failed = []
	# (kind, class) -> [controllers, holding at the time of the file, set of (file, node)]
	keyed = collections.defaultdict(lambda: [0, 0, set()])
	stale_at_0 = collections.defaultdict(list)
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
		for path, rc, out in ex.map(lambda p: run_one(exe, p), files):
			rel = os.path.relpath(path, args.graphics).replace('\\', '/')
			if rc != 0:
				failed.append(rel)
				continue
			ticks = None
			for line in out.splitlines():
				f = line.split('\t')
				if f[0] == 'TIME':
					ticks = f[1]
					times[(f[1], f[2] if len(f) > 2 else '')] += 1
					if f[1] != '0':
						not_at_0.append((rel, f[1]))
				elif f[0] == 'KEYED' and len(f) >= 5:
					k = keyed[(f[1], f[2])]
					k[0] += 1
					k[1] += 1 if f[3] in ('holds', 'toggles') else 0
					k[2].add((rel, f[4]))
					if f[3] == 'stale' and ticks == '0':
						stale_at_0[(f[1], f[2])].append((rel, f[4]))
	lines = ['files %d, failed %d' % (len(files), len(failed))]
	for (t, rate), n in sorted(times.items()):
		lines.append('time %s (frames a second %s): %d files' % (t, rate, n))
	for rel, t in not_at_0:
		lines.append('NOT AT TICK 0 %s: %s ticks' % (rel, t))
	lines.append('kind\tcontroller\tcontrollers\tholding at the time of the file\tnodes\tfiles')
	for (kind, cls), (n, holds, where) in sorted(keyed.items()):
		lines.append('%s\t%s\t%d\t%d\t%d\t%d' % (kind, cls, n, holds, len(where), len(set(w[0] for w in where))))
	for (kind, cls), where in sorted(stale_at_0.items()):
		lines.append('STALE AT TICK 0 %s / %s: %d, e.g. %s' % (kind, cls, len(where), '; '.join('%s %s' % w for w in where[:3])))
	for rel in failed:
		lines.append('FAILED ' + rel)
	text = '\n'.join(lines) + '\n'
	sys.stdout.write(text)
	if args.out:
		with open(args.out, 'w', encoding='utf-8') as f:
			f.write(text)
	return 1 if failed else 0


if __name__ == '__main__':
	sys.exit(main())
