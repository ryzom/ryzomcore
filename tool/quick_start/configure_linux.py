# This configures a Linux host: the native GCC toolchain, the build targets that are built here (CMake with Ninja, no
# Docker, no Wine), and the build scripts and the path configuration (.nel/path_config.sh) they and the launchers use.
# The Windows counterparts are configure_toolchains.py and configure_targets.py.

import sys, os, math, json, glob, shlex, shutil, subprocess
sys.path.append(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))

if os.name == 'nt':
	sys.exit("ERROR: configure_linux.py configures a Linux host")

# Nothing here goes through Docker
os.environ["RC_NO_DOCKER"] = "1"

from quick_start.common import *
from quick_start.find_gcc import *
from quick_start.find_toolchain import *

NeLSpecClient = 1
NeLSpecServer = 2
NeLSpecTools = 3

NeLCPUCount = os.cpu_count()
NeLParallel = int(max(math.ceil((NeLCPUCount * 3) / 4.0), 1))

NeLLinuxDir = os.path.join(NeLCodeDir, "tool", "quick_start", "linux")
NeLXplatBuildName = "tools_xplat"

Targets = { "Native": { }, "Client": { }, "PluginMax": { }, "Server": None, "XplatTools": None }

def Q(arg):
	return shlex.quote(arg)

def MakeDirs(path):
	# os.makedirs, mkdir -p is not reliable on every mount (WSL1 drvfs)
	os.makedirs(path, exist_ok=True)

def WriteScript(path, lines, executable=True):
	with open(path, 'w', newline='\n') as fo:
		fo.write("#!/bin/bash\n")
		for line in lines:
			fo.write(line + "\n")
	if executable:
		try:
			os.chmod(path, 0o755)
		except OSError:
			pass

# *** Toolchains ***

# The native GCC, as the Windows configuration lists the ones it finds (configure_toolchains.py)
Toolchains = {}
for gcc in FoundGCC:
	if not ("Native" in gcc and gcc["Native"]):
		continue
	toolchain = {}
	toolchain["Compiler"] = "GCC"
	toolchain["DisplayName"] = gcc["DisplayName"]
	toolchain["GCCVersion"] = gcc["GCCVersion"]
	toolchain["Version"] = int(gcc["GCCVersion"].split(".")[0])
	if "LuaVersion" in gcc:
		major, minor = gcc["LuaVersion"].split(".")[0:2]
		toolchain["LuaVersion"] = int(major) * 100 + int(minor)
	if "HasMsQuic" in gcc and gcc["HasMsQuic"]:
		toolchain["HasMsQuic"] = True
	toolchain["CMake"] = []
	toolchain["OSId"] = gcc["OSRelease"]["ID"]
	toolchain["OSCodename"] = gcc["OSRelease"].get("VERSION_CODENAME", "")
	toolchain["Native"] = True
	toolchain["Platform"] = gcc["Architecture"]
	toolchain["Generator"] = "Ninja"
	name = toolchain["OSId"] + "/" + toolchain["OSCodename"] + "/" + toolchain["Compiler"] + "/" + toolchain["Platform"]
	Toolchains[name] = toolchain

with open(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + "_default.json"), 'w') as fo:
	json.dump(Toolchains, fo, indent=2)
if not os.path.isfile(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + ".json")):
	with open(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + ".json"), 'w') as fo:
		json.dump({}, fo, indent=2)
NeLToolchains.clear()
NeLToolchains.update(Toolchains)
NeLToolchains.update(json.load(open(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + ".json"))))
print("Found " + str(len(Toolchains)) + " valid toolchain configurations")

NeLToolchainNative = NeLConfig["Toolchain"]["Native"]
NeLNativeToolchain = FindToolchainEx(NeLToolchainNative["Filter"])
if not NeLNativeToolchain:
	print("ERROR: No usable GCC toolchain was found. Run linux/check_packages.sh to see which packages are missing.")
	sys.exit(1)
NeLToolchainName = NeLNativeToolchain
NeLTc = NeLToolchains[NeLToolchainName]

# *** System libraries (what the package manager installed, no externals folder) ***

def FindFirst(patterns):
	for pattern in patterns:
		found = sorted(glob.glob(pattern))
		if found:
			return found[0]
	return None

