
# Checks the Qt tools of the tools build of this root (nl_material_editor, nl_panoply_preview and the others):
# the tools target is configured with exactly one Qt, its configured tree builds the NeL Material Editor, and the
# tools terminal (cmd_tools.bat) finds every module they load at run time in the build output, the externals and
# the system, with nothing copied: the Qt libraries of that one Qt, its platform plugins, and the NeL drivers the
# editor loads by name. Run it with the Python of the externals after configuring and building the tools:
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
if not options:
	Fail("no cmake line in " + configureScript + ": run _configure.bat")
else:
	qtOn = [ opt for opt in [ "WITH_QT", "WITH_QT5", "WITH_QT6" ] if options.get(opt) == "ON" ]
	qtDirs = []
	for dir in tools.get("PrefixPath", []):
		if len(FilterExternalDirs([ "qt5", "qt5_static", "qt6", "qt6_static" ], [ dir ])) or os.path.isfile(os.path.join(dir, "bin", "QtCore4.dll")):
			if not dir in qtDirs:
				qtDirs += [ dir ]
	if options.get("WITH_NEL_TOOLS") != "ON":
		Fail("the tools target is configured without WITH_NEL_TOOLS: the NeL tools are not built")
	if len(qtOn) != 1 or len(qtDirs) != 1:
		Fail("the tools target must be configured with exactly one Qt: options " + (", ".join(qtOn) or "none") + ", Qt prefixes " + (", ".join(qtDirs) or "none"))
	elif qtOn[0] == "WITH_QT":
		Fail("the tools target is configured with Qt 4 (" + qtDirs[0] + "): the NeL Material Editor needs Qt 5 or Qt 6")
	else:
		Ok("the tools target is configured with " + qtOn[0] + " from " + qtDirs[0] + " only")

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
		Fail("the tools tree was configured with other options than tools_configure.bat (" + ", ".join(stale) + "): configure it again")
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
plugins = [ os.path.join("platforms", "qwindows" + suffix + ".dll"), os.path.join("platforms", "qoffscreen" + suffix + ".dll"), os.path.join("imageformats", "qjpeg" + suffix + ".dll") ]
checked = 0
for exe in exes:
	try:
		machine, imports = ReadImports(os.path.join(outputDir, exe))
	except (OSError, ValueError, struct.error):
		continue
	isEditor = exe.lower() == "nl_material_editor.exe"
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
	# the NeL drivers, loaded by their name (NLMISC::CLibrary)
	if isEditor:
		for driver in drivers:
			driverPath = loader.Find(driver)
			if not driverPath:
				Fail(name + ": the driver " + driver + " is found nowhere")
			else:
				if os.path.normcase(os.path.dirname(driverPath)) != os.path.normcase(os.path.dirname(found)):
					Fail(name + ": the driver " + driver + " comes from " + driverPath + ", not from the tools output")
				loader.Load(driverPath, found)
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
	# the plugins: QT_PLUGIN_PATH first, then the plugins of the prefix of the Qt libraries
	pluginRoots = SplitPath(env.get("QT_PLUGIN_PATH", "")) + [ os.path.join(os.path.dirname(qtBin), "plugins") ]
	if os.path.isfile(os.path.join(os.path.dirname(found), "qt.conf")):
		Fail(name + ": a qt.conf beside the program changes where its Qt looks for plugins")
	expectedRoot = os.path.normcase(os.path.join(os.path.dirname(qtBin), "plugins"))
	for plugin in plugins:
		pluginPath = None
		for root in pluginRoots:
			if os.path.isfile(os.path.join(root, plugin)):
				pluginPath = os.path.join(root, plugin)
				break
		if not pluginPath:
			Fail(name + ": the Qt plugin " + plugin + " is in none of " + ", ".join(pluginRoots))
		elif os.path.normcase(os.path.dirname(os.path.dirname(pluginPath))) != expectedRoot:
			Fail(name + ": the Qt plugin " + pluginPath + " is not one of the Qt the program runs with (" + qtBin + ")")
		else:
			loader.Load(pluginPath, found)
	for missing in loader.Missing:
		Fail(name + ": " + missing)
	if not loader.Missing:
		Ok(name + ": " + str(len(loader.Loaded)) + " modules found, Qt " + major + " from " + qtBin + (", drivers " + ", ".join(drivers) if isEditor else ""))
if not checked:
	Fail("no program of " + outputDir + " links Qt")

print()
if Failures:
	print(str(len(Failures)) + " check(s) failed")
	sys.exit(1)
print("All checks passed")

# end of file
