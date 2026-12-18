#!/bin/bash
# Ryzom Core Configuration for a Linux host. Run it from the root folder of the quick start package:
#   bash code/tool/quick_start/linux/configure.sh
# It sets up the buildsite configuration (.nel), detects the native GCC toolchain, generates the build scripts
# (build_linux) and the launchers in the root, and runs the build pipeline setup, like win32/configure.bat does on
# Windows. Everything is built natively: no Docker, no Wine, no externals package. The packages come from the package
# manager of the host (see linux/check_packages.sh, which names the missing ones and installs nothing).
#
# Environment: RC_SKIP_PACKAGE_CHECK=1 skips the package check, RC_CONFIGURE_SKIP_PIPELINE=1 skips the
# game data build steps after the setup.

RC_SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RC_QS_DIR="$(dirname "$RC_SELF_DIR")"
. "$RC_SELF_DIR/rc_lib.sh"

echo "-------"
echo "--- Ryzom Core Configuration (Linux)"
echo "-------"
echo
echo "This script will set up the buildsite configuration, and create needed directories."
echo

# The root is the current folder when it is a quick start root, else the one this script is in
RC_ROOT_TEMP="$(pwd)"
if [ ! -f "$RC_ROOT_TEMP/code/tool/quick_start/linux/configure.sh" ]; then
	RC_ROOT_TEMP="$(cd "$RC_QS_DIR/../../.." && pwd)"
fi
if [ ! -f "$RC_ROOT_TEMP/code/tool/quick_start/linux/configure.sh" ]; then
	echo "ERROR: Run this script from the root folder of the quick start package" >&2
	exit 1
fi
cd "$RC_ROOT_TEMP" || exit 1
export RC_ROOT="$RC_ROOT_TEMP"
export RC_ROOT_FW="$RC_ROOT"
export RC_CODE_DIR="$RC_ROOT/code"
RC_ROOT_NAME="$(basename "$RC_ROOT")"
title() {
	rc_title "$1"
}
title "Ryzom Core Configuration"

if [ "$(uname -s)" != "Linux" ]; then
	echo "ERROR: This configuration is for a Linux host" >&2
	exit 1
fi

# A previous configuration keeps the Python 3 it found, else the one of the host runs the quick start and the pipeline
if [ -f .nel/path_config.sh ]; then
	. .nel/path_config.sh
fi
rc_mkdirs "$RC_ROOT/.nel" || exit 1
if [ -z "$RC_PYTHON3" ] || ! command -v "$RC_PYTHON3" > /dev/null 2>&1; then
	RC_PYTHON3="$(command -v python3)"
fi
if [ -z "$RC_PYTHON3" ]; then
	echo "ERROR: python3 was not found (sudo apt install python3)" >&2
	exit 1
fi
export RC_PYTHON3

# What is installed, and what is not
if [ -z "$RC_SKIP_PACKAGE_CHECK" ]; then
	bash "$RC_SELF_DIR/check_packages.sh"
	if [ $? -ne 0 ]; then
		echo
		echo "ERROR: Install the packages above and run this script again (RC_SKIP_PACKAGE_CHECK=1 skips this check)" >&2
		exit 1
	fi
	echo
fi

cd "$RC_QS_DIR" || exit 1
RC_SUMMARY_FILE="$RC_ROOT/.nel/configure_summary.txt"
"$RC_PYTHON3" configure_linux.py | tee "$RC_SUMMARY_FILE"
[ "${PIPESTATUS[0]}" -eq 0 ] || { echo "ERROR: configure_linux.py failed" >&2; exit 1; }
"$RC_PYTHON3" configure_pipeline.py || echo "WARNING: configure_pipeline.py failed"
"$RC_PYTHON3" configure_web.py || echo "WARNING: configure_web.py failed"