# The Qt of the host, the first of Toolchain/Native/LinuxQt (qt5, qt6) with its development files
def FindLinuxQt():
	order = NeLToolchainNative.get("LinuxQt", [ "qt5", "qt6" ])
	for qt in order:
		major = qt[2:]
		if FindFirst([ "/usr/lib/*/cmake/Qt" + major + "Widgets/Qt" + major + "WidgetsConfig.cmake", "/usr/lib/cmake/Qt" + major + "Widgets/Qt" + major + "WidgetsConfig.cmake", "/usr/lib64/cmake/Qt" + major + "Widgets/Qt" + major + "WidgetsConfig.cmake", "/usr/local/lib/cmake/Qt" + major + "Widgets/Qt" + major + "WidgetsConfig.cmake" ]):
			return qt
	return None

NeLLinuxQt = FindLinuxQt()
NeLHasAssimp = os.path.isfile("/usr/include/assimp/mesh.h") or os.path.isfile("/usr/local/include/assimp/mesh.h")

# *** CMake options, as GenerateCMakeOptions of configure_targets.py for a native GCC toolchain ***

def GenerateCMakeOptions(spec, target, buildDir):
	tc = NeLToolchains[target["Toolchain"]]
	cfg = target["Config"]
	opts = []
	opts += [ "-G", "Ninja" ]
	opts += [ "-DCMAKE_BUILD_TYPE=Release" ]

	# Toolchain and target options (the configuration's Native CMake list, such as -DWITH_RYZOM_CLASSIC=ON)
	if "CMake" in tc:
		opts += tc["CMake"]
	if "CMake" in cfg:
		opts += cfg["CMake"]

	opts += [ "-DWITH_EXTERNAL=OFF" ]
	opts += [ "-DWITH_STLPORT=OFF" ]
	opts += [ "-DWITH_NEL_TESTS=OFF" ]
	opts += [ "-DWITH_TESTING=OFF" ]
	opts += [ "-DWITH_STATIC=ON" ]

	# Video playback is not part of the Linux quick start yet
	opts += [ "-DWITH_FFMPEG=OFF" ]

	# MsQuic is for the game, not for the tools
	if "HasMsQuic" in tc and tc["HasMsQuic"] and spec != NeLSpecTools:
		opts += [ "-DWITH_MSQUIC=ON" ]
	else:
		opts += [ "-DWITH_MSQUIC=OFF" ]

	opts += [ "-DWITH_QT=OFF" ]
	opts += [ "-DWITH_QT5=" + ("ON" if NeLLinuxQt == "qt5" else "OFF") ]
	opts += [ "-DWITH_QT6=" + ("ON" if NeLLinuxQt == "qt6" else "OFF") ]

	opts += [ "-DFINAL_VERSION=OFF" ]

	# Must specify the lua version based on what luabind links to
	if "LuaVersion" in tc:
		luaVer = tc["LuaVersion"]
		if luaVer != 501:
			opts += [ "-DWITH_LUA51=OFF" ]
		if luaVer == 500:
			opts += [ "-DWITH_LUA50=ON" ]
		elif luaVer == 501:
			opts += [ "-DWITH_LUA51=ON" ]
		elif luaVer == 502:
			opts += [ "-DWITH_LUA52=ON" ]
		elif luaVer == 503:
			opts += [ "-DWITH_LUA53=ON" ]
		elif luaVer == 504:
			opts += [ "-DWITH_LUA54=ON" ]
		elif luaVer == 505:
			opts += [ "-DWITH_LUA55=ON" ]
	else:
		opts += [ "-DWITH_LUA51=OFF" ]

	# The game has its drivers built in, the tools keep the options they have by default
	if spec != NeLSpecTools:
		opts += [ "-DWITH_STATIC_DRIVERS=ON" ]
		if spec == NeLSpecServer:
			opts += [ "-DWITH_DRIVER_OPENGL=OFF", "-DWITH_DRIVER_OPENGL3=OFF", "-DWITH_DRIVER_OPENAL=OFF" ]
		else:
			opts += [ "-DWITH_DRIVER_OPENGL=ON", "-DWITH_DRIVER_OPENGL3=ON", "-DWITH_DRIVER_OPENAL=ON" ]

	if spec == NeLSpecClient:
		opts += [ "-DWITH_RYZOM_CLIENT=ON" ]
		opts += [ "-DWITH_RYZOM_PATCH=ON" ]
		opts += [ "-DWITH_LOGIC=OFF" ]
		opts += [ "-DRYZOM_CLIENT_CREATE_ACCOUNT_URL=" + NeLConfig["Defaults"]["ClientCreateAccountUrl"] ]
		opts += [ "-DRYZOM_CLIENT_EDIT_ACCOUNT_URL=" + NeLConfig["Defaults"]["ClientEditAccountUrl"] ]
		opts += [ "-DRYZOM_CLIENT_FORGET_PASSWORD_URL=" + NeLConfig["Defaults"]["ClientForgetPasswordUrl"] ]
		opts += [ "-DRYZOM_CLIENT_PATCH_URL=" + NeLConfig["Defaults"]["ClientPatchUrl"] ]
		opts += [ "-DRYZOM_CLIENT_RELEASENOTES_URL=" + NeLConfig["Defaults"]["ClientReleaseNotesUrl"] ]
		opts += [ "-DRYZOM_CLIENT_RELEASENOTES_RING_URL=" + NeLConfig["Defaults"]["ClientReleaseNotesRingUrl"] ]
		opts += [ "-DRYZOM_CLIENT_APP_NAME=" + NeLConfig["Defaults"]["ClientDomain"] ]
	else:
		opts += [ "-DWITH_RYZOM_CLIENT=OFF" ]

	if spec == NeLSpecServer:
		opts += [ "-DWITH_RYZOM_SERVER=ON" ]
	else:
		opts += [ "-DWITH_RYZOM_SERVER=OFF" ]

	if spec == NeLSpecTools:
		opts += [ "-DWITH_NEL_TOOLS=ON" ]
		opts += [ "-DWITH_RYZOM_TOOLS=ON" ]
		opts += [ "-DWITH_ASSIMP=" + ("ON" if NeLHasAssimp else "OFF") ]
	else:
		opts += [ "-DWITH_NEL_TOOLS=OFF" ]
		opts += [ "-DWITH_RYZOM_TOOLS=OFF" ]
		opts += [ "-DWITH_ASSIMP=OFF" ]

	opts += [ "-DWITH_NEL_SAMPLES=OFF" ]
	opts += [ "-DWITH_SNOWBALLS=OFF" ]
	opts += [ "-DWITH_NELNS=OFF" ]
	opts += [ "-DWITH_RYZOM=ON" ]
	opts += [ "-DWITH_NEL_MAXPLUGIN=OFF" ]

	# Coalesce custom flags
	res = []
	flags = []
	for opt in opts:
		if opt.startswith("-DCUSTOM_FLAGS="):
			flags += [ opt[len("-DCUSTOM_FLAGS="):] ]
		else:
			res += [ opt ]
	if len(flags):
		res += [ "-DCUSTOM_FLAGS=" + (" ".join(flags)) ]

	res += [ os.path.relpath(NeLCodeDir, buildDir) ]
	return res

