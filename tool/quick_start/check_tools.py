
# Checks the Qt tools of the tools build of this root (nl_material_editor, nl_panoply_preview and the others):
# the tools target is configured with exactly one Qt, the one the configuration chooses (the first of
# Toolchain/Native/Qt that the externals have: Qt 6, else Qt 5), its configured tree builds the NeL Material Editor
# with that Qt, and the tools terminal (cmd_tools.bat) finds every module they load at run time in the build
# output, the externals and the system, with nothing copied: the Qt libraries of that one Qt, the plugins it loads
# (platform, style, image formats, and for Qt 6 the TLS backend of Qt Network), and the modules the editors load by
# name (the NeL drivers, the object viewer widget of the Georges editor). A program, a module or a folder of
# QT_PLUGIN_PATH of another Qt fails. Run it with the Python of the externals after configuring and building the
# tools:
#   "%RC_PYTHON3_DIR%\python" "%RC_CODE_DIR%\tool\quick_start\check_tools.py" [--debug]
# --debug checks cmd_tools_debug.bat and the Debug build. Prints what it checked; exit code 1 when a check fails.
# Nothing is started: the modules are resolved from their import tables the way the Windows loader searches.

import sys, os, re, struct
sys.path.append(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))

from quick_start.common import *
from quick_start.find_external import *

Debug = "--debug" in sys.argv[1:]
Failures = []

def Fail(text):
	Failures.append(text)
	print("FAILED: " + text)

def Ok(text):
	print("ok: " + text)

# *** the environment of a terminal, from its batch files ***

def ExpandBatch(text, env):
	return re.sub(r"%([A-Za-z0-9_]+)%", lambda m: env.get(m.group(1).upper(), ""), text)

# The variables and the directory a batch file leaves: its "set" and "cd /d" lines in order. Nothing else
# runs (call, subst, dir, cmd), so %PATH% is only what the batch files add.
def ApplyBatch(file, env):
	cwd = None
	fi = open(file, "r", errors="replace")
	for line in fi:
		line = line.strip()
		low = line.lower()
		if low.startswith("set ") and not low.startswith("set /"):
			body = line[4:].strip()
			if body.startswith('"') and body.endswith('"'):
				body = body[1:-1]
			if "=" in body:
				name, value = body.split("=", 1)
				env[name.upper()] = ExpandBatch(value, env)
		elif low.startswith("cd /d "):
			cwd = ExpandBatch(line[6:].strip().strip('"'), env)
	fi.close()
	return cwd

def SplitPath(value):
	res = []
	for dir in value.split(os.pathsep):
		dir = dir.strip().strip('"')
		if dir:
			res += [ os.path.normpath(dir) ]
	return res

# *** the imports of a module ***

# The machine of a PE file and the names of the modules it imports, delay-loaded ones included
def ReadImports(path):
	fi = open(path, "rb")
	data = fi.read()
	fi.close()
	if data[0:2] != b"MZ":
		raise ValueError("not a PE file")
	pe = struct.unpack_from("<I", data, 0x3C)[0]
	if data[pe:pe + 4] != b"PE\0\0":
		raise ValueError("not a PE file")
	machine, sectionCount = struct.unpack_from("<HH", data, pe + 4)
	optionalSize = struct.unpack_from("<H", data, pe + 20)[0]
	optional = pe + 24
	magic = struct.unpack_from("<H", data, optional)[0]
	if magic == 0x20B:
		imageBase = struct.unpack_from("<Q", data, optional + 24)[0]
		directories = optional + 112
	else:
		imageBase = struct.unpack_from("<I", data, optional + 28)[0]
		directories = optional + 96
	directoryCount = struct.unpack_from("<I", data, directories - 4)[0]
	sections = []
	for i in range(sectionCount):
		virtualSize, virtualAddress, rawSize, rawPointer = struct.unpack_from("<IIII", data, optional + optionalSize + 40 * i + 8)
		sections += [ (virtualAddress, max(virtualSize, rawSize), rawPointer) ]
	def Offset(rva):
		for virtualAddress, size, rawPointer in sections:
			if virtualAddress <= rva < virtualAddress + size:
				return rva - virtualAddress + rawPointer
		raise ValueError("address outside the sections")
	def Text(rva):
		start = Offset(rva)
		return data[start:data.index(b"\0", start)].decode("ascii")
	names = []
	if directoryCount > 1:
		rva = struct.unpack_from("<I", data, directories + 8)[0]
		if rva:
			at = Offset(rva)
			while True:
				name = struct.unpack_from("<I", data, at + 12)[0]
				if not name:
					break
				names += [ Text(name) ]
				at += 20
	if directoryCount > 13:
		rva = struct.unpack_from("<I", data, directories + 13 * 8)[0]
		if rva:
			at = Offset(rva)
			while True:
				attributes, name = struct.unpack_from("<II", data, at)
				if not name:
					break
				if not attributes & 1:
					name -= imageBase
				names += [ Text(name) ]
				at += 32
	return machine, names

