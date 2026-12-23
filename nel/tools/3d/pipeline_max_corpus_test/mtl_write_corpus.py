#!/usr/bin/env python3
"""Material write gates over a graphics folder (pipeline_max_corpus_test).

Tiers, each over every .max file of the folder:

  SELFTEST     --pb2-selftest (every ParamBlock2 scalar, string and tab element re-encodes to its
               stored bytes), --oldpb-selftest, --appdata-selftest.
  MODIFY-SAVE  --modify-save-test: one fixed-size ParamBlock2 edit, whole file written, surgical.
  NULL-SAVE    --mtl-null-save: load and save through the document helper (temporary file,
               verify, replace, backup) on a scratch copy; identical to the input with the saver
               records a tool writes (a save of the document writes them: the input is compared
               with the same step applied in memory), every stream byte for byte, in order, and
               the class id; the backup identical to the input.
  EDIT         --mtl-edit-test: one edit of each kind the file offers (name, string, bitmap path,
               texture reference, placement values, Linear and Bezier Float keys, On/Off
               controller), saved, reloaded, read back, checked for locality (every other stream
               compared as the null save is), edited back and checked for identity with the
               input with the tool's saver records. An edit of keys that a file saved away from
               frame 0 locks is refused by the library, which the tool checks and says (REFUSED):
               the refusals are counted apart, and each must be one --expected-refusals lists, as
               each one listed for a file of the run must happen (mtl_write_expected_refusals.txt).

  mtl_write_corpus.py --bin <dir> --scratch <dir> [--graphics <dir>] [-j N] [--tiers a,b,...]
                      [--min-edit kind=N ...] [--expected-refusals <file>]

The graphics folder is --graphics, which the ctest gate gives from the CMake cache variable NEL_CORPUS_GRAPHICS; run
without it, the environment variable NEL_GRAPHICS_DIR. Without a graphics folder the run is skipped (exit 77). Scratch
copies are written under --scratch (one per running file, deleted
after each run). Exit 1 on any failure or when an edit kind is exercised on fewer files than its
--min-edit floor.

Every tier on every file is a process of its own, and all of them run in one pool of -j jobs (default: the processors
less two): a tier reads nothing another writes (each reads the .max file, and writes its scratch copies under names
that carry the id of its process), so no tier waits for the slowest file of the tier before it. The results of a tier
are printed, in the order of the files, once every file of it and of the tiers before it is done. Memory: the edit
test of the largest brick of the graphics folder (zonematerial-converted-1_mz_city.max, 140 MB) holds about 4 GB, and 30 jobs
of the edit tier on the large bricks and scenes held up to about 7.5 GB together; on a machine with less memory to
spare, give a lower -j.
"""

import argparse
import collections
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the skip lines
import tool_failures  # the reader of an expected list: <kind>:<path> per line

SKIP_CODE = 77
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"
TIERS = ['selftest', 'modify-save', 'null-save', 'edit']
# the modes of pipeline_max_corpus_test each tier runs on every file, in the order of the tiers
TIER_MODES = [('selftest', '--pb2-selftest'), ('selftest', '--oldpb-selftest'), ('selftest', '--appdata-selftest'),
              ('modify-save', '--modify-save-test'), ('null-save', '--mtl-null-save'), ('edit', '--mtl-edit-test')]
EDIT_RE = re.compile(r'^(OK|SKIP|REFUSED|FAIL) edit (\S+): (.*)$')
EDIT_KINDS = ['name', 'string', 'bitmap-path', 'texture-reference', 'placement', 'keys-linear-float', 'keys-bezier-float',
              'on-off']


def refusal_failures(refused, expected, run_files):
	"""The refusals that fail the gate: refused is {file (relative, '/'): set of edit kinds the tool refused}, expected
	{file (lower case): {kind: optional}} as tool_failures.read gives the list, run_files the files of the run. A refusal
	the list does not give, or a refusal the list gives (without '?') for a file of the run that does not happen, is a
	failure: [(file, text)]."""
	res = []
	for f in sorted(set(refused) | set(r for r in run_files if r.lower() in expected)):
		kinds = refused.get(f, set())
		listed = expected.get(f.lower(), {})
		verdict = tool_failures.verdict(kinds, listed)
		if verdict == 'unexpected':
			res.append((f, 'refused %s, which the expected refusals do not list' % ', '.join(sorted(set(kinds) - set(listed)))))
		elif verdict == 'did not':
			res.append((f, 'the expected refusal of %s did not happen'
			            % ', '.join(sorted(k for k, optional in listed.items() if not optional and k not in kinds))))
	return res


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