# *** Scripts ***

NeLRcLib = os.path.join(NeLLinuxDir, "rc_lib.sh")

def GeneratePathScript():
	lines = []
	def export(name, value):
		lines.append("export " + name + "=" + Q(value))
	export("RC_ROOT", NeLRootDir)
	export("RC_ROOT_FW", NeLRootDir)
	export("RC_CODE_DIR", NeLCodeDir)
	# The quick start and the build pipeline run under the python3 of the host
	python3 = shutil.which("python3") or sys.executable
	export("RC_PYTHON3", python3)
	export("RC_PYTHON3_DIR", os.path.dirname(python3))
	export("RC_WEB_DIR", NeLWebDir)
	export("RC_PATH", "")
	export("RC_PARALLEL", str(NeLParallel))
	export("RC_PARALLEL_PROJECTS", "1")
	export("RC_PARALLEL_FILES", str(NeLParallel))
	def dirs(target, fallbackKey):
		if target:
			return os.path.join(NeLRootDir, os.path.normcase(target["BuildDir"]))
		return os.path.join(NeLRootDir, os.path.normcase(NeLConfig["Fallback"][fallbackKey]))
	clientDir = dirs(Targets["Native"]["client_dev"], "Client")
	serverDir = dirs(Targets["Native"]["server_dev"], "Server")
	toolsDir = dirs(Targets["Native"]["tools"], "Tools")
	# One tree, one configuration: Release and Debug are the same folder here
	export("RC_CLIENT_DIRS_RELEASE", os.path.join(clientDir, "bin"))
	export("RC_CLIENT_DIRS_DEBUG", os.path.join(clientDir, "bin"))
	export("RC_SERVER_DIRS_RELEASE", os.path.join(serverDir, "bin"))
	export("RC_SERVER_DIRS_DEBUG", os.path.join(serverDir, "bin"))
	export("RC_TOOLS_DIRS_RELEASE", os.path.join(toolsDir, "bin") + os.pathsep + os.path.join(serverDir, "bin"))
	export("RC_TOOLS_DIRS_DEBUG", os.path.join(toolsDir, "bin") + os.pathsep + os.path.join(serverDir, "bin"))
	# The system libraries are where the linker finds them
	export("RC_EXTERNAL_BIN_DIRS", "")
	export("RC_QT_PLUGIN_DIR", "")
	xplatDir = os.path.join(NeLRootDir, os.path.normcase(NeLBuildDirName + "/" + NeLXplatBuildName))
	if Targets["XplatTools"]:
		xplatDir = os.path.join(NeLRootDir, os.path.normcase(Targets["XplatTools"]["BuildDir"]))
	export("RC_TOOLS_XPLAT_DIR_LINUX", os.path.join(xplatDir, "release"))
	# The service dashboard the shard scripts open: servdash_gui, or servdash_cli in the console. "auto" (the default)
	# is decided when the script runs: servdash_cli on WSL and without a display, servdash_gui with one
	headless = NeLConfig["Headless"]
	if headless is True:
		export("RC_HEADLESS", "1")
	elif headless is False:
		export("RC_HEADLESS", "0")
	else:
		export("RC_HEADLESS", "auto")
	export("RC_EXEDLL_PROJECTS", "")
	# Important so the build pipeline can locate the workspace project
	export("PYTHONPATH", os.path.join(NelRootDir, "leveldesign/workspace"))
	lines.append('[ -f ' + Q(os.path.join(NeLConfigDir, "web_config.sh")) + ' ] && . ' + Q(os.path.join(NeLConfigDir, "web_config.sh")))
	lines.append('. ' + Q(NeLRcLib))
	WriteScript(NeLPathScript, lines, False)

