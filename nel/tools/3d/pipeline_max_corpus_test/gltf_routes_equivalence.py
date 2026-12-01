"""gltf_routes_equivalence.py: the exporters of a .max file and the glTF route (the converter, then mesh_export)
write the same files of it, for every process: shapes with their default animations and lightmap scene, skeleton,
animation, skeleton weights, character LODs, vegetables, instance groups, collision, PACS primitives. (Not the
zones, which need the tile bank of their ecosystem.)

For each .max file of a list: both routes, every output compared by its bytes, one line per output they do not
write alike. The summary counts them by kind. The exit code is 1 when any differs.

usage: gltf_routes_equivalence.py --bin <tools dir> --externals <dir of the externals> --graphics <graphics folder>
                                  --list <file of .max paths relative to it> --work <scratch dir> [--jobs <n>]
                                  [--report <file>]

Nothing is written into the graphics folder.
"""
import argparse
import concurrent.futures
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gltf_props_route as routes


def one(args):
	bin_dir, graphics, env, work, n, rel = args
	source = graphics + '/' + rel
	ligo = '/ligo/' in ('/' + rel.lower())
	dst = work + '/f%05d' % n
	shutil.rmtree(dst, ignore_errors=True)
	os.makedirs(dst)
	try:
		of_max, codes, _ = routes.max_exports(bin_dir, graphics, env, source, dst + '/max', ligo)
		code, out, gltf = routes.convert(bin_dir, graphics, env, source, dst + '/gltf')
		of_gltf, gltf_code = ({}, code)
		if gltf:
			of_gltf, gltf_code, _ = routes.gltf_exports(bin_dir, env, gltf, dst + '/out')
		differ = routes.routes_differ(of_max, of_gltf)
		# (the exporter of a kind the file has nothing of ends with a code of its own: the shape exporter's is the
		# one that says whether the export of the file fails)
		if (codes['shape'] != 0) != (gltf_code != 0):
			differ.append(('exit', 'the shape exporter exits %s, the glTF route %s' % (codes['shape'], gltf_code)))
		return rel, len(of_max), differ
	finally:
		shutil.rmtree(dst, ignore_errors=True)


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--externals', required=True)
	ap.add_argument('--graphics', required=True)
	ap.add_argument('--list', required=True)
	ap.add_argument('--work', required=True)
	ap.add_argument('--jobs', type=int, default=4)
	ap.add_argument('--report')
	a = ap.parse_args()
	bin_dir = a.bin.replace('\\', '/').rstrip('/')
	graphics = a.graphics.replace('\\', '/').rstrip('/')
	env = routes.tool_env(a.externals.replace('\\', '/'))
	work = os.path.abspath(a.work).replace('\\', '/')
	os.makedirs(work, exist_ok=True)
	with open(a.list, encoding='utf-8-sig') as f:
		files = [l.strip().replace('\\', '/') for l in f if l.strip()]
	lines = []
	by_kind = {}
	outputs = 0
	unequal_files = 0
	with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
		for rel, count, differ in pool.map(one, [(bin_dir, graphics, env, work, n, rel) for n, rel in enumerate(files)]):
			outputs += count
			if differ:
				unequal_files += 1
			for key, why in differ:
				kind = key.split('/')[0]
				by_kind[kind] = by_kind.get(kind, 0) + 1
				lines.append('%s: %s: %s' % (rel, key, why))
	summary = ['files: %d; outputs of the .max exporters: %d; files with an output the routes do not write alike: %d' % (len(files), outputs, unequal_files)]
	for kind in sorted(by_kind):
		summary.append('  %s: %d' % (kind, by_kind[kind]))
	text = '\n'.join(lines + summary)
	if a.report:
		with open(a.report, 'w', encoding='utf-8', newline='\n') as f:
			f.write(text + '\n')
	print('\n'.join(summary))
	return 1 if lines else 0


if __name__ == '__main__':
	sys.exit(main())