# *** the search of the loader ***

WindowsDir = os.environ.get("SystemRoot", "C:\\Windows")
SystemDirs = [ os.path.join(WindowsDir, "System32"), os.path.join(WindowsDir, "System"), WindowsDir ]

def FindKnownDlls():
	res = {}
	try:
		import winreg
		key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\KnownDLLs")
		i = 0
		while True:
			try:
				value = winreg.EnumValue(key, i)
			except OSError:
				break
			if isinstance(value[1], str):
				res[value[1].lower()] = True
			i += 1
	except OSError:
		pass
	return res

KnownDlls = FindKnownDlls()

def IsSystem(path):
	for dir in SystemDirs:
		if os.path.dirname(path).lower() == dir.lower():
			return True
	return False

class Loader:
	def __init__(self, appDir, cwd, path):
		self.SearchDirs = [ appDir ] + SystemDirs + [ cwd ] + path
		self.Loaded = {}
		self.Machine = None
		self.Missing = []
		self.Root = None
	# Where a module named so is found, as the loader takes it: an API set, a known DLL, a module of that name
	# loaded already, then the application directory, the system, the current directory and PATH
	def Find(self, name):
		low = name.lower()
		if low.startswith("api-ms-win-") or low.startswith("ext-ms-"):
			return "(api set)"
		if low in KnownDlls:
			return os.path.join(SystemDirs[0], name)
		if low in self.Loaded:
			return self.Loaded[low]
		for dir in self.SearchDirs:
			candidate = os.path.join(dir, name)
			if os.path.isfile(candidate):
				return candidate
		return None
	# Loads a module and what it imports; the names that are found nowhere go to Missing with their importer
	def Load(self, path, importer=None):
		low = os.path.basename(path).lower()
		if low in self.Loaded:
			return
		self.Loaded[low] = path
		if self.Root is None:
			self.Root = path
		if IsSystem(path):
			return
		try:
			machine, imports = ReadImports(path)
		except (OSError, ValueError, struct.error) as e:
			self.Missing += [ path + " cannot be read (" + str(e) + ")" ]
			return
		if self.Machine is None:
			self.Machine = machine
		elif machine != self.Machine:
			self.Missing += [ path + " is for another machine than " + self.Root + ", imported by " + importer ]
		for name in imports:
			found = self.Find(name)
			if found is None:
				self.Missing += [ name + ", imported by " + path ]
			elif found != "(api set)":
				self.Load(found, path)

QtModule = re.compile(r"^qt([0-9])[a-z0-9]*\.dll$", re.IGNORECASE)

# The Qt major version of the Qt folders the quick start knows (find_external.py)
QtFolderMajor = { "qt5": "5", "qt5_static": "5", "qt6": "6", "qt6_static": "6" }

# The major version of the Qt a module is built with, from the Qt core library it imports; None for another module
def QtMajorOf(path):
	try:
		machine, imports = ReadImports(path)
	except (OSError, ValueError, struct.error):
		return None
	for name in imports:
		m = re.match(r"^qt([0-9])core[d]?\.dll$", name, re.IGNORECASE)
		if m:
			return m.group(1)
	return None

# The plugins a Qt tool loads at run time on Windows, as (folder, name): the platform (the load child of
# nl_material_editor runs on the offscreen one), and the image formats of the window icon of crash_report (.ico) and
# of the pictures of the material editor's control endpoint (JPEG)
QtPlugins = [ ("platforms", "qwindows"), ("platforms", "qoffscreen"), ("imageformats", "qjpeg"), ("imageformats", "qico") ]
# The style of the native look: the first of these that the Qt has, qmodernwindowsstyle from Qt 6.7 on,
# qwindowsvistastyle in Qt 5 and up to Qt 6.6
QtStyles = [ "qmodernwindowsstyle", "qwindowsvistastyle" ]
# The TLS backends that a program linking Qt Network loads in Qt 6 (https, the reports of crash_report), which Qt 5
# has in Qt Network: those of these that the Qt has, one at least; the OpenSSL one loads OpenSSL 3 at run time
QtTlsBackends = { "5": [ ], "6": [ "qschannelbackend", "qopensslbackend" ] }
QtOpenSslLibraries = [ "libssl-3-x64.dll", "libcrypto-3-x64.dll" ]

