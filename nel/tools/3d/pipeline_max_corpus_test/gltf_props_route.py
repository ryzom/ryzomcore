"""gltf_props_route.py: the same edit of a NeL node property on a .max file and on its saved glTF gives the same
outputs, or the glTF route refuses it by name. Driven by the property table: every row is tried, so a row added to
the table is covered.

The reference is what the exporters of the .max file write: every process (shapes with their default animations
and lightmap scene, skeleton, animation, skeleton weights, character LODs, vegetables, instance groups, collision,
PACS primitives; not the zones, which need the tile bank of their ecosystem). The glTF route is the converter
(pipeline_max_export_gltf), then mesh_export.

First the unedited file: what the two routes write of it is compared, kind by kind. An output they do not write
alike is told and left out of the judgement of the rows: it is a gap of the route, not of a property.

Then, for one node and every property of the table (pipeline_max_node_props keys):

  reference   the property is set on a copy of the .max file (pipeline_max_node_props set) and the copy is exported
              by the exporters of the .max file
  glTF        the glTF of the unedited .max file gets the same value in the nel_props of the node, and is exported

and the outcome is one of

  same        the export of the edited glTF writes what the reference writes, file for file, and fails where the
              reference fails
  partly      it fails with an error that names the property, writes every shape of the reference, and leaves out
              only other outputs (those the glTF holds as they were written at the conversion); every file it
              did write is the reference's
  refused     it fails with an error that names the property and leaves out a shape too; every file it did write
              is the reference's
  SILENT      anything else: a file that differs or is missing without that error. The test fails.

"partly" and "refused" are gaps that are said, not passes: the summary counts them apart.

A row the table says the glTF build reads from the node ("selects", "built") must come out as "same" or "partly",
and so must a row it says the shape process does not read ("no-shape-input"): a change of it leaves every shape as
it was, in both files. On a node whose shape the glTF holds whole (a water surface, a remanence, a flare) only the
switches that select the node ("selects") are read from it.

usage: gltf_props_route.py --bin <tools dir> --externals <dir of the externals> --graphics <graphics folder>
                           --max <file relative to it> --node <name> --work <scratch dir>
                           [--with <key>=<value>[,<key>=<value>...]] [--only <key>[,<key>...]] [--report <file>]

--with sets properties on the node before anything else (on a copy), for the rows that count only together with
another: the prefix of the animation tracks with the instance name.

The externals are put on PATH from <externals>/env_ryz.txt and the report tool is switched off, so a failing tool
never opens a window. Nothing is written into the graphics folder.
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys

KIND_OF_EXT = {'.shape': 'shape', '.veget': 'veget', '.clod': 'clod', '.cmb': 'cmb', '.swt': 'swt', '.pacs_prim': 'pacs_prim',
	'.skel': 'skel', '.lmscene': 'lmscene'}
SHAPE_KINDS = ('shape', 'shape_coarse')


def tool_env(externals):
	"""The environment the tools run in. The listing of the externals must be there: without it a tool would run
	with whatever libraries PATH happens to have."""
	listing = externals.rstrip('/\\') + '/env_ryz.txt'
	if not os.path.isfile(listing):
		raise SystemExit('the externals are not at %s (no env_ryz.txt there): give their folder with --externals' % externals)
	env = dict(os.environ)
	with open(listing, encoding='utf-8') as f:
		line = [l for l in f.read().splitlines() if l.startswith('PATH=')][0]
	path = line[len('PATH='):].replace(';%PATH%', '').replace('%PATH%', '')
	env['PATH'] = path + ';' + env.get('PATH', '')
	env['NL_REPORT_TOOL'] = '0'
	return env


def run(cmd, cwd, env):
	p = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, timeout=900)
	return p.returncode, (p.stdout + p.stderr).decode('utf-8', 'replace')


def digest(path):
	h = hashlib.sha256()
	with open(path, 'rb') as f:
		h.update(f.read())
	return h.hexdigest()


def files_of(folder):
	for d, dirs, names in os.walk(folder):
		dirs.sort()
		for name in sorted(names):
			if name == 'log.log' or name.startswith('nel_report_'):
				continue
			yield os.path.join(d, name), name


def is_ligo_brick(max_path):
	"""A ligo brick by the protocol of the ligo process, read from the name of the file as the zone library reads it
	(MAXZONE::ligoProtocol): zonematerial-<a>-<b>, zonetransition-<a>-<b>-<c>, zonespecial-<a>. The export of a .max
	file gives the instance group and collision tools their --ligo by it, and the converter takes the flow of a brick
	by it. A file of a ligo folder that is not named so is an ordinary scene to both."""
	tokens = os.path.splitext(os.path.basename(max_path.replace('\\', '/')))[0].split('-')
	return ((len(tokens) == 3 and tokens[0] == 'zonematerial') or (len(tokens) == 4 and tokens[0] == 'zonetransition')
		or (len(tokens) == 2 and tokens[0] == 'zonespecial'))


def max_exports(bin_dir, graphics, env, max_path, dst, ligo):
	"""What the exporters of a .max file write of it: {kind/name: hash}, the exit code of each tool, their output.
	ligo: the file is a ligo brick (is_ligo_brick)."""
	shutil.rmtree(dst, ignore_errors=True)
	kinds = ('shape', 'shape_coarse', 'shape_anim', 'lmscene', 'skel', 'anim', 'swt', 'clod', 'veget', 'ig', 'cmb', 'pacs_prim')
	for k in kinds:
		os.makedirs(dst + '/' + k)
	stem = os.path.splitext(os.path.basename(max_path))[0].lower()
	d = dst
	tools = [
		('shape', ['pipeline_max_export_shape', '--db', graphics, '--coarse-out', d + '/shape_coarse', '--anim-out', d + '/shape_anim',
			'--lm-scene', d + '/lmscene', max_path, d + '/shape']),
		('skel', ['pipeline_max_export_skel', max_path, d + '/skel/' + stem + '.skel']),
		('anim', ['pipeline_max_export_anim', max_path, d + '/anim/' + stem + '.anim']),
		('swt', ['pipeline_max_export_swt', max_path, d + '/swt/' + stem + '.swt']),
		('clod', ['pipeline_max_export_clod', '--db', graphics, max_path, d + '/clod']),
		('veget', ['pipeline_max_export_veget', '--db', graphics, max_path, d + '/veget']),
		('ig', ['pipeline_max_export_ig', '--db', graphics] + (['--ligo', d + '/ig', max_path] if ligo else [max_path, d + '/ig'])),
		('cmb', ['pipeline_max_export_cmb'] + (['--ligo'] if ligo else []) + ['--db', graphics, max_path, d + '/cmb']),
		('pacs_prim', ['pipeline_max_export_pacs_prim', max_path, d + '/pacs_prim/' + stem + '.pacs_prim']),
	]
	codes = {}
	text = ''
	for name, cmd in tools:
		code, out = run([bin_dir + '/' + cmd[0] + '.exe'] + cmd[1:], dst, env)
		codes[name] = code
		text += out
	res = {}
	for k in kinds:
		for full, name in files_of(dst + '/' + k):
			res[k + '/' + name.lower()] = digest(full)
	return res, codes, text


def convert(bin_dir, graphics, env, max_path, dst):
	os.makedirs(dst, exist_ok=True)
	code, out = run([bin_dir + '/pipeline_max_export_gltf.exe', '--db', graphics, max_path, dst], dst, env)
	gltf = [n for n in os.listdir(dst) if n.lower().endswith('.gltf')]
	return code, out, (dst + '/' + gltf[0] if gltf else None)


def gltf_exports(bin_dir, env, gltf, dst):
	"""What mesh_export writes of a converter's glTF: {kind/name: hash}, its exit code, its output. The zones are
	left out (the reference has none)."""
	shutil.rmtree(dst, ignore_errors=True)
	for sub in ('main', 'shape_coarse', 'ig', 'anim', 'shape_anim', 'zone'):
		os.makedirs(dst + '/' + sub)
	code, out = run([bin_dir + '/mesh_export.exe', '-d', dst + '/main', '--coarse-dst', dst + '/shape_coarse', '--ig-dst', dst + '/ig',
		'--anim-dst', dst + '/anim', '--shape-anim-dst', dst + '/shape_anim', '--zone-dst', dst + '/zone', gltf], dst, env)
	res = {}
	for full, name in files_of(dst + '/main'):
		kind = KIND_OF_EXT.get(os.path.splitext(name)[1].lower(), 'other')
		res[kind + '/' + name.lower()] = digest(full)
	for k in ('shape_coarse', 'ig', 'anim', 'shape_anim'):
		for full, name in files_of(dst + '/' + k):
			res[k + '/' + name.lower()] = digest(full)
	return res, code, out


def routes_differ(of_max, of_gltf):
	"""The outputs the two routes do not write alike: sorted keys, each with what differs."""
	out = []
	for k in sorted(set(of_max) | set(of_gltf)):
		if k not in of_gltf:
			out.append((k, 'only the .max exporters write it'))
		elif k not in of_max:
			out.append((k, 'only the glTF route writes it'))
		elif of_max[k] != of_gltf[k]:
			out.append((k, 'the two routes write it differently'))
	return out


def other_value(row, current, default):
	"""A value of the row's type that is neither the current one nor, where the type has a third, the default:
	(text for the .max tool, JSON value)."""
	kind = row['type']
	if kind == 'bool':
		v = not bool(current)
		return ('true' if v else 'false'), v
	if kind == 'int':
		v = int(current)
		for _ in range(4):
			v += 1
			if (row['min'] or row['max']) and v > row['max']:
				v = int(row['min'])
			if v != int(current) and v != int(default):
				break
		return str(v), v
	if kind == 'enum':
		n = row['items'] or 2
		v = (int(current) + 1) % n
		if v == int(default) and n > 2:
			v = (v + 1) % n
		return str(v), v
	if kind == 'float':
		v = float(current) * 0.5 + 1.25
		if (row['min'] or row['max']) and v > row['max']:
			v = row['min'] + (row['max'] - row['min']) * 0.25
		if v == float(default):
			v = v * 0.5 + 0.375
		return repr(v), v
	if kind == 'string':
		v = 'props_route_test' if current != 'props_route_test' else 'props_route_other'
		return v, v
	if kind == 'color':
		v = [10, 20, 30] if list(current)[:3] != [10, 20, 30] else [30, 20, 10]
		return ' '.join(str(c) for c in v), v
	if kind == 'list':
		v = ['props_route_no_such_node'] if list(current) != ['props_route_no_such_node'] else []
		return '|'.join(v), v
	raise ValueError(kind)


def default_value(row):
	text = row['default']
	kind = row['type']
	if kind == 'bool':
		return text == 'true'
	if kind in ('int', 'enum'):
		return int(text)
	if kind == 'float':
		return float(text)
	if kind == 'string':
		return json.loads(text) if text.startswith('"') else text
	if kind == 'color':
		return [int(c) for c in text.split()][:3]
	return []


def table_rows(bin_dir, work, env):
	code, out = run([bin_dir + '/pipeline_max_node_props.exe', 'keys'], work, env)
	rows = []
	for line in out.splitlines():
		p = line.split('\t')
		if len(p) == 7:
			rows.append({'key': p[0], 'type': p[1], 'default': p[2], 'min': float(p[3]), 'max': float(p[4]), 'items': int(p[5]),
				'built': p[6] in ('built', 'selects'), 'selects': p[6] == 'selects', 'shape_input': p[6] != 'no-shape-input'})
	return rows, out


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--bin', required=True)
	ap.add_argument('--externals', required=True)
	ap.add_argument('--graphics', required=True)
	ap.add_argument('--max', required=True)
	ap.add_argument('--node', required=True)
	ap.add_argument('--work', required=True)
	ap.add_argument('--with', dest='preset')
	ap.add_argument('--only')
	ap.add_argument('--report')
	a = ap.parse_args()
	a.bin = a.bin.replace('\\', '/').rstrip('/')
	a.graphics = a.graphics.replace('\\', '/').rstrip('/')
	env = tool_env(a.externals.replace('\\', '/'))
	# (one kind of separator in every path a tool is given)
	work = os.path.abspath(a.work).replace('\\', '/')
	shutil.rmtree(work, ignore_errors=True)
	os.makedirs(work)
	source = a.graphics + '/' + a.max
	ligo = is_ligo_brick(a.max)

	rows, out = table_rows(a.bin, work, env)
	if not rows:
		print('the table could not be read: ' + out[:300])
		return 2
	only = set(a.only.split(',')) if a.only else None

	# the rows that count only together with another: set on a copy, which is the file of this run from here on
	if a.preset:
		prepared = work + '/prepared/' + os.path.basename(source)
		os.makedirs(os.path.dirname(prepared))
		current = source
		for n, pair in enumerate(a.preset.split(',')):
			key, value = pair.split('=', 1)
			step = work + '/prepared/step%d_' % n + os.path.basename(source)
			code, out = run([a.bin + '/pipeline_max_node_props.exe', 'set', current, step, a.node, key, value], work, env)
			if code != 0:
				print('the .max file does not take %s: %s' % (pair, out.strip()[-300:]))
				return 2
			current = step
		shutil.copy2(current, prepared)
		source = prepared

	# the unedited file by both routes
	base_max, base_codes, _ = max_exports(a.bin, a.graphics, env, source, work + '/base_max', ligo)
	code, out, base_gltf = convert(a.bin, a.graphics, env, source, work + '/base')
	if not base_gltf:
		print('the converter writes no glTF of the unedited file (exit %s): %s' % (code, out[-400:]))
		return 2
	with open(base_gltf, encoding='utf-8') as f:
		base_doc = json.load(f)
	hits = [n for n in base_doc.get('nodes', []) if n.get('extras', {}).get('nel_name', n.get('name')) == a.node]
	if len(hits) != 1:
		print('%d nodes of the glTF are named %s' % (len(hits), a.node))
		return 2
	stored = hits[0].get('extras', {}).get('nel_props', {})
	# a shape the file holds whole, as the conversion made it
	whole = bool(hits[0].get('extras', {}).get('nel_shape_blob')) or hits[0].get('extras', {}).get('nel_shape_class') in ('water', 'remanence', 'flare')
	base_test, base_test_code, base_test_text = gltf_exports(a.bin, env, base_gltf, work + '/base_out')
	unequal = routes_differ(base_max, base_test)
	skip = set(k for k, why in unequal)
	lines = ['UNEDITED %s: %s' % (k, why) for k, why in unequal]
	# (the exporter of a kind the file has nothing of ends with a code of its own: the shape exporter's is the one
	# that says whether the export of the file fails)
	base_fails = (base_test_code != 0) != (base_codes['shape'] != 0)
	if base_fails:
		lines.append('UNEDITED: the exit codes differ (the shape exporter %s, the glTF route %s)' % (base_codes['shape'], base_test_code))

	counts = {'same': 0, 'partly': 0, 'refused': 0, 'SILENT': 0, 'not-set': 0}
	failed = False
	for n, row in enumerate(rows):
		key = row['key']
		if only and key not in only:
			continue
		default = default_value(row)
		current = stored.get(key, default)
		text, value = other_value(row, current, default)
		case = work + '/c%03d' % n
		os.makedirs(case)
		# the reference: the edit in the .max file, exported by the exporters of the .max file
		edited_max = case + '/' + os.path.basename(source)
		code, out = run([a.bin + '/pipeline_max_node_props.exe', 'set', source, edited_max, a.node, key, text], case, env)
		if code != 0:
			counts['not-set'] += 1
			lines.append('%-40s not-set   the .max file does not take it: %s' % (key, out.strip().splitlines()[-1][:160] if out.strip() else ''))
			shutil.rmtree(case, ignore_errors=True)
			continue
		ref, ref_codes, ref_text = max_exports(a.bin, a.graphics, env, edited_max, case + '/ref', ligo)
		# the same edit in the glTF of the unedited file
		os.makedirs(case + '/gltf')
		for name in os.listdir(os.path.dirname(base_gltf)):
			if not name.lower().endswith('.gltf'):
				shutil.copy2(os.path.join(os.path.dirname(base_gltf), name), case + '/gltf/' + name)
		with open(base_gltf, encoding='utf-8') as f:
			doc = json.load(f)
		node = [x for x in doc['nodes'] if x.get('extras', {}).get('nel_name', x.get('name')) == a.node][0]
		node.setdefault('extras', {}).setdefault('nel_props', {})[key] = value
		test_gltf = case + '/gltf/' + os.path.basename(base_gltf)
		with open(test_gltf, 'w', encoding='utf-8', newline='\n') as f:
			json.dump(doc, f, separators=(',', ':'))
		test, test_code, test_text = gltf_exports(a.bin, env, test_gltf, case + '/test_out')

		changed = ref != base_max
		wrong = sorted(k for k in test if k not in skip and ref.get(k) != test[k])
		missing = sorted(k for k in ref if k not in test and k not in skip)
		named = any(l.startswith('ERROR') and ("'" + key + "'") in l for l in test_text.splitlines())
		# the reference fails where it did not fail on the unedited file
		ref_fails = ref_codes['shape'] != 0 and base_codes['shape'] == 0
		test_fails = test_code != 0 and base_test_code == 0
		if not wrong and not missing and test_fails == ref_fails:
			outcome = 'same'
			note = ('the outputs change' if changed else 'no output depends on it here') + ('; both exports fail on it' if ref_fails else '')
		elif test_code != 0 and named and not wrong:
			# (also where the export of the unedited glTF fails already, for a reason of its own: a preset whose
			# numbers the builder does not take)
			shapes = [k for k in missing if k.split('/')[0] in SHAPE_KINDS]
			outcome = 'refused' if shapes else 'partly'
			note = 'not written: %s%s' % (', '.join(missing[:4]), '' if changed else '; no output depends on it here')
		else:
			outcome = 'SILENT'
			note = 'exit %s (the reference fails: %s), error names the property: %s, differing: %s, missing: %s' % (
				test_code, ref_fails, named, wrong[:3], missing[:3])
		if (row['selects'] if whole else row['built']) and outcome not in ('same', 'partly'):
			note += ' (THE TABLE SAYS THE BUILD READS IT)'
			failed = True
		if not row['shape_input'] and outcome == 'refused':
			note += ' (THE TABLE SAYS THE SHAPE PROCESS DOES NOT READ IT)'
			failed = True
		if outcome == 'SILENT':
			failed = True
		counts[outcome] += 1
		lines.append('%-40s %-9s %s = %s; %s' % (key, outcome, key, text, note))
		shutil.rmtree(case, ignore_errors=True)

	summary = '%s, node %s%s: %d rows: same %d, partly %d, refused %d, not taken by the .max file %d, SILENT %d; unedited: %d outputs the routes do not write alike' % (
		a.max, a.node, (' with ' + a.preset) if a.preset else '', sum(counts.values()), counts['same'], counts['partly'], counts['refused'],
		counts['not-set'], counts['SILENT'], len(unequal) + (1 if base_fails else 0))
	gaps = 'gaps that are said (partly or refused): %d' % (counts['partly'] + counts['refused'])
	verdict = 'FAILED' if failed else ('OK' if not unequal and not base_fails else 'OK for the rows; the routes differ on the unedited file')
	text = '\n'.join(lines + [summary, gaps, verdict])
	if a.report:
		with open(a.report, 'w', encoding='utf-8', newline='\n') as f:
			f.write(text + '\n')
	print(summary)
	print(gaps)
	print(verdict)
	return 1 if failed else 0


if __name__ == '__main__':
	sys.exit(main())