def pooled(jobs, modes, files, fn):
	"""fn(mode, file) for every mode and every file, in one pool of jobs threads, queued mode after mode: yields for each
	mode in turn (mode, [the result of each file, in the order of files]), as soon as every file of it is done. A mode
	does not wait for the one before it: its files start as soon as the queue reaches them."""
	with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
		queued = [(mode, [ex.submit(fn, mode, f) for f in files]) for mode in modes]
		for mode, futures in queued:
			yield mode, [future.result() for future in futures]


def run(exe, args, cwd):
	try:
		r = subprocess.run([exe] + args, capture_output=True, text=True, errors='replace', timeout=1800, cwd=cwd)
	except subprocess.TimeoutExpired:
		return None, '', 'TIMEOUT'
	return r.returncode, r.stdout, r.stderr


def summary(out, prefix):
	for line in out.splitlines():
		if line.startswith('OK ' + prefix) or line.startswith('FAIL ' + prefix) or line.startswith('SKIP ' + prefix):
			return line
	return None


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--scratch', required=True)
	ap.add_argument('--graphics', default=None, help='the graphics folder (without it, the environment variable NEL_GRAPHICS_DIR)')
	ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
	ap.add_argument('--tiers', default=','.join(TIERS))
	ap.add_argument('--match', default=None)
	ap.add_argument('--min-edit', action='append', default=[], help='kind=N: the kind must pass on at least N files')
	ap.add_argument('--expected-refusals', metavar='FILE', default=None,
	                help='the edits refused for the time a file was saved at: <kind>:<path> per line (see tool_failures.py)')
	args = ap.parse_args()
	expected_refusals = {}
	if args.expected_refusals:
		expected_refusals, error = tool_failures.read(args.expected_refusals, EDIT_KINDS)
		if error:
			print(error)
			return 2
	graphics_option = '--graphics'
	if args.graphics is None:
		args.graphics = os.environ.get('NEL_GRAPHICS_DIR', '')
		graphics_option = 'the environment variable NEL_GRAPHICS_DIR, as no --graphics is given'
	skip = corpus_folders.skip_missing_folders([(args.graphics, graphics_option)])
	if skip:
		print(skip)
		return SKIP_CODE
	# the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
	args.graphics, args.bin, args.scratch = (os.path.normpath(p) for p in (args.graphics, args.bin, args.scratch))
	exe = os.path.join(args.bin, 'pipeline_max_corpus_test')
	if os.name == 'nt':
		exe += '.exe'
	skip = corpus_folders.skip_missing_programs([exe])
	if skip:
		print(skip)
		return SKIP_CODE
	tiers = [t for t in args.tiers.split(',') if t]
	for t in tiers:
		if t not in TIERS:
			print('unknown tier %s' % t)
			return 2
	files = list_max(args.graphics)
	if args.match:
		files = [f for f in files if args.match.lower() in f.replace('\\', '/').lower()]
	print('%d .max files' % len(files), flush=True)
	os.makedirs(args.scratch, exist_ok=True)

	fails = []
	ok = True

	# (mode, [(file, exit code, output, error output)]) for each mode of the tiers asked, in the order of TIER_MODES
	results = pooled(args.jobs, [mode for tier, mode in TIER_MODES if tier in tiers], files,
	                 lambda mode, p: (p,) + run(exe, [mode, '--temp-dir', args.scratch, p], args.scratch))

	def rel(p):
		return os.path.relpath(p, args.graphics).replace('\\', '/')

	if 'selftest' in tiers:
		for prefix in ('pb2-selftest', 'oldpb-selftest', 'appdata-selftest'):
			mode, res = next(results)
			n_ok = 0
			for p, rc, out, err in res:
				line = summary(out, prefix)
				if rc == 0 and line and line.startswith('OK'):
					n_ok += 1
				else:
					fails.append((mode, rel(p), rc, (line or '') + ' ' + err.strip()[-200:]))
			print('SELFTEST %s: %d/%d ok' % (prefix, n_ok, len(files)), flush=True)

	if 'modify-save' in tiers:
		mode, res = next(results)
		n_ok = n_skip = 0
		for p, rc, out, err in res:
			line = summary(out, 'modify-save') or ''
			if 'SKIP modify-save' in out and rc == 0:
				n_skip += 1
			elif rc == 0 and line.startswith('OK'):
				n_ok += 1
			else:
				fails.append(('--modify-save-test', rel(p), rc, line + ' ' + err.strip()[-200:]))
		print('MODIFY-SAVE: %d ok, %d skipped (no fixed-size parameter), of %d' % (n_ok, n_skip, len(files)), flush=True)

	if 'null-save' in tiers:
		mode, res = next(results)
		n_ok = 0
		skips = []
		for p, rc, out, err in res:
			line = summary(out, 'mtl-null-save') or ''
			if rc == 0 and line.startswith('OK'):
				n_ok += 1
			elif rc == 0 and line.startswith('SKIP'):
				skips.append((rel(p), line))
			else:
				fails.append(('--mtl-null-save', rel(p), rc, line + ' ' + err.strip()[-200:]))
		print('NULL-SAVE: %d ok, %d skipped, of %d' % (n_ok, len(skips), len(files)), flush=True)
		for r, line in skips:
			print('  skipped %s: %s' % (r, line))

	if 'edit' in tiers:
		mode, res = next(results)
		kinds = collections.OrderedDict()
		file_skips = []
		refused = {}  # file -> the kinds refused
		refusal_lines = []
		for p, rc, out, err in res:
			line = summary(out, 'mtl-edit-test') or ''
			if rc == 0 and line.startswith('SKIP'):
				file_skips.append((rel(p), line))
				continue
			for l in out.splitlines():
				m = EDIT_RE.match(l)
				if m:
					c = kinds.setdefault(m.group(2), collections.Counter())
					c[m.group(1)] += 1
					if m.group(1) == 'OK':
						rest = m.group(3).split(' chunks', 1)
						d = rest[1].strip() if len(rest) > 1 and rest[1].strip() else '-'
						c['detail ' + d] += 1
					elif m.group(1) == 'REFUSED':
						refused.setdefault(rel(p), set()).add(m.group(2))
						refusal_lines.append('  refused %s %s: %s' % (m.group(2), rel(p), m.group(3)))
			if rc != 0 or not line.startswith('OK'):
				bad = [l for l in out.splitlines() if l.startswith('FAIL')]
				fails.append(('--mtl-edit-test', rel(p), rc, ' | '.join(bad)[:400] + ' ' + err.strip()[-200:]))
		for r, why in refusal_failures(refused, expected_refusals, [rel(p) for p in files]):
			fails.append(('--mtl-edit-test', r, 0, why))
		print('EDIT: %d files, %d skipped (not writable)' % (len(files), len(file_skips)), flush=True)
		for r, line in file_skips:
			print('  skipped %s: %s' % (r, line))
		for k, c in kinds.items():
			details = ', '.join('%s: %d' % (d[7:], n) for d, n in sorted(c.items()) if d.startswith('detail '))
			print('  %-20s %6d ok %6d skipped %4d refused %4d failed   (%s)' % (k, c['OK'], c['SKIP'], c['REFUSED'], c['FAIL'], details),
			      flush=True)
		# refused: an edit of keys a file saved away from frame 0 locks, which the library refuses (the expected
		# refusals list each with its reason)
		print('REFUSED (edits of files saved away from frame 0): %d%s' % (len(refusal_lines),
		      ' (%s)' % os.path.basename(args.expected_refusals) if args.expected_refusals else ''), flush=True)
		for l in sorted(refusal_lines):
			print(l)
		for spec in args.min_edit:
			k, n = spec.split('=')
			got = kinds.get(k, collections.Counter())['OK']
			if got < int(n):
				print('GATE: edit %s passed on %d files, floor %s' % (k, got, n))
				ok = False

	for mode, r, rc, why in fails[:60]:
		print('  FAIL %s %s rc=%s %s' % (mode, r, rc, why.replace('\n', ' ')))
	if len(fails) > 60:
		print('  ... %d more failures' % (len(fails) - 60))
	if fails:
		ok = False
	print('MTL-WRITE %s' % ('OK' if ok else 'FAIL'))
	return 0 if ok else 1


if __name__ == '__main__':
	sys.exit(main())