# *** the checks ***

print("Root: " + NeLRootDir)
tools = None
if "Native" in NeLTargets and "tools" in NeLTargets["Native"]:
	tools = NeLTargets["Native"]["tools"]
if not tools:
	Fail("the tools target is not configured: run _configure.bat")
	sys.exit(1)
buildDir = os.path.join(NeLRootDir, os.path.normcase(tools["BuildDir"]))
configuration = "Debug" if Debug else "Release"

# The option set: the cmake line of the tools target
options = {}
configureScript = os.path.join(NeLRootDir, os.path.normcase(tools["BuildScriptDir"]), "tools_configure." + NeLScriptExt)
if os.path.isfile(configureScript):
	fi = open(configureScript, "r")
	for line in fi:
		if line.startswith("cmake "):
			for opt in re.findall(r'"?-D([A-Za-z0-9_]+)=([^"\s]*)"?', line):
				options[opt[0]] = opt[1]
	fi.close()
# The Qt of the tools: the one Qt folder of its prefix, its major version, and the option that turns it on
qtPrefix = None
qtMajor = None
if not options:
	Fail("no cmake line in " + configureScript + ": run _configure.bat")
else:
	qtOn = [ opt for opt in [ "WITH_QT", "WITH_QT5", "WITH_QT6" ] if options.get(opt) == "ON" ]
	qtDirs = []
	for dir in tools.get("PrefixPath", []):
		names = [ name for name in QtFolderMajor if len(FilterExternalDirs([ name ], [ dir ])) ]
		if os.path.isfile(os.path.join(dir, "bin", "QtCore4.dll")):
			names += [ "qt4" ]
		if names and not (dir, names[0]) in qtDirs:
			qtDirs += [ (dir, names[0]) ]
	if options.get("WITH_NEL_TOOLS") != "ON":
		Fail("the tools target is configured without WITH_NEL_TOOLS: the NeL tools are not built")
	if len(qtOn) != 1 or len(qtDirs) != 1:
		Fail("the tools target must be configured with exactly one Qt: options " + (", ".join(qtOn) or "none") + ", Qt prefixes " + (", ".join(dir for dir, name in qtDirs) or "none"))
	elif qtOn[0] == "WITH_QT":
		Fail("the tools target is configured with Qt 4 (" + qtDirs[0][0] + "): the NeL Material Editor needs Qt 5 or Qt 6")
	elif qtDirs[0][1].endswith("_static"):
		Fail("the tools target is configured with the static Qt " + qtDirs[0][0] + ": the tools run with the libraries and plugins of a shared Qt (qt6 or qt5 in Toolchain/Native/Qt)")
	elif qtOn[0] != "WITH_QT" + QtFolderMajor[qtDirs[0][1]]:
		Fail("the tools target is configured with " + qtOn[0] + " and the Qt prefix " + qtDirs[0][0] + " (Qt " + QtFolderMajor[qtDirs[0][1]] + "): run _configure.bat")
	else:
		qtPrefix = os.path.normpath(qtDirs[0][0])
		qtMajor = QtFolderMajor[qtDirs[0][1]]
		Ok("the tools target is configured with " + qtOn[0] + " from " + qtPrefix + " only")
		# the Qt the configuration chooses now: the first of its order that the externals of the toolchain have
		order = NeLConfig["Toolchain"]["Native"].get("Qt", [])
		toolchain = NeLToolchains.get(tools.get("Toolchain", ""), {})
		chosen, chosenName = FindQtDir(order, toolchain.get("Prefix", []))
		if not chosen:
			Fail("the externals of the toolchain " + tools.get("Toolchain", "") + " have none of the Qt of Toolchain/Native/Qt (" + ", ".join(order) + "), the tools target has " + qtPrefix + ": run _configure.bat")
		elif os.path.normcase(os.path.normpath(chosen)) != os.path.normcase(qtPrefix):
			Fail("the tools target is configured with " + qtPrefix + ", the configuration chooses " + chosen + " (the first of Toolchain/Native/Qt: " + ", ".join(order) + "): run _configure.bat, then build the tools (code_build_game_dev.bat)")
		else:
			Ok("that is the Qt the configuration chooses, " + chosenName + " (the first of Toolchain/Native/Qt that the externals have: " + ", ".join(order) + ")")

