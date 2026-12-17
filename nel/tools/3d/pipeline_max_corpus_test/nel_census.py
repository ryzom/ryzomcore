#!/usr/bin/env python3
"""NeL scene data census over a graphics folder: pipeline_max_corpus_test --nel-census on every .max file.

Counts what the scene property classes of the .max library and the scene panels of the material editor
depend on: the application data entries of nodes and objects with their values, where the application
data chunk sits among the chunks of an object, how nodes store their references and transform
controllers, the classes and modifiers of the scenes, the objects of the NeL scripted plugins with
their parameters, and the plugin definitions the files were saved with.

  nel_census.py --bin <dir of pipeline_max_corpus_test> [--graphics <dir>] [-j N] --out <dir>

Writes into --out: counts.json (per tag: line -> [files, count, example files]), nelobjects.txt (one
line per object of a NeL scripted plugin, with its file), failed.txt. The graphics folder defaults to
the environment variable NEL_GRAPHICS_DIR; without one the run is skipped (exit 77). Exit 1 when a
file fails to load in the census.
"""

import argparse
import collections
import concurrent.futures
import json
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the skip lines

SKIP_CODE = 77
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"
EXAMPLES = 4
# mode: the flag of pipeline_max_corpus_test and the prefix of its lines
MODES = {'nel': ('--nel-census', 'N '), 'layout': ('--layout-census', 'L '), 'appdata': ('--appdata-structural-test', 'A '), 'objects': ('--nel-object-test', 'O '), 'clone': ('--nel-clone-test', 'K '), 'text': ('--text-census', 'X '), 'convert': ('--mtl-convert-census', 'V '), 'converttest': ('--mtl-convert-test', 'C '), 'directories': ('--directories-writeback-test', 'W ')}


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


def run_one(exe, path, mode):
	try:
		r = subprocess.run([exe, MODES[mode][0], path], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=900)
	except subprocess.TimeoutExpired:
		return path, None, '', 'TIMEOUT'
	return path, r.returncode, r.stdout, r.stderr


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--graphics', default=None, help='the graphics folder (without it, the environment variable NEL_GRAPHICS_DIR)')
	ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
	ap.add_argument('--out', required=True)
	ap.add_argument('--match', default='')
	ap.add_argument('--limit', type=int, default=0)
	ap.add_argument('--mode', default='nel', choices=sorted(MODES), help='nel: --nel-census (lines "N "); layout: --layout-census (lines "L "); appdata: --appdata-structural-test (lines "A "); objects: --nel-object-test (lines "O "); clone: --nel-clone-test (lines "K "); text: --text-census (lines "X ", every string that is not pure ASCII, listed with its file in strings.tsv); convert: --mtl-convert-census (lines "V "); converttest: --mtl-convert-test (lines "C "); directories: --directories-writeback-test (lines "W ")')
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
	if args.match:
		files = [f for f in files if args.match.lower() in f.lower().replace('\\', '/')]
	if args.limit:
		files = files[:args.limit]
	os.makedirs(args.out, exist_ok=True)
	# tag -> line -> [files, count, examples]
	counts = collections.defaultdict(dict)
	failed = []
	objects = []
	strings = []
	done = 0
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
		prefix = MODES[args.mode][1]
		for path, rc, out, err in ex.map(lambda p: run_one(exe, p, args.mode), files):
			done += 1
			rel = os.path.relpath(path, args.graphics).replace('\\', '/')
			if rc != 0 or (prefix + 'done') not in out:
				failed.append('%s\trc=%s\t%s' % (rel, rc, (out.strip().splitlines() or [''])[-1][:300]))
				continue
			for line in out.splitlines():
				if not line.startswith(prefix):
					continue
				body = line[2:]
				if args.mode == 'text':
					# every string with its file; counted by storage and kind
					if body == 'done':
						continue
					strings.append(rel + '\t' + body)
					body = ' '.join(body.split(' ')[:2])
				n = 1
				cut = body.rfind(' n=')
				if cut >= 0:
					try:
						n = int(body[cut + 3:])
						body = body[:cut]
					except ValueError:
						pass
				tag, _, rest = body.partition(' ')
				if tag == 'nelobject':
					objects.append(rel + '\t' + rest)
					# count it by kind only
					rest = rest.split(' ', 1)[0]
				entry = counts[tag].get(rest)
				if entry is None:
					entry = [0, 0, []]
					counts[tag][rest] = entry
				entry[0] += 1
				entry[1] += n
				if len(entry[2]) < EXAMPLES:
					entry[2].append(rel)
			if done % 500 == 0:
				print('%d / %d' % (done, len(files)), flush=True)
	with open(os.path.join(args.out, 'counts.json'), 'w', encoding='utf-8') as f:
		json.dump({'files': len(files), 'failed': len(failed), 'counts': counts}, f)
	with open(os.path.join(args.out, 'nelobjects.txt'), 'w', encoding='utf-8') as f:
		f.write('\n'.join(objects) + '\n')
	if args.mode == 'text':
		with open(os.path.join(args.out, 'strings.tsv'), 'w', encoding='utf-8', newline='\n') as f:
			f.write('\n'.join(strings) + ('\n' if strings else ''))
	with open(os.path.join(args.out, 'failed.txt'), 'w', encoding='utf-8') as f:
		f.write('\n'.join(failed) + ('\n' if failed else ''))
	print('files=%d failed=%d tags=%d nelobjects=%d' % (len(files), len(failed), len(counts), len(objects)))
	return 1 if failed else 0


if __name__ == '__main__':
	sys.exit(main())