def GeneratePatchVersionScript():
	WriteScript(NeLPatchVersionScript, [
		'if [ -z "$RC_ROOT" ]; then . ' + Q(NeLPathScript) + '; fi',
		'if [ -z "$RC_CLIENT_PATCH_VERSION" ]; then',
		'\t"$RC_PYTHON3" "$RC_CODE_DIR/tool/quick_start/patch_version.py" || return 1',
		'\t. ' + Q(NeLPatchVersionSetScript),
		'fi' ], False)

def GenerateEnv(file, buildDir, tc, title):
	WriteScript(file, [
		"# " + title,
		". " + Q(NeLPathScript),
		"export RC_BUILD_DIR=" + Q(buildDir),
		"export RC_GENERATOR=" + Q(tc["Generator"]) if "Generator" in tc else "",
		'cd "$RC_BUILD_DIR" || exit 1' ], False)

def GenerateTerminal(file, envScript, title):
	WriteScript(file, [
		". " + Q(envScript),
		'rc_title ' + Q("Terminal - " + title),
		'exec "${SHELL:-/bin/bash}"' ])

def GenerateCMakeCreate(file, envScript, spec, target, buildDir):
	opts = GenerateCMakeOptions(spec, target, buildDir)
	lines = [
		". " + Q(envScript),
		"rc_title " + Q("Configure - " + target["DisplayName"]),
		"rc_check_tools git cmake ninja || exit 1",
		# the tree is emptied, like the Windows configure scripts do: nothing of an earlier configuration is left
		"rc_step rc_erase_dir \"$RC_BUILD_DIR\" || exit 1",
		"rc_step cmake \\" ]
	for i in range(len(opts)):
		lines.append("\t" + Q(opts[i]) + (" \\" if i + 1 < len(opts) else " || exit 1"))
	lines.append("exit 0")
	WriteScript(file, lines)

