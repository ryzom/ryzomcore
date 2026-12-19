"""gltf_routes_equivalence.py: the exporters of a .max file and the glTF route (the converter, then mesh_export)
write the same files of it, for every process: shapes with their default animations and lightmap scene, skeleton,
animation, skeleton weights, character LODs, vegetables, instance groups, collision, PACS primitives. (Not the
zones, which need the tile bank of their ecosystem.)

For each .max file of a list: both routes, every output compared by its bytes, one line per output they do not
write alike. The summary counts them by kind. The exit code is 1 when any differs.

With --glb the converter's glTF is packed into a .glb (glb_pack.py: the .bin as its binary chunk, in a folder of its
own without the .bin) and the glTF route exports the .glb; the .gltf is exported too, and an output the two do not
write alike, or an exit code they do not share, is a line of the kind glb_twin. So a .glb of the converter takes the
route of its .gltf.

usage: gltf_routes_equivalence.py --bin <tools dir> --externals <dir of the externals> --graphics <graphics folder>
                                  --list <file of .max paths relative to it> --work <scratch dir> [--jobs <n>]
                                  [--report <file>] [--glb]

Nothing is written into the graphics folder.
"""
import argparse
import concurrent.futures
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gltf_props_route as routes
import zone_corpus  # the ligo bricks


def one(args):
	bin_dir, graphics, env, work, n, rel, glb = args
	source = graphics + '/' + rel
	ligo = zone_corpus.is_ligo_brick(rel)
	dst = work + '/f%05d' % n
	shutil.rmtree(dst, ignore_errors=True)
	os.makedirs(dst)
	try:
		of_max, codes, _ = routes.max_exports(bin_dir, graphics, env, source, dst + '/max', ligo)
		code, out, gltf = routes.convert(bin_dir, graphics, env, source, dst + '/gltf')
		of_gltf, gltf_code = ({}, code)
		twin = []
		if gltf and glb:
			of_text, text_code, _ = routes.gltf_exports(bin_dir, env, gltf, dst + '/out_gltf')
			of_gltf, gltf_code, _ = routes.gltf_exports(bin_dir, env, routes.packed(gltf, dst + '/glb'), dst + '/out')
			for k in sorted(set(of_text) | set(of_gltf)):
				if k not in of_gltf:
					twin.append(('glb_twin/' + k, 'only the export of the .gltf writes it'))
				elif k not in of_text:
					twin.append(('glb_twin/' + k, 'only the export of the .glb writes it'))
				elif of_text[k] != of_gltf[k]:
					twin.append(('glb_twin/' + k, 'the exports of the .gltf and of the .glb write it differently'))
			if text_code != gltf_code:
				twin.append(('glb_twin/exit', 'the export of the .gltf exits %s, of the .glb %s' % (text_code, gltf_code)))
		elif gltf:
			of_gltf, gltf_code, _ = routes.gltf_exports(bin_dir, env, gltf, dst + '/out')
		differ = routes.routes_differ(of_max, of_gltf) + twin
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
	ap.add_argument('--glb', action='store_true')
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
		for rel, count, differ in pool.map(one, [(bin_dir, graphics, env, work, n, rel, a.glb) for n, rel in enumerate(files)]):
			outputs += count
			if differ:
				unequal_files += 1
			for key, why in differ:
				kind = key.split('/')[0]
				by_kind[kind] = by_kind.get(kind, 0) + 1
				lines.append('%s: %s: %s' % (rel, key, why))
	summary = ['files: %d%s; outputs of the .max exporters: %d; files with an output the routes do not write alike: %d' % (len(files),
		' (each glTF as a .glb)' if a.glb else '', outputs, unequal_files)]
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
