#!/usr/bin/env python3
"""Material census over a graphics folder: pipeline_max_corpus_test --mtl-census on every .max file.

Counts what the material editor's scope depends on: scene versions, NeL material script versions,
whether each file stores the NeL material schema in its Config stream (and whether the stored
blocks agree with it), texmap classes in NeL material slots, animated parameters on NeL
materials and texture placements (parameter, controller class), and the storage facts the write
helpers rest on (bitmap path containers, strings, names, key tables, the texture slot rule).

  mtl_census.py --bin <dir of pipeline_max_corpus_test> [--graphics <dir>] [-j N] [--out report.txt]

The graphics folder is --graphics, which the ctest gate gives from the CMake cache variable NEL_CORPUS_GRAPHICS; run
without it, the environment variable NEL_GRAPHICS_DIR. Without a graphics folder the run is skipped (exit 77). Exit 1
when a file fails to load in the census.
"""

import argparse
import collections
import concurrent.futures
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the skip lines

SKIP_CODE = 77
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

# Keys left out of the counted value of a tag (they make every line distinct).
DROP_KEYS = {
	'bitmap': {'children', 'payload'},
	'bitmap-blob': {'head'},
	'str8bit': {'hex'},
	'nel-texslot': {'len'},
	'str': {'owner'},
	'linfloat': {'range'},
	'bezfloat': {'range'},
}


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
		r = subprocess.run([exe, '--mtl-census', path], capture_output=True, text=True, errors='replace', timeout=600)
	except subprocess.TimeoutExpired:
		return path, None, '', 'TIMEOUT'
	return path, r.returncode, r.stdout, r.stderr


def norm(tag, rest):
	drop = DROP_KEYS.get(tag, set())
	toks = [t for t in rest.split() if t.split('=', 1)[0] not in drop]
	if tag in ('linfloat', 'bezfloat'):
		# keep the range class, not the times
		for t in rest.split():
			if t.startswith('range='):
				toks.append('range=' + t[6:].split(':', 1)[0])
	if tag == 'strtab':
		kv = dict(t.split('=', 1) for t in rest.split() if '=' in t)
		return 'owner=%s complete=%s flags=%s has8bit=%s' % (kv.get('owner'), kv.get('complete'), kv.get('flags'), 'y' if kv.get('8bit', '0') != '0' else 'n')
	if tag == 'bitmap':
		for t in rest.split():
			if t.startswith('children='):
				toks.append('ids=' + ','.join(c.split(':', 1)[0] for c in t[9:].split(',')))
	return ' '.join(toks)


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--graphics', default=None, help='the graphics folder (without it, the environment variable NEL_GRAPHICS_DIR)')
	ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
	ap.add_argument('--out', default=None)
	ap.add_argument('--top', type=int, default=40)
	args = ap.parse_args()
	graphics_option = '--graphics'
	if args.graphics is None:
		args.graphics = os.environ.get('NEL_GRAPHICS_DIR', '')
		graphics_option = 'the environment variable NEL_GRAPHICS_DIR, as no --graphics is given'
	skip = corpus_folders.skip_missing_folders([(args.graphics, graphics_option)])
	if skip:
		print(skip)
		return SKIP_CODE
	# the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
	args.graphics, args.bin = os.path.normpath(args.graphics), os.path.normpath(args.bin)
	exe = os.path.join(args.bin, 'pipeline_max_corpus_test')
	if os.name == 'nt':
		exe += '.exe'
	skip = corpus_folders.skip_missing_programs([exe])
	if skip:
		print(skip)
		return SKIP_CODE
	files = list_max(args.graphics)
	print('%d .max files' % len(files), flush=True)

	counts = collections.defaultdict(collections.Counter)
	file_counts = collections.defaultdict(collections.Counter)
	fails = []
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
		for path, rc, out, err in ex.map(lambda p: run_one(exe, p), files):
			rel = os.path.relpath(path, args.graphics).replace('\\', '/')
			if rc != 0 or 'OK mtl-census' not in out:
				fails.append((rel, rc, (out.strip().splitlines() or [''])[-1][:200], err.strip()[-300:]))
				continue
			seen = collections.defaultdict(set)
			nel_versions = set()
			has_def = False
			for line in out.splitlines():
				if not line.startswith('C '):
					continue
				parts = line[2:].split(' ', 1)
				tag = parts[0]
				rest = parts[1] if len(parts) > 1 else ''
				if tag == 'streams':
					file_counts['streams'][rest] += 1
					continue
				key = norm(tag, rest)
				counts[tag][key] += 1
				seen[tag].add(key)
				if tag == 'nel':
					nel_versions.add(rest.split()[0])
				if tag == 'nel-def':
					has_def = True
			for tag, keys in seen.items():
				for k in keys:
					file_counts[tag][k] += 1
			if nel_versions:
				file_counts['files-with-nel-material']['schema stored' if has_def else 'schema absent'] += 1
				file_counts['nel-versions-per-file'][' '.join(sorted(nel_versions))] += 1

	lines = []
	lines.append('files: %d, census failures: %d' % (len(files), len(fails)))
	order = ['version', 'config', 'config-top', 'script-def', 'files-with-nel-material', 'nel-versions-per-file', 'nel-def', 'nel-def-main', 'nel',
		'nel-tex', 'nel-texblock', 'nel-texslot', 'nel-texrule', 'nel-delegate', 'nel-delegate-mask', 'anim-nel', 'uvgen', 'anim-uvgen',
		'bitmap', 'bitmap-blob', 'bitmap-param16', 'bitmap-path-elsewhere', 'str', 'str8bit', 'strtab', 'tab', 'name', 'linfloat', 'linfloat-chunk', 'bezfloat', 'bezfloat-chunk', 'onoff']
	tags = order + sorted(t for t in set(counts) | set(file_counts) if t not in order)
	for tag in tags:
		occ = counts.get(tag)
		fil = file_counts.get(tag)
		if not occ and not fil:
			continue
		lines.append('')
		lines.append('== %s' % tag)
		src = occ if occ else fil
		for k, n in src.most_common(args.top):
			nf = fil[k] if fil else 0
			lines.append('  %7d occ %6d files  %s' % (n, nf, k) if occ else '  %6d files  %s' % (n, k))
		if len(src) > args.top:
			lines.append('  ... %d more distinct values' % (len(src) - args.top))
	if fails:
		lines.append('')
		lines.append('== failures')
		for rel, rc, last, err in fails[:60]:
			lines.append('  %s rc=%s %s %s' % (rel, rc, last, err.replace('\n', ' | ')))
	text = '\n'.join(lines)
	print(text)
	if args.out:
		with open(args.out, 'w', encoding='utf-8') as f:
			f.write(text + '\n')
	return 1 if fails else 0


if __name__ == '__main__':
	sys.exit(main())