def GenerateBuild(file, envScript, target):
	WriteScript(file, [
		". " + Q(envScript),
		"rc_title " + Q("Build - " + target["DisplayName"]),
		"rc_check_tools git cmake ninja || exit 1",
		"rc_step . " + Q(NeLPatchVersionScript) + " || exit 1",
		'if [ ! -f CMakeCache.txt ]; then echo "ERROR: This build project has not been configured yet" >&2; exit 1; fi',
		'rc_step cmake -DNL_VERSION_PATCH="$RC_CLIENT_PATCH_VERSION" -DNL_VERSION_BUILD="$RC_BUILD_NUMBER" . || exit 1',
		'rc_step ninja -j"$RC_PARALLEL" || exit 1',
		'exit 0' ])

BatchSteps = { "clean_all": [], "rebuild_all": [], "build_all": [], "build_game": [], "build_game_dev": [] }

def ConfigureTarget(spec, name, target):
	if not "Toolchain" in target or not target["Toolchain"]:
		return None
	res = { }
	tc = NeLToolchains[target["Toolchain"]]
	safeName = name.replace("/", "_")
	relPath = os.path.join(NeLBuildDirName, os.path.normcase(name))
	buildDir = os.path.join(NeLRootDir, relPath)
	MakeDirs(buildDir)
	res["BuildScriptDir"] = NeLBuildDirName
	res["BuildDir"] = relPath.replace("\\", "/")
	res["Toolchain"] = target["Toolchain"]
	res["Generator"] = "Ninja"
	if NeLLinuxQt:
		res["Qt"] = NeLLinuxQt
	envScript = os.path.join(NeLBuildDir, safeName + "_env.sh")
	configureScript = os.path.join(NeLBuildDir, safeName + "_configure.sh")
	buildScript = os.path.join(NeLBuildDir, safeName + "_build.sh")
	title = target["DisplayName"] + " - " + tc["DisplayName"]
	GenerateEnv(envScript, buildDir, tc, title)
	GenerateTerminal(os.path.join(NeLBuildDir, safeName + "_terminal.sh"), envScript, title)
	GenerateCMakeCreate(configureScript, envScript, spec, target, buildDir)
	GenerateBuild(buildScript, envScript, target)
	BatchSteps["clean_all"] += [ configureScript ]
	BatchSteps["rebuild_all"] += [ configureScript, buildScript ]
	BatchSteps["build_all"] += [ buildScript ]
	if spec == NeLSpecServer or spec == NeLSpecClient:
		BatchSteps["build_game"] += [ buildScript ]
		BatchSteps["build_game_dev"] += [ buildScript ]
	if spec == NeLSpecTools:
		BatchSteps["build_game_dev"] += [ buildScript ]
	return res

# *** Cross-platform tools: the Rust crates, built natively with cargo, no CMake ***

def ConfigureXplatTools():
	if not shutil.which("cargo"):
		print("WARNING: cargo was not found, servdash_cli will not be built (apt install cargo)")
		return None
	res = { }
	relPath = os.path.join(NeLBuildDirName, NeLXplatBuildName)
	buildDir = os.path.join(NeLRootDir, relPath)
	MakeDirs(buildDir)
	res["BuildScriptDir"] = NeLBuildDirName
	res["BuildDir"] = relPath.replace("\\", "/")
	res["Tools"] = NeLXplatTools
	envScript = os.path.join(NeLBuildDir, NeLXplatBuildName + "_env.sh")
	buildScript = os.path.join(NeLBuildDir, NeLXplatBuildName + "_build.sh")
	title = "Ryzom Core Cross-Platform Tools (cargo)"
	WriteScript(envScript, [
		"# " + title,
		". " + Q(NeLPathScript),
		"export RC_BUILD_DIR=" + Q(buildDir),
		"export CARGO_TARGET_DIR=" + Q(buildDir),
		'cd "$RC_BUILD_DIR" || exit 1' ], False)
	GenerateTerminal(os.path.join(NeLBuildDir, NeLXplatBuildName + "_terminal.sh"), envScript, title)
	lines = [ ". " + Q(envScript), "rc_title " + Q("Build - " + title), "rc_check_tools cargo || exit 1" ]
	for crate in NeLXplatTools:
		lines.append("rc_step cargo build --release --manifest-path " + Q(os.path.join(NeLCodeDir, crate, "Cargo.toml")) + " || exit 1")
	lines.append("exit 0")
	WriteScript(buildScript, lines)
	BatchSteps["rebuild_all"] += [ buildScript ]
	BatchSteps["build_all"] += [ buildScript ]
	BatchSteps["build_game_dev"] += [ buildScript ]
	return res

