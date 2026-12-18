#!/bin/bash
# A shell where the tools run where they are built: PATH has the tools build, QT_PLUGIN_PATH the plugins of its Qt
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
export RC_TOOLS_DIRS="$RC_TOOLS_DIRS_RELEASE"
export PATH="${RC_PATH:+$RC_PATH:}$RC_TOOLS_DIRS:${RC_EXTERNAL_BIN_DIRS:+$RC_EXTERNAL_BIN_DIRS:}$PATH"
if [ -n "$RC_QT_PLUGIN_DIR" ]; then
	export QT_PLUGIN_PATH="$RC_QT_PLUGIN_DIR"
fi
cd "$RC_ROOT/.nel/tools" || exit 1
ls "$RC_ROOT/build_linux/tools/bin" | head -50
exec "${SHELL:-/bin/bash}"
