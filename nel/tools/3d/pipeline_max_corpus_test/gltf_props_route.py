"""gltf_props_route.py: the same edit of a NeL node property on a .max file and on its saved glTF gives the same
outputs, or the glTF route refuses it by name. Driven by the property table: every row is tried, so a row added to
the table is covered.

The reference is what the exporters of the .max file write: every process (shapes with their default animations
and lightmap scene, skeleton, animation, skeleton weights, character LODs, vegetables, instance groups, collision,
PACS primitives; not the zones, which need the tile bank of their ecosystem). The glTF route is the converter
(pipeline_max_export_gltf), then mesh_export.

The frame and the outputs this check covers: one file, every tool at the time the file was saved at (no --frame), as
the export plugin reads a scene that is open in the modelling program; the outputs by their names in small letters, the default animations of the shape process
among them. gltf_corpus.py covers the whole corpus at frame 0 (or with --file-time at the time of each file), the
zones too and the default animations not, with the names as written.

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

With --editor the two edits are made by the Material Editor instead, as its Node page makes them: the editor runs
without a window over a script (open, select-node, try-node-prop, save) on a copy of the .max file and on a copy of
the glTF of the unedited file, in a project of its own under the work folder (the editor opens the files of the
project it is started for), and the two saved files are exported and compared as above. So the same edit made
through the editor on a .max file and on its glTF gives the same outputs, or the export of the glTF says what it
leaves out. The editor is first asked, without saving, which rows it takes on the node in each file (every row in
one run, one after another); then each row is edited alone on fresh copies, and must be stored (the answer line
"node-prop: <key>: stored") and change each saved copy:

  not-set     neither file takes the row on this node when it is asked (the export does not read it on a node of
              that kind, or a .max file does not store it)
  not-edited  the edit of the row alone is refused or changes nothing in both files: it was taken when asked, after
              the rows before it. Said and counted apart, as not-set
  DIFFERS     the editor takes or stores the row on the node in one of the two files and not in the other. The test
              fails.
  NOT-SAVED   the edit is stored in both files and a saved copy is its source unchanged. The test fails.

With --glb the glTF of the unedited file is packed into a .glb (glb_pack.py: the .bin as its binary chunk, in a folder
of its own without the .bin), and every glTF of the test is that .glb: the edit of the tool writes its JSON chunk again
with the binary chunk as it was, the editor opens and saves the .glb. So a .glb of the converter takes the route of
its .gltf, with the same outcomes.

usage: gltf_props_route.py --bin <tools dir> --externals <dir of the externals> --graphics <graphics folder>
                           --max <file relative to it> --node <name> --work <scratch dir>
                           [--with <key>=<value>[,<key>=<value>...]] [--only <key>[,<key>...]] [--report <file>]
                           [--editor <nl_material_editor executable>] [--glb] [-j N]

--with sets properties on the node before anything else (on a copy), for the rows that count only together with
another: the prefix of the animation tracks with the instance name.

A run works in a folder of its own under the work folder, run<process id> (emptied at the start should one of that
name be left), and touches nothing else there: two runs given one work folder do not meet. The rows run in a pool of
-j jobs (default: the processors less two), each in a folder of its own under the folder of the run, its steps one
after the other; their lines and counts come in the order of the table.

The externals are put on PATH from <externals>/env_ryz.txt and the report tool is switched off, so a failing tool
never opens a window. Nothing is written into the graphics folder.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glb_pack
import anim_corpus, clod_corpus, cmb_corpus, gltf_corpus, ig_corpus, ligo_ig_corpus, pacs_prim_corpus  # the command lines
import shape_corpus, skel_corpus, swt_corpus, veget_corpus  # the command lines
import zone_corpus  # the ligo bricks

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


def run_folder(work, pid):
	"""The folder a run works in: one named after its process under the work folder, so that two runs given one work
	folder do not empty or write each other's (the settings files of the editor runs among them)."""
	return work.rstrip('/') + '/run%d' % pid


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