def WriteBatch(name, title, steps):
	lines = [
		". " + Q(NeLPathScript),
		"rc_title " + Q(title) ]
	for step in steps:
		lines.append("bash " + Q(step) + " || exit 1")
	lines += [
		"rc_title " + Q(title + ": Ready"),
		'echo "OK" > "$RC_ROOT/.nel/code_build.tag"',
		'echo Ready' ]
	WriteScript(os.path.join(NeLRootDir, "code_" + name + ".sh"), lines)

MakeDirs(NeLBuildDir)
Targets["Native"]["client_dev"] = ConfigureTarget(NeLSpecClient, "client_dev", { "Toolchain": NeLToolchainName, "Config": NeLToolchainNative, "DisplayName": "Ryzom Core Client DEV" })
Targets["Native"]["server_dev"] = ConfigureTarget(NeLSpecServer, "server_dev", { "Toolchain": NeLToolchainName, "Config": NeLToolchainNative, "DisplayName": "Ryzom Core Server DEV" })
Targets["Native"]["tools"] = ConfigureTarget(NeLSpecTools, "tools", { "Toolchain": NeLToolchainName, "Config": NeLToolchainNative, "DisplayName": "Ryzom Core Tools DEV" })
Targets["Native"]["samples"] = None
Targets["XplatTools"] = ConfigureXplatTools()

GeneratePathScript()
GeneratePatchVersionScript()

WriteBatch("configure_clean_all", "Ryzom Core: Code Configure", BatchSteps["clean_all"])
WriteBatch("configure_rebuild_all", "Ryzom Core: Code Configure Rebuild All", BatchSteps["rebuild_all"])
WriteBatch("build_all", "Ryzom Core: Build All", BatchSteps["build_all"])
WriteBatch("build_game", "Ryzom Core: Build Game", BatchSteps["build_game"])
WriteBatch("build_game_dev", "Ryzom Core: Build Game Dev", BatchSteps["build_game_dev"])

with open(os.path.join(NeLConfigDir, "targets_" + NeLHostId + "_" + NeLPlatformId + ".json"), 'w') as fo:
	json.dump(Targets, fo, indent=2)

# *** Summary ***

print()
print("Build targets (" + NeLTc["DisplayName"] + "):")
for name in [ "client_dev", "server_dev", "tools" ]:
	target = Targets["Native"][name]
	if target:
		addtl = ", Ninja"
		if "LuaVersion" in NeLTc:
			addtl += ", Lua " + str(NeLTc["LuaVersion"] // 100) + "." + str(NeLTc["LuaVersion"] % 100)
		if NeLLinuxQt:
			addtl += ", Qt " + NeLLinuxQt[2:]
		if "HasMsQuic" in NeLTc and name != "tools":
			addtl += ", MsQuic"
		print("  " + name + ": " + target["BuildDir"] + addtl)
if Targets["XplatTools"]:
	print("  tools_xplat: " + Targets["XplatTools"]["BuildDir"] + " (cargo, " + ", ".join(NeLXplatTools) + ")")
else:
	print("  tools_xplat: NOT FOUND")
if not NeLLinuxQt:
	print("WARNING: No Qt development files were found (qtbase5-dev); the tools and the service dashboard GUI need one")
if not NeLHasAssimp:
	print("NOTE: assimp was not found, the tools are configured without it (apt install libassimp-dev)")
if not "LuaVersion" in NeLTc:
	print("WARNING: luabind (ryzom/luabind fork in /usr/local) and Lua development files were not found, see linux/check_packages.sh")
print()
if NeLConfig["Headless"] is True:
	print("Service dashboard: servdash_cli in the console (Headless)")
elif NeLConfig["Headless"] is False:
	print("Service dashboard: servdash_gui (Headless is false in .nel/config.json)")
else:
	print("Service dashboard: servdash_cli on WSL and without a display, servdash_gui otherwise (Headless in .nel/config.json: true or false to force one)")

# end of file
