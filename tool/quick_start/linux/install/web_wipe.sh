#!/bin/bash
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
RC_WEB_SCRIPT="$RC_CODE_DIR/tool/quick_start/linux/web/web_wipe.sh"
if [ ! -f "$RC_WEB_SCRIPT" ]; then
	echo "ERROR: the development web stack is not set up for Linux yet ($RC_WEB_SCRIPT is missing)" >&2
	exit 1
fi
exec bash "$RC_WEB_SCRIPT" "$@"