def max_exports(bin_dir, graphics, env, max_path, dst, ligo):
	"""What the exporters of a .max file write of it: {kind/name: hash}, the exit code of each tool, their output.
	ligo: the file is a ligo brick (zone_corpus.is_ligo_brick: the export gives the instance group and collision
	tools their --ligo by it)."""
	shutil.rmtree(dst, ignore_errors=True)
	kinds = ('shape', 'shape_coarse', 'shape_anim', 'lmscene', 'skel', 'anim', 'swt', 'clod', 'veget', 'ig', 'cmb', 'pacs_prim')
	for k in kinds:
		os.makedirs(dst + '/' + k)
	stem = os.path.splitext(os.path.basename(max_path))[0].lower()
	d = dst

	def tool(kind):
		return bin_dir + '/pipeline_max_export_' + kind + '.exe'

	# (the command lines of the gates, at the time of the file: no frame)
	at_file_time = ()
	tools = [
		('shape', shape_corpus.export_command(tool('shape'), graphics, max_path, d + '/shape', d + '/shape_coarse', d + '/shape_anim',
			d + '/lmscene', at_file_time)),
		('skel', skel_corpus.export_command(tool('skel'), max_path, d + '/skel/' + stem + '.skel', at_file_time)),
		('anim', anim_corpus.export_command(tool('anim'), max_path, d + '/anim/' + stem + '.anim')),
		('swt', swt_corpus.export_command(tool('swt'), max_path, d + '/swt/' + stem + '.swt')),
		('clod', clod_corpus.export_command(tool('clod'), graphics, max_path, d + '/clod', at_file_time)),
		('veget', veget_corpus.export_command(tool('veget'), graphics, max_path, d + '/veget', at_file_time)),
		('ig', (ligo_ig_corpus if ligo else ig_corpus).export_command(tool('ig'), graphics, max_path, d + '/ig', at_file_time)),
		('cmb', cmb_corpus.export_command(tool('cmb'), graphics, max_path, d + '/cmb', ligo, at_file_time)),
		('pacs_prim', pacs_prim_corpus.export_command(tool('pacs_prim'), max_path, d + '/pacs_prim/' + stem + '.pacs_prim', at_file_time)),
	]
	codes = {}
	text = ''
	for name, cmd in tools:
		code, out = run(cmd, dst, env)
		codes[name] = code
		text += out
	res = {}
	for k in kinds:
		for full, name in files_of(dst + '/' + k):
			res[k + '/' + name.lower()] = digest(full)
	return res, codes, text


def convert(bin_dir, graphics, env, max_path, dst):
	os.makedirs(dst, exist_ok=True)
	code, out = run(gltf_corpus.gltf_command(bin_dir + '/pipeline_max_export_gltf.exe', graphics, max_path, dst, file_time=True), dst, env)
	gltf = [n for n in os.listdir(dst) if n.lower().endswith('.gltf')]
	return code, out, (dst + '/' + gltf[0] if gltf else None)


def packed(gltf, dst):
	"""The .glb of a converter's glTF, in a folder of its own (dst), without the .bin beside it; its path."""
	os.makedirs(dst, exist_ok=True)
	return glb_pack.pack(gltf, dst + '/' + os.path.splitext(os.path.basename(gltf))[0] + '.glb')


def gltf_json_text(path):
	"""The JSON text of a glTF: the file of a .gltf, the JSON chunk of a .glb (told by its bytes)."""
	with open(path, 'rb') as f:
		data = f.read()
	return glb_pack.json_text(data) if data[:4] == b'glTF' else data.decode('utf-8')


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


def editor_env(externals, env, work):
	"""The environment the editor runs in: the externals with Qt, the platform of Qt that shows no window, and folders
	of its own under the work folder for what it keeps of a user."""
	root = externals.rstrip('/\\')
	listing = root + '/env_ryz_qt6.txt'
	if not os.path.isfile(listing):
		raise SystemExit('the externals with Qt are not at %s (no env_ryz_qt6.txt there): give their folder with --externals' % externals)
	e = dict(env)
	with open(listing, encoding='utf-8') as f:
		line = [l for l in f.read().splitlines() if l.startswith('PATH=')][0]
	e['PATH'] = line[len('PATH='):].replace(';%PATH%', '').replace('%PATH%', '') + ';' + e.get('PATH', '')
	e['QT_PLUGIN_PATH'] = root + '/qt6/plugins'
	e['QT_QPA_PLATFORM'] = 'offscreen'
	e['NL_MTLED_USER_DIR'] = work + '/editor_user'
	e['NEL_CTRL_REGISTRY'] = work + '/editor_registry'
	return e


