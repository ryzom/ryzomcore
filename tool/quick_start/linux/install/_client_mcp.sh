#!/bin/bash
# The Model Context Protocol server of the clients, nel_mcp, for an agent such as Claude Code: .mcp.json in this
# directory starts it. It serves every client with a control endpoint running for this user, such as the ones
# client_dev.sh and client_dev_live.sh open (client_dev, then client_devb...): their state, log and commands, their
# screen, and the methods that drive them. It launches clients itself only with a profile (nel_mcp --profile=<file>),
# see the client control page of the wiki. It is the nel_mcp of the client build, never another one on PATH; not having
# built it is an error: build the client first (code_build_game_dev.sh). Its log and its crash reports go to
# pipeline/client_dev, beside the logs of the clients.
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
RC_NEL_MCP=$(rc_find_in "$RC_CLIENT_DIRS_RELEASE" nel_mcp)
if [ -z "$RC_NEL_MCP" ]; then
	echo "nel_mcp is in none of $RC_CLIENT_DIRS_RELEASE: build the client first (code_build_game_dev.sh)" >&2
	exit 1
fi
exec "$RC_NEL_MCP" "--log-dir=$RC_ROOT/pipeline/client_dev" "$@"