# The configured tree: the same Qt as the cmake line, and the editor among its targets
cache = {}
if os.path.isfile(os.path.join(buildDir, "CMakeCache.txt")):
	fi = open(os.path.join(buildDir, "CMakeCache.txt"), "r", errors="replace")
	for line in fi:
		m = re.match(r"^([A-Za-z0-9_]+):[A-Z]+=(.*)$", line.strip())
		if m:
			cache[m.group(1)] = m.group(2)
	fi.close()
if not cache:
	Fail("the tools are not configured in " + buildDir + ": run build_win32\\tools_configure.bat or code_configure_rebuild_all.bat")
else:
	stale = [ opt + "=" + cache.get(opt, "") for opt in [ "WITH_QT", "WITH_QT5", "WITH_QT6", "WITH_NEL_TOOLS" ] if opt in options and cache.get(opt, "OFF") != options[opt] ]
	if stale:
		Fail("the tools tree was configured with other options than tools_configure.bat (" + ", ".join(stale) + "): run _configure.bat, which configures the tree anew with the Qt of tools_configure.bat, then build the tools (code_build_game_dev.bat)")
	# the Qt that CMake found for the tree
	if qtMajor:
		found = cache.get("Qt" + qtMajor + "Core_DIR", "")
		if not found or not os.path.normcase(os.path.normpath(found)).startswith(os.path.normcase(qtPrefix) + os.sep):
			Fail("the tools tree has Qt" + qtMajor + "Core_DIR=" + (found or "(not found)") + ", not the Qt of tools_configure.bat (" + qtPrefix + "): run _configure.bat, which configures the tree anew with that Qt, then build the tools (code_build_game_dev.bat)")
		else:
			Ok("the configured tools tree builds with Qt " + qtMajor + " from " + qtPrefix)
	targets = ""
	targetsFile = os.path.join(buildDir, "CMakeFiles", "TargetDirectories.txt")
	if os.path.isfile(targetsFile):
		fi = open(targetsFile, "r")
		targets = fi.read()
		fi.close()
	if not "/nl_material_editor.dir" in targets:
		Fail("the configured tools tree has no nl_material_editor target (" + targetsFile + ")")
	else:
		Ok("the configured tools tree builds nl_material_editor")

# The terminal: path_config.bat, then the set lines of the terminal
terminalName = "cmd_tools_debug.bat" if Debug else "cmd_tools.bat"
terminal = os.path.join(NeLRootDir, terminalName)
if not os.path.isfile(terminal):
	terminal = os.path.join(NeLCodeDir, os.path.normcase("tool/quick_start/win32/install"), terminalName)
env = { "PATH": "" }
ApplyBatch(NeLPathScript, env)
cwd = ApplyBatch(terminal, env)
path = SplitPath(env.get("PATH", ""))
print("Terminal: " + terminal + ", starts in " + str(cwd))

# The plugins of the terminal: RC_QT_PLUGIN_DIR of path_config.bat is those of the Qt of the tools, and nothing on
# QT_PLUGIN_PATH is built with another Qt
if qtMajor:
	expectedPlugins = os.path.join(qtPrefix, "plugins")
	if os.path.normcase(os.path.normpath(env.get("RC_QT_PLUGIN_DIR", "") or ".")) != os.path.normcase(expectedPlugins):
		Fail(NeLPathScript + " has RC_QT_PLUGIN_DIR=" + env.get("RC_QT_PLUGIN_DIR", "") + ", not the plugins of the Qt of the tools (" + expectedPlugins + "): run _configure.bat")
	for root in SplitPath(env.get("QT_PLUGIN_PATH", "")):
		majors = {}
		for folder, plugin in QtPlugins:
			for candidate in [ plugin + ".dll", plugin + "d.dll" ]:
				if os.path.isfile(os.path.join(root, folder, candidate)):
					major = QtMajorOf(os.path.join(root, folder, candidate))
					if major and not major in majors:
						majors[major] = os.path.join(root, folder, candidate)
		other = [ major for major in majors if major != qtMajor ]
		if other:
			Fail("QT_PLUGIN_PATH of the terminal has " + root + ", plugins of Qt " + other[0] + " (" + majors[other[0]] + "), the tools run with Qt " + qtMajor + ": set QT_PLUGIN_PATH to " + expectedPlugins + " only (the terminals take RC_QT_PLUGIN_DIR of .nel\\path_config.bat)")