def editor_run(editor, root, env, work, name, commands):
	"""Runs the editor once, without a window, over the commands of a script: its exit code and its lines."""
	script = work + '/' + name + '.script'
	with open(script, 'w', encoding='utf-8', newline='\n') as f:
		f.write('\n'.join(commands + ['quit']) + '\n')
	p = subprocess.run([editor, '--offscreen', '--root=' + root, '--settings=' + work + '/' + name + '.ini', '--script=' + script],
		cwd=work, env=env, capture_output=True, timeout=7200)
	return p.returncode, (p.stdout + p.stderr).decode('utf-8', 'replace').splitlines()


def editor_answers(lines):
	"""What the editor answered to each try-node-prop command: {key: (state, why)}, the state stored, unchanged (taken,
	and the node had the value) or refused."""
	res = {}
	for l in lines:
		if not l.startswith('node-prop: '):
			continue
		key, _, answer = l[len('node-prop: '):].partition(': ')
		state, _, why = answer.partition(': ')
		res[key] = (state, why)
	return res


def same_bytes(a, b):
	with open(a, 'rb') as f:
		x = f.read()
	with open(b, 'rb') as f:
		return x == f.read()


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
	ap.add_argument('--editor')
	ap.add_argument('--glb', action='store_true')
	ap.add_argument('-j', '--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
	a = ap.parse_args()
	a.bin = a.bin.replace('\\', '/').rstrip('/')
	a.graphics = a.graphics.replace('\\', '/').rstrip('/')
	env = tool_env(a.externals.replace('\\', '/'))
	# (one kind of separator in every path a tool is given); the folder of this run's own (run_folder), emptied should
	# one of its name be left
	work = run_folder(os.path.abspath(a.work).replace('\\', '/'), os.getpid())
	shutil.rmtree(work, ignore_errors=True)
	os.makedirs(work)
	print('the folder of this run: ' + work)
	source = a.graphics + '/' + a.max
	ligo = zone_corpus.is_ligo_brick(a.max)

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
	if a.glb:
		base_gltf = packed(base_gltf, work + '/base_glb')
	base_doc = json.loads(gltf_json_text(base_gltf))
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

	counts = {'same': 0, 'partly': 0, 'refused': 0, 'SILENT': 0, 'not-set': 0, 'DIFFERS': 0, 'not-edited': 0, 'NOT-SAVED': 0}
	failed = False

	def gltf_copy(dst, whole_file):
		"""The glTF of the unedited file with what it names beside it, in a folder of its own; the path of the copy
		(whole_file: the glTF too, else it is left for the caller to write)."""
		os.makedirs(dst)
		for name in os.listdir(os.path.dirname(base_gltf)):
			if whole_file or name != os.path.basename(base_gltf):
				shutil.copy2(os.path.join(os.path.dirname(base_gltf), name), dst + '/' + name)
		return dst + '/' + os.path.basename(base_gltf)

	# With the editor: which rows it takes on the node in each of the two files, asked without saving; then every
	# edit made and saved by it on copies of their own, in one run of the editor per kind of file, with what it answered
	# to each edit there
	by_editor = {}
	edited = {'max': {}, 'gltf': {}}
	if a.editor:
		editor = a.editor.replace('\\', '/')
		editor_environment = editor_env(a.externals.replace('\\', '/'), env, work)
		# a project for the copies: a root with the folder that marks it, and its graphics folder with the
		# configuration of the real one when it has one
		project = work + '/project'
		cases = project + '/graphics'
		os.makedirs(project + '/.nel')
		os.makedirs(cases)
		if os.path.isfile(a.graphics + '/nel.cfg'):
			shutil.copy2(a.graphics + '/nel.cfg', cases + '/nel.cfg')
		wanted = []
		for n, row in enumerate(rows):
			if only and row['key'] not in only:
				continue
			default = default_value(row)
			text, value = other_value(row, stored.get(row['key'], default), default)
			wanted.append((n, row['key'], 'try-node-prop %s %s' % (row['key'], json.dumps(value))))
		os.makedirs(cases + '/ask')
		ask_max = cases + '/ask/' + os.path.basename(source)
		shutil.copy2(source, ask_max)
		ask_gltf = gltf_copy(cases + '/ask/gltf', True)
		asked = {}
		for kind, path in (('max', ask_max), ('gltf', ask_gltf)):
			code, out = editor_run(editor, project, editor_environment, work, 'ask_' + kind,
				['open ' + path, 'wait-loaded', 'select-node ' + a.node] + [command for n, key, command in wanted])
			if code != 0:
				print('the editor does not run over the node in %s (exit %s): %s' % (path, code, ' | '.join(out[-6:])[:600]))
				return 2
			asked[kind] = editor_answers(out)
			unanswered = [key for n, key, command in wanted if key not in asked[kind]]
			if unanswered:
				print('the editor gave no answer for %d rows in %s (%s): %s' % (len(unanswered), path, ', '.join(unanswered[:4]), ' | '.join(out[-6:])[:600]))
				return 2
		shutil.rmtree(cases + '/ask', ignore_errors=True)
		scripts = {'max': [], 'gltf': []}
		for n, key, command in wanted:
			# (taken when asked: stored, or the node had the value after the rows before it)
			why_max, why_gltf = [None if state in ('stored', 'unchanged') else (why or state)
				for state, why in (asked[kind].get(key, ('missing', 'the editor gave no answer')) for kind in ('max', 'gltf'))]
			if why_max is not None or why_gltf is not None:
				by_editor[key] = (why_max, why_gltf)
				continue
			case = cases + '/c%03d' % n
			os.makedirs(case)
			shutil.copy2(source, case + '/' + os.path.basename(source))
			scripts['max'] += ['open ' + case + '/' + os.path.basename(source), 'wait-loaded', 'select-node ' + a.node, command, 'save']
			scripts['gltf'] += ['open ' + gltf_copy(case + '/gltf', True), 'wait-loaded', 'select-node ' + a.node, command, 'save']
			by_editor[key] = (None, None)
		for kind in ('max', 'gltf'):
			code, out = editor_run(editor, project, editor_environment, work, 'edit_' + kind, scripts[kind])
			if code != 0:
				print('the editor does not save the edits of the %s file (exit %s): %s' % (kind, code, ' | '.join(out[-6:])[:600]))
				return 2
			edited[kind] = editor_answers(out)
			unanswered = [key for key in by_editor if by_editor[key] == (None, None) and key not in edited[kind]]
			if unanswered:
				print('the editor gave no answer for %d edits of the %s file (%s): %s' % (len(unanswered), kind, ', '.join(unanswered[:4]), ' | '.join(out[-6:])[:600]))
				return 2

	def try_row(n, row):
		"""The outcome of a row of the table: (the count it goes to, its line, whether it fails the test). A row works in
		a folder of its own (c<n>) and reads only what is made before the rows, so rows run side by side; its own
		steps need each other and run one after the other."""
		key = row['key']
		default = default_value(row)
		current = stored.get(key, default)
		text, value = other_value(row, current, default)
		case = (work + '/project/graphics' if a.editor else work) + '/c%03d' % n
		edited_max = case + '/' + os.path.basename(source)
		test_gltf = case + '/gltf/' + os.path.basename(base_gltf)
		if a.editor:
			# the two edits as the editor made and saved them
			why_max, why_gltf = by_editor[key]
			if why_max is not None and why_gltf is not None:
				return 'not-set', '%-40s not-set   neither file takes it on this node: %s' % (key, why_max[:160]), False
			if why_max is not None or why_gltf is not None:
				return 'DIFFERS', '%-40s DIFFERS   the editor %s' % (key, ('takes it in the glTF and not in the .max file: ' + why_max[:200]) if why_max is not None
					else ('takes it in the .max file and not in the glTF: ' + why_gltf[:200])), True
			# the edit of the row alone: stored in both files, and each saved copy changed by it
			state_max, state_gltf = [edited[kind].get(key, ('missing', 'the editor gave no answer')) for kind in ('max', 'gltf')]
			if state_max[0] != 'stored' and state_gltf[0] != 'stored':
				shutil.rmtree(case, ignore_errors=True)
				return 'not-edited', '%-40s not-edited the edit of its own is %s in the .max file (%s) and %s in the glTF (%s)' % (key, state_max[0], state_max[1][:120],
					state_gltf[0], state_gltf[1][:120]), False
			if state_max[0] != 'stored' or state_gltf[0] != 'stored':
				shutil.rmtree(case, ignore_errors=True)
				return 'DIFFERS', '%-40s DIFFERS   the edit of its own is stored in the %s only; in the other it is %s: %s' % (key,
					'glTF' if state_max[0] != 'stored' else '.max file', (state_max if state_max[0] != 'stored' else state_gltf)[0],
					(state_max if state_max[0] != 'stored' else state_gltf)[1][:200]), True
			unsaved = [what for what, saved, was in (('.max file', edited_max, source), ('glTF', test_gltf, base_gltf)) if same_bytes(saved, was)]
			if unsaved:
				shutil.rmtree(case, ignore_errors=True)
				return 'NOT-SAVED', '%-40s NOT-SAVED the edit is stored, and the saved %s is its source unchanged' % (key, ' and the saved '.join(unsaved)), True
		else:
			os.makedirs(case)
			# the reference: the edit in the .max file, exported by the exporters of the .max file
			code, out = run([a.bin + '/pipeline_max_node_props.exe', 'set', source, edited_max, a.node, key, text], case, env)
			if code != 0:
				shutil.rmtree(case, ignore_errors=True)
				return 'not-set', '%-40s not-set   the .max file does not take it: %s' % (key, out.strip().splitlines()[-1][:160] if out.strip() else ''), False
			# the same edit in the glTF of the unedited file
			gltf_copy(case + '/gltf', False)
			doc = json.loads(gltf_json_text(base_gltf))
			node = [x for x in doc['nodes'] if x.get('extras', {}).get('nel_name', x.get('name')) == a.node][0]
			node.setdefault('extras', {}).setdefault('nel_props', {})[key] = value
			if a.glb:
				# the JSON chunk written again, the binary chunk as it was
				with open(base_gltf, 'rb') as f:
					container = f.read()
				with open(test_gltf, 'wb') as f:
					f.write(glb_pack.with_json(container, json.dumps(doc, separators=(',', ':'))))
			else:
				with open(test_gltf, 'w', encoding='utf-8', newline='\n') as f:
					json.dump(doc, f, separators=(',', ':'))
		ref, ref_codes, ref_text = max_exports(a.bin, a.graphics, env, edited_max, case + '/ref', ligo)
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
		fails = outcome == 'SILENT'
		if (row['selects'] if whole else row['built']) and outcome not in ('same', 'partly'):
			note += ' (THE TABLE SAYS THE BUILD READS IT)'
			fails = True
		if not row['shape_input'] and outcome == 'refused':
			note += ' (THE TABLE SAYS THE SHAPE PROCESS DOES NOT READ IT)'
			fails = True
		shutil.rmtree(case, ignore_errors=True)
		return outcome, '%-40s %-9s %s = %s; %s' % (key, outcome, key, text, note), fails

	# the rows in a pool of -j jobs; their lines and counts in the order of the table
	todo = [(n, row) for n, row in enumerate(rows) if not only or row['key'] in only]
	with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
		for outcome, line, fails in ex.map(lambda item: try_row(*item), todo):
			counts[outcome] += 1
			lines.append(line)
			failed = failed or fails

	summary = '%s%s, node %s%s: %d rows: same %d, partly %d, refused %d, not taken by the .max file %d, SILENT %d; unedited: %d outputs the routes do not write alike' % (
		a.max, ' (its glTF as a .glb)' if a.glb else '', a.node, (' with ' + a.preset) if a.preset else '', sum(counts.values()), counts['same'], counts['partly'], counts['refused'],
		counts['not-set'], counts['SILENT'], len(unequal) + (1 if base_fails else 0))
	if a.editor:
		summary += ('; edited by the editor: DIFFERS %d (taken or stored in one file and not in the other), not-edited %d (the edit of its own '
			'stored in neither file), NOT-SAVED %d (a saved copy that is its source)') % (counts['DIFFERS'], counts['not-edited'], counts['NOT-SAVED'])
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
