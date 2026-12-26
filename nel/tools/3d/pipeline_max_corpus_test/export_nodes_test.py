#!/usr/bin/env python3
"""The nodes an export tool takes, and the run of one that does not write a node it takes.

  export_nodes_test.py --bin <dir> --scratch <dir> [--graphics <dir>]

A tool takes the nodes the export script of its process gives the reference plugin, by the same test. A node it takes and
does not write fails the run: exit code 1, once the files of the other nodes are written, with an error line that names
the node.
Each case runs a tool on a file at the frame the pipeline exports it at (<tool> --frame 0 --db <graphics> <file> <folder>:
the shape tool without the folders of the coarse meshes and the animations the pipeline gives it), after node properties
are set on a copy (pipeline_max_node_props), and checks the exit code, the lines and the files written:

  clod   landscape/microveget/primes_racines/pr_web.max with its helper Dummy01 flagged as a character LOD: the
         clodbank script takes the nodes of the geometry, so the tool takes no node and says nothing of Dummy01.
  clod   stuff/lod_actors/lod_fauna/tr_mo_sagass_lod.max: its one node flagged as a character LOD has no skinning,
         which the reference plugin refuses as well; nothing is written.
  clod   stuff/lod_actors/lod_fauna/tr_mo_sagass_selle_lod.max with Bip01 flagged as a character LOD as well: the
         character LOD of the skinned node is written, Bip01, which has no skinning, is not.
  veget  landscape/microveget/primes_racines/pr_web.max with its helper Dummy01 flagged as a vegetable: the veget
         script takes the nodes of the geometry, so the vegetable Pr_Web is written and nothing is said of Dummy01.
  veget  stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max with its two meshes flagged as vegetables:
         FY_S2_palmtreeA_X is written, FY_S2_palmtree_A, whose three materials give three render passes, is not, as
         the reference plugin refuses it.
  shape  sfx/meshtoparticle/papillona.max with PapillonA01 flagged as a remanence: its object is a mesh, not the
         curve a remanence is built of, which the reference plugin refuses as well; the shape of PapillonA02 is
         written, that of PapillonA01 is not.
  cmb    landscape/microveget/primes_racines/pr_web.max with the mesh Pr_Web and the helper Dummy01 flagged as
         collision meshes: the collision script takes the nodes of the geometry, so the collision mesh of Pr_Web is
         written and nothing is said of Dummy01.
  cmb    interfaces/r2_wk/road_flag.max with Box01, a Boolean object, flagged as a collision mesh: the collision
         export does not read a Boolean object (the reference plugin does), so the collision mesh of its group is
         written without it.

The files are files of the graphics folder (--graphics, which the ctest gate gives from the CMake cache variable
NEL_CORPUS_GRAPHICS; run without it, the default of corpus_folders.py): without one the test is skipped (exit 77). The copies and the outputs go under --scratch.
"""

import argparse
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the default of the graphics folder and the skip lines
import workspace  # the frame the build exports at

SKIP_CODE = 77

# tool, file (relative to the graphics folder), the node properties set on a copy first ((node, key, value), ...), the
# exit code expected, a part of a line the output must have (None: no line starts with ERROR), a text no line of the
# output may hold (None: none), the files expected in the output folder
CASES = [
	('clod', 'landscape/microveget/primes_racines/pr_web.max', (('Dummy01', 'lod.character', '1'), ), 0, None, 'Dummy01', []),
	('clod', 'stuff/lod_actors/lod_fauna/tr_mo_sagass_lod.max', (), 1, "ERROR: clod 'TR_MO_sagass_selle' has no skinning", None, []),
	('clod', 'stuff/lod_actors/lod_fauna/tr_mo_sagass_selle_lod.max', (('Bip01', 'lod.character', '1'), ), 1,
	    "ERROR: clod 'Bip01' has no skinning", None, ['TR_MO_sagass_selle.clod']),
	('veget', 'landscape/microveget/primes_racines/pr_web.max', (('Dummy01', 'vegetable.enabled', '1'), ), 0, None, 'Dummy01',
	    ['Pr_Web.veget']),
	('veget', 'stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max',
	    (('FY_S2_palmtree_A', 'vegetable.enabled', '1'), ('FY_S2_palmtreeA_X', 'vegetable.enabled', '1')), 1,
	    "ERROR: veget 'FY_S2_palmtree_A' must have exactly 1 render pass", None, ['FY_S2_palmtreeA_X.veget']),
	('shape', 'sfx/meshtoparticle/papillona.max', (('PapillonA01', 'remanence.enabled', '1'), ), 1,
	    "ERROR: node 'PapillonA01': its shape is not built: its remanence is not built", None, ['papillona02.shape']),
	('cmb', 'landscape/microveget/primes_racines/pr_web.max', (('Pr_Web', 'collision.mesh', '1'), ('Dummy01', 'collision.mesh', '1')), 0,
	    None, 'Dummy01', ['unknown_ig.cmb']),
	('cmb', 'interfaces/r2_wk/road_flag.max', (('Box01', 'collision.mesh', '1'), ), 1,
	    "ERROR: collision node 'Box01': its mesh is not read", None, ['unknown_ig.cmb']),
]


