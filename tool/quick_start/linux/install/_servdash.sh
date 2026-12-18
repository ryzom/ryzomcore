#!/bin/bash
# Opens the service dashboard on the shard ini given, from the shard directory.
# servdash_gui (built with the tools) opens in its own window when the host has a display. On WSL and on any host
# without a display (no DISPLAY or WAYLAND_DISPLAY) servdash_cli (built with the cross-platform tools,
# build_linux/tools_xplat) runs in this console instead: F10 detaches and the services keep running, the same command
# attaches again, and `servdash_cli --list` names every dashboard running. "Headless" in .nel/config.json forces one of
# them: true is servdash_cli, false is servdash_gui, "auto" (the default) is the rule above.
# Neither of them being built is an error: build the tools first (code_build_game_dev.sh).
# With --mcp as the first argument the chosen tool runs in this console as the Model Context Protocol server (see
# _servdash_mcp.sh and .mcp.json).
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
if rc_headless; then
	RC_DASH=$(rc_find_in "$RC_TOOLS_XPLAT_DIR_LINUX" servdash_cli)
	if [ -z "$RC_DASH" ]; then
		echo "ERROR: servdash_cli was not found in $RC_TOOLS_XPLAT_DIR_LINUX, build it with code_build_game_dev.sh first" >&2
		exit 1
	fi
	exec "$RC_DASH" "$@"
fi
RC_DASH=$(rc_find_in "$RC_TOOLS_DIRS_RELEASE" servdash_gui)
if [ -z "$RC_DASH" ]; then
	echo "ERROR: servdash_gui was not found in $RC_TOOLS_DIRS_RELEASE, build the tools with code_build_game_dev.sh first" >&2
	exit 1
fi
if [ -n "$RC_QT_PLUGIN_DIR" ]; then
	export QT_PLUGIN_PATH="$RC_QT_PLUGIN_DIR"
fi
if [ "$1" = "--mcp" ]; then
	exec "$RC_DASH" "$@"
fi
nohup "$RC_DASH" "$@" > /dev/null 2>&1 &
disown
