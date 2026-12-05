
# Tests the Qt choice of the quick start (find_external.py): the folder markers, the first Qt of an order that the
# prefix paths have, and the comparison of the Qt in the cache of a build tree with the Qt folder the configuration
# gives it, spelled in the ways a cache and a toolchain override can spell it. Standard library only, made-up folders;
# the real externals as well when they are there.
#   "%RC_PYTHON3_DIR%\python" "%RC_CODE_DIR%\tool\quick_start\test_qt_choice.py"
# Prints every check; exit code 1 when one fails.

import json, os, shutil, sys, tempfile
sys.path.append(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))

from quick_start.find_external import *

Failures = 0

def Check(what, got, expected):
	global Failures
	if got != expected:
		Failures += 1
	print(("ok: " if got == expected else "FAILED: ") + what + ": " + repr(got) + ("" if got == expected else ", expected " + repr(expected)))

Markers = {
	"qt5": "bin/Qt5Core.dll",
	"qt5_static": "lib/cmake/Qt5Widgets/Qt5Widgets_QWindowsVistaStylePlugin_Import.cpp",
	"qt6": "bin/Qt6Core.dll",
	"qt6_static": "lib/cmake/Qt6Gui/Qt6QWindowsIntegrationPluginDependencies.cmake"
}

fi = open(os.path.join(os.path.dirname(os.path.realpath(__file__)), "config_default.json"), "r")
native = json.load(fi)["Toolchain"]["Native"]
fi.close()

tmp = tempfile.mkdtemp(prefix="qt_choice_")
try:
	# made-up Qt folders that hold only their marker, the static ones listed first
	fake = {}
	for name in Markers:
		fake[name] = os.path.join(tmp, "ext", name)
		os.makedirs(os.path.dirname(os.path.join(fake[name], Markers[name])))
		open(os.path.join(fake[name], Markers[name]), "w").close()
	for name in Markers:
		Check("the folder " + name + " has the marker of", [ other for other in Markers if len(FilterExternalDirs([ other ], [ fake[name] ])) ], [ name ])
	prefix = [ fake["qt6_static"], fake["qt5_static"], fake["qt6"], fake["qt5"] ]
	Check("Native/Qt", FindQtDir(native["Qt"], prefix), (fake["qt6"], "qt6"))
	Check("Native/GameQt", FindQtDir(native["GameQt"], prefix), (fake["qt6_static"], "qt6_static"))
	Check("Native/GameQt without qt6_static", FindQtDir(native["GameQt"], [ fake["qt5_static"], fake["qt6"], fake["qt5"] ]), (fake["qt5_static"], "qt5_static"))
	Check("Native/GameQt with no static Qt", FindQtDir(native["GameQt"], [ fake["qt6"], fake["qt5"] ]), (None, None))
	Check("Native/Qt without qt6", FindQtDir(native["Qt"], [ fake["qt6_static"], fake["qt5_static"], fake["qt5"] ]), (fake["qt5"], "qt5"))
	Check("qt6_static, with the shared qt6 too", FindQtDir([ "qt6_static", "qt6" ], prefix), (fake["qt6_static"], "qt6_static"))
	Check("Native/Qt with no shared Qt", FindQtDir(native["Qt"], [ fake["qt6_static"], fake["qt5_static"] ]), (None, None))
	Check("PrefixQt", PrefixQt([ fake["qt6"] ])[0], fake["qt6"])

	# the Qt of a tree, from the cache that CMake writes (forward slashes), against the Qt folder of the configuration
	def Cache(lines):
		tree = tempfile.mkdtemp(dir=tmp)
		fo = open(os.path.join(tree, "CMakeCache.txt"), "w")
		fo.write("\n".join(lines) + "\n")
		fo.close()
		return TreeQt(tree)
	qt6 = fake["qt6"]
	core6 = qt6.replace("\\", "/") + "/lib/cmake/Qt6Core"
	tree6 = Cache([ "WITH_QT5:BOOL=OFF", "WITH_QT6:BOOL=ON", "Qt6Core_DIR:PATH=" + core6 ])
	Check("the tree's Qt is shown as its folder", tree6[1], "Qt 6 from " + os.path.normpath(qt6))
	spellings = [ qt6, qt6 + os.sep, qt6 + "/", qt6.replace("\\", "/"), os.path.join(qt6, "."), os.path.join(qt6, "bin", ".."), qt6 + os.sep + os.sep ]
	if os.name == "nt":
		spellings += [ qt6.upper(), qt6.lower() ]
	for spelling in spellings:
		Check("the same Qt, configured as " + spelling, SameQt(tree6[0], spelling), True)
	Check("a package folder elsewhere in the Qt folder (lib64)", SameQt(qt6.replace("\\", "/") + "/lib64/cmake/Qt6Core", qt6), True)
	Check("another Qt folder", SameQt(tree6[0], fake["qt5"]), False)
	Check("a folder whose name starts like it", SameQt(tree6[0], qt6[:-1]), False)
	Check("the same version in other externals", SameQt(tree6[0], os.path.join(tmp, "ext2", "qt6")), False)
	Check("a tree with Qt, a configuration without", SameQt(tree6[0], None), False)
	treeNone = Cache([ "WITH_QT5:BOOL=OFF", "WITH_QT6:BOOL=OFF" ])
	Check("a tree without Qt", treeNone, (None, "no Qt"))
	Check("without Qt both", SameQt(treeNone[0], None), True)
	Check("a tree without Qt, a configuration with", SameQt(treeNone[0], qt6), False)
	treeNotFound = Cache([ "WITH_QT6:BOOL=ON", "Qt6Core_DIR:PATH=Qt6Core_DIR-NOTFOUND" ])
	Check("a tree whose Qt was not found", treeNotFound, (None, "Qt 6, which it did not find"))
	Check("a tree whose Qt was not found, a configuration with", SameQt(treeNotFound[0], qt6), False)
	Check("a tree with both", Cache([ "WITH_QT5:BOOL=ON", "WITH_QT6:BOOL=ON", "Qt6Core_DIR:PATH=" + core6 ]), (None, "Qt 6 and Qt 5 together"))
	Check("a tree that is not configured", TreeQt(os.path.join(tmp, "no_tree")), None)
finally:
	shutil.rmtree(tmp)

# the real externals, when they are there: every Qt folder has its own marker only
external = "C:\\2026q4_external_v143_x64"
if os.path.isdir(external):
	for name in Markers:
		if os.path.isdir(os.path.join(external, name)):
			Check("the externals' " + name + " has the marker of", [ other for other in Markers if len(FilterExternalDirs([ other ], [ os.path.join(external, name) ])) ], [ name ])
else:
	print("not checked: the externals are not at " + external)

print()
print((str(Failures) + " check(s) failed") if Failures else "All checks passed")
sys.exit(1 if Failures else 0)

# end of file