cd "$RC_ROOT" || exit 1
echo
INSTALL_DIR="$RC_ROOT/code/tool/quick_start/linux/install"
for f in "$INSTALL_DIR"/*.sh; do
	cp -f "$f" "$RC_ROOT/" && chmod +x "$RC_ROOT/$(basename "$f")" 2> /dev/null
done
# the Model Context Protocol registration for Claude Code, next to the launchers it names
cp -f "$INSTALL_DIR/.mcp.json" "$RC_ROOT/"
# and the Claude Code agents that go with it
rc_mkdirs "$RC_ROOT/.claude" || exit 1
cp -rf "$RC_ROOT/code/tool/quick_start/win32/install/.claude/." "$RC_ROOT/.claude/"
rc_mkdirs "$RC_ROOT/.nel/tools" || exit 1
for f in "$RC_ROOT"/code/nel/tools/3d/object_viewer/*.cfg "$RC_ROOT"/code/nel/tools/3d/zviewer/*.cfg "$RC_ROOT"/code/ryzom/tools/leveldesign/install/*.cfg "$RC_ROOT"/code/ryzom/tools/leveldesign/install/*.xml; do
	[ -f "$f" ] && cp -f "$f" "$RC_ROOT/.nel/tools/"
done
echo

. "$RC_ROOT/.nel/path_config.sh"

# Build the code again after an upgrade of a root that built it before
if [ -n "$RC_UPGRADE_CONFIGURE" ] && [ -f .nel/code_build.tag ] && command -v git > /dev/null 2>&1 && command -v cmake > /dev/null 2>&1; then
	for t in client_dev server_dev tools; do
		bash "$RC_ROOT/build_linux/${t}_build.sh" || echo "WARNING: building $t failed"
	done
fi

# The build pipeline
export PATH="$RC_TOOLS_DIRS_RELEASE:$RC_EXTERNAL_BIN_DIRS:$PATH"
title "Ryzom Core Configuration: Build Pipeline Setup"
cd "$RC_CODE_DIR/nel/tools/build_gamedata" || exit 1
RC_PIPELINE_OK=1
"$RC_PYTHON3" 0_setup.py -p || { echo "WARNING: The build pipeline setup (0_setup.py -p) failed"; RC_PIPELINE_OK=0; }

RC_TOOLS_BUILT=1
for tool in ryzom_patchman_service sheets_packer_shard panoply_maker; do
	command -v "$tool" > /dev/null 2>&1 || RC_TOOLS_BUILT=0
done
cd "$RC_ROOT" || exit 1
if [ $RC_TOOLS_BUILT -eq 0 ]; then
	echo
	echo "NOTE: The tools are not built yet. Run code_build_game_dev.sh to build everything (code_configure_rebuild_all.sh configures the"
	echo "trees anew first), and run this script again to build the game data."
elif [ -n "$RC_CONFIGURE_SKIP_PIPELINE" ]; then
	echo "NOTE: RC_CONFIGURE_SKIP_PIPELINE is set, the game data is not built"
elif [ $RC_PIPELINE_OK -eq 1 ]; then
	echo "Using locally built tools"
	cd "$RC_CODE_DIR/nel/tools/build_gamedata" || exit 1
	# a step that fails is reported and the next one still runs: the game data build for Linux is under development
	step() {
		title "Ryzom Core Configuration: Build Pipeline: $1"
		shift
		"$RC_PYTHON3" "$@" || echo "WARNING: $* failed"
	}
	if [ ! -f "$RC_ROOT/pipeline/install/data_leveldesign/sheet_id.bin" ]; then
		RC_PIPELINE_PROJECTS="common/gamedev common/data_common common/sound common/leveldesign common/exedll $RC_EXEDLL_PROJECTS shard/data_language shard/data_leveldesign shard/data_shard"
		step "Export" 1_export.py -ipj $RC_PIPELINE_PROJECTS
		step "Build" 2_build.py -ipj $RC_PIPELINE_PROJECTS
		step "Install" 3_install.py
		step "World Editor Data" a1_worldedit_data.py
	fi
	(cd "$RC_ROOT" && bash "$RC_ROOT/copy_dds_to_interfaces.sh")
	step "Client DEV" b1_client_dev.py
	step "Shard Data" b2_shard_data.py
	step "Shard DEV" b3_shard_dev.py
	cd "$RC_ROOT" || exit 1
fi

echo
title "Ryzom Core Configuration: Summary"
sed -n '/^Build targets/,$p' "$RC_SUMMARY_FILE"
echo
title "Ryzom Core Configuration: Ready"
echo "To rebuild the client, server and tools from source with the current configuration, run the code_configure_rebuild_all.sh script."
echo
echo "Ready"

# end of file
