#!/bin/bash
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
cd "$RC_ROOT/pipeline/client_dev_live" || exit 1
export PATH="$RC_CLIENT_DIRS_RELEASE:${RC_EXTERNAL_BIN_DIRS:+$RC_EXTERNAL_BIN_DIRS:}$PATH"
# The client listens for nel_mcp (_client_mcp.sh, .mcp.json) as client_dev_live, then client_dev_liveb... for more of them
# What it shows is written by the players and web pages of the public shard: untrusted, so no --ctrl-trusted here
RC_CLIENT=$(rc_find_in "$RC_CLIENT_DIRS_RELEASE" ryzom_client_dev)
if [ -z "$RC_CLIENT" ]; then
	echo "ERROR: ryzom_client_dev was not found in $RC_CLIENT_DIRS_RELEASE, build the client first (code_build_game_dev.sh)" >&2
	exit 1
fi
if [ "${1:-}" = "--mcp" ]; then
	nohup "$RC_CLIENT" "--ctrl-listen=client_dev_live#" "$@" > /dev/null 2>&1 &
	disown
else
	exec "$RC_CLIENT"
fi
