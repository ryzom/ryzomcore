#!/bin/bash
# A shell in the build pipeline folder, with the tools on PATH
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
export RC_TOOLS_DIRS="$RC_TOOLS_DIRS_RELEASE"
export PATH="${RC_PATH:+$RC_PATH:}$RC_TOOLS_DIRS:${RC_EXTERNAL_BIN_DIRS:+$RC_EXTERNAL_BIN_DIRS:}$RC_PYTHON3_DIR:$PATH"
if [ -n "$RC_QT_PLUGIN_DIR" ]; then
	export QT_PLUGIN_PATH="$RC_QT_PLUGIN_DIR"
fi
cd "$RC_CODE_DIR/nel/tools/build_gamedata" || exit 1
ls *.sh *.py 2> /dev/null
exec "${SHELL:-/bin/bash}"