# Started without arguments, the editor searches the project root upward from the current directory: the
# nearest folder that contains a .nel directory, with a graphics folder (material_editor/project.h)
if cwd:
	dir = os.path.normpath(cwd)
	while not os.path.isdir(os.path.join(dir, ".nel")) and os.path.dirname(dir) != dir:
		dir = os.path.dirname(dir)
	if not os.path.isdir(os.path.join(dir, ".nel")):
		Fail("no folder from " + cwd + " upward contains .nel: the editor started from the terminal finds no project")
	elif os.path.normcase(dir) != os.path.normcase(os.path.normpath(NeLRootDir)):
		Fail("from " + cwd + " the nearest folder with .nel is " + dir + ", not the root")
	elif not os.path.isdir(os.path.join(dir, "graphics")):
		Fail("the root has no graphics folder: the editor started from the terminal has no models to show; check the graphics repository out into " + os.path.join(dir, "graphics"))
	else:
		Ok("the editor started from " + cwd + " finds the project " + dir)

# Every program of the tools output that links Qt, found as the terminal finds it
exes = []
outputDir = os.path.join(buildDir, "bin", configuration)
if not os.path.isdir(outputDir):
	outputDir = os.path.join(buildDir, "bin")
for file in sorted(os.listdir(outputDir)) if os.path.isdir(outputDir) else []:
	if file.lower().endswith(".exe"):
		exes += [ file ]
if not "nl_material_editor.exe" in [ exe.lower() for exe in exes ]:
	Fail("nl_material_editor.exe is not built in " + outputDir + ": build the tools (code_build_game_dev.bat)")
suffix = "d" if Debug else ""
nelSuffix = "_d" if Debug else "_r"
drivers = []
for option, driver in [ ("WITH_DRIVER_OPENGL", "nel_drv_opengl_win"), ("WITH_DRIVER_OPENGL3", "nel_drv_opengl3_win"), ("WITH_DRIVER_DIRECT3D", "nel_drv_direct3d_win") ]:
	if options.get(option) == "ON":
		drivers += [ driver + nelSuffix + ".dll" ]