def program(folder, name):
	path = os.path.join(folder, name)
	return path + '.exe' if os.name == 'nt' else path


def run(cmd, cwd):
	try:
		r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, errors='replace', timeout=600)
	except subprocess.TimeoutExpired:
		return None, 'TIMEOUT'
	return r.returncode, r.stdout + r.stderr


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--scratch', required=True)
	ap.add_argument('--graphics', default=corpus_folders.DEFAULT_GRAPHICS, help='the graphics folder (default: %(default)s)')
	args = ap.parse_args()
	skip = corpus_folders.skip_missing_folders([(args.graphics, '--graphics')])
	if skip:
		print(skip)
		return SKIP_CODE
	# the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
	args.bin, args.scratch = os.path.normpath(args.bin), os.path.normpath(args.scratch)
	graphics = os.path.normpath(args.graphics)

	fails = []
	ran = 0
	for index, (tool, rel, props, code_expected, line, absent, expected) in enumerate(CASES):
		name = '%s %s' % (tool, os.path.basename(rel))
		if props:
			name += ' (%s)' % ', '.join('%s %s %s' % p for p in props)
		source = os.path.normpath(os.path.join(graphics, rel)) if graphics else ''
		if not source or not os.path.isfile(source):
			print('skip %s: not in the graphics folder' % name)
			continue
		tools = [program(args.bin, 'pipeline_max_export_' + tool)] + ([program(args.bin, 'pipeline_max_node_props')] if props else [])
		missing = [t for t in tools if not os.path.isfile(t)]
		if missing:
			print('skip %s: %s not built' % (name, ', '.join(missing)))
			continue
		ran += 1
		work = os.path.join(args.scratch, 'case%d' % index)
		shutil.rmtree(work, ignore_errors=True)
		out = os.path.join(work, 'out')
		os.makedirs(out)
		# the properties on a copy, one after the other
		problem = None
		for step, (node, key, value) in enumerate(props):
			edited = os.path.join(work, 'edit%d.max' % step)
			code, text = run([program(args.bin, 'pipeline_max_node_props'), 'set', source, edited, node, key, value], work)
			if code != 0:
				problem = 'pipeline_max_node_props set %s %s %s: exit %s: %s' % (node, key, value, code, text.strip()[-300:])
				break
			source = edited
		if not problem:
			code, text = run([tools[0]] + list(workspace.BUILD_FRAME) + ['--db', graphics, source, out], work)
			written = sorted(os.listdir(out))
			errors = [l for l in text.splitlines() if l.strip().startswith('ERROR')]
			if code != code_expected:
				problem = 'exit %s, not %d' % (code, code_expected)
			elif line is not None and line not in text:
				problem = 'no line "%s"' % line
			elif line is None and errors:
				problem = 'an error line: %s' % errors[0]
			elif absent is not None and absent in text:
				problem = 'a line names %s' % absent
			elif written != sorted(expected):
				problem = 'written %s, not %s' % (written, sorted(expected))
			if problem:
				problem += '\n' + text.strip()[-800:]
		print('%s %s%s' % ('ok  ' if not problem else 'FAIL', name, (': ' + problem) if problem else ''))
		if problem:
			fails.append(name)
		else:
			shutil.rmtree(work, ignore_errors=True)

	if not ran:
		print('SKIP: no case ran: the tools are not built in %s (--bin), or their files are not in %s (%s)'
		      % (args.bin, graphics, corpus_folders.given_by('--graphics')))
		return SKIP_CODE
	print('%d of %d cases failed' % (len(fails), ran))
	return 1 if fails else 0


if __name__ == '__main__':
	sys.exit(main())
