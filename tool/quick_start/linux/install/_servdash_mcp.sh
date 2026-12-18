#!/bin/bash
# The Model Context Protocol server of the service dashboard, for an agent such as Claude Code: .mcp.json in this
# directory starts it. It serves every dashboard running for this user (the shards opened with shard_*.sh, web_on.sh) and
# can start one from its ini in pipeline/shard_dev; servdash_gui or servdash_cli, as _servdash.sh chooses. The
# dashboards keep running when the agent leaves.
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
cd "$RC_ROOT/pipeline/shard_dev" || exit 1
export PATH="$RC_SERVER_DIRS_RELEASE:${RC_EXTERNAL_BIN_DIRS:+$RC_EXTERNAL_BIN_DIRS:}$PATH"
exec bash "$RC_ROOT/_servdash.sh" --mcp "$@"