# The modules a program loads by their name, from the tools output: the NeL drivers (NLMISC::CLibrary), and the
# object viewer widget of the Georges editor, a Qt plugin of the same Qt (QPluginLoader, beside the program)
loadedByName = {
	"nl_material_editor.exe": drivers,
	"georges_editor_qt.exe": [ "object_viewer_widget_qt.dll" ] + drivers
}
checked = 0
for exe in exes:
	try:
		machine, imports = ReadImports(os.path.join(outputDir, exe))
	except (OSError, ValueError, struct.error):
		continue
	isEditor = exe.lower() == "nl_material_editor.exe"
	byName = loadedByName.get(exe.lower(), [])
	if not isEditor and not [ name for name in imports if QtModule.match(name) ]:
		continue
	checked += 1
	name = exe[:-4]
	found = None
	for dir in path:
		if os.path.isfile(os.path.join(dir, exe)):
			found = os.path.join(dir, exe)
			break
	if not found:
		Fail(name + ": the terminal does not find " + exe + " on its PATH")
		continue
	if os.path.normcase(os.path.dirname(found)) != os.path.normcase(os.path.normpath(outputDir)):
		Fail(name + ": the terminal finds " + found + " first, not the one of " + outputDir)
		continue
	loader = Loader(os.path.dirname(found), cwd or os.path.dirname(found), path)
	loader.Load(found)
	# the modules loaded by their name
	for module in byName:
		modulePath = loader.Find(module)
		if not modulePath:
			Fail(name + ": " + module + ", which it loads by name, is found nowhere")
		else:
			if os.path.normcase(os.path.dirname(modulePath)) != os.path.normcase(os.path.dirname(found)):
				Fail(name + ": " + module + " comes from " + modulePath + ", not from the tools output")
			loader.Load(modulePath, found)
	# one Qt: every Qt library from one folder, of one version
	qt = {}
	for module in loader.Loaded:
		m = QtModule.match(module)
		if m:
			qt[(m.group(1), os.path.normcase(os.path.dirname(loader.Loaded[module])))] = True
	if len(qt) != 1:
		for missing in loader.Missing:
			Fail(name + ": " + missing)
		if len(qt) > 1:
			Fail(name + ": the Qt libraries come from more than one Qt: " + ", ".join(sorted(dir + " (Qt " + major + ")" for major, dir in qt)))
		elif not loader.Missing:
			Fail(name + ": no Qt library found")
		continue
	major, qtBin = list(qt.keys())[0]
	# the Qt the tools are configured with: a program of another Qt is left from an earlier build of the tree,
	# or the terminal finds another Qt first on its PATH
	if qtMajor and (major != qtMajor or qtBin != os.path.normcase(os.path.join(qtPrefix, "bin"))):
		Fail(name + ": runs with Qt " + major + " from " + qtBin + ", the tools are configured with Qt " + qtMajor + " from " + qtPrefix + ": a program of an earlier build goes with code_configure_rebuild_all.bat, another Qt on the PATH of the terminal goes from the PATH")
	# the plugins: QT_PLUGIN_PATH first, then the plugins of the prefix of the Qt libraries
	pluginRoots = SplitPath(env.get("QT_PLUGIN_PATH", "")) + [ os.path.join(os.path.dirname(qtBin), "plugins") ]
	if os.path.isfile(os.path.join(os.path.dirname(found), "qt.conf")):
		Fail(name + ": a qt.conf beside the program changes where its Qt looks for plugins")
	expectedRoot = os.path.normcase(os.path.join(os.path.dirname(qtBin), "plugins"))
	plugins = list(QtPlugins)
	faults = len(Failures)
	# the style and the TLS backends: those of the known ones that the Qt it runs with has
	styles = [ style for style in QtStyles if os.path.isfile(os.path.join(expectedRoot, "styles", style + suffix + ".dll")) ]
	if styles:
		plugins += [ ("styles", styles[0]) ]
	else:
		Fail(name + ": the Qt it runs with has none of the Windows styles " + ", ".join(style + suffix + ".dll" for style in QtStyles) + " in " + os.path.join(expectedRoot, "styles") + ": the tools would have the plain look")
	if QtTlsBackends.get(major) and [ module for module in loader.Loaded if re.match(r"^qt[0-9]network[d]?\.dll$", module, re.IGNORECASE) ]:
		backends = [ backend for backend in QtTlsBackends[major] if os.path.isfile(os.path.join(expectedRoot, "tls", backend + suffix + ".dll")) ]
		if not backends:
			Fail(name + ": links Qt Network, and the Qt it runs with has none of the TLS backends " + ", ".join(backend + suffix + ".dll" for backend in QtTlsBackends[major]) + " in " + os.path.join(expectedRoot, "tls") + ": https fails")
		plugins += [ ("tls", backend) for backend in backends ]
		if backends == [ "qopensslbackend" ]:
			for library in QtOpenSslLibraries:
				if not loader.Find(library):
					Fail(name + ": the TLS backend of its Qt is the OpenSSL one, which loads " + library + ", and the terminal finds it nowhere")
	plugins = [ os.path.join(folder, plugin + suffix + ".dll") for folder, plugin in plugins ]
	foreign = []
	for plugin in plugins:
		pluginPath = None
		for root in pluginRoots:
			if os.path.isfile(os.path.join(root, plugin)):
				pluginPath = os.path.join(root, plugin)
				break
		if not pluginPath:
			Fail(name + ": the Qt plugin " + plugin + " is in none of " + ", ".join(pluginRoots))
		elif os.path.normcase(os.path.dirname(os.path.dirname(pluginPath))) != expectedRoot:
			foreign += [ pluginPath ]
		else:
			loader.Load(pluginPath, found)
	if foreign:
		Fail(name + ": the Qt plugins it finds first are not those of the Qt it runs with (" + qtBin + "): " + ", ".join(foreign))
	for missing in loader.Missing:
		Fail(name + ": " + missing)
	if not loader.Missing and len(Failures) == faults:
		Ok(name + ": " + str(len(loader.Loaded)) + " modules found, Qt " + major + " from " + qtBin + (", loads " + ", ".join(byName) if byName else ""))
if not checked:
	Fail("no program of " + outputDir + " links Qt")

print()
if Failures:
	print(str(len(Failures)) + " check(s) failed")
	sys.exit(1)
print("All checks passed")

# end of file
