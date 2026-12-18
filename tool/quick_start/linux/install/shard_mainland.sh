#!/bin/bash
RC_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$RC_HERE/.nel/path_config.sh" || exit 1
cd "$RC_ROOT/pipeline/shard_dev" || exit 1
export PATH="$RC_SERVER_DIRS_RELEASE:${RC_EXTERNAL_BIN_DIRS:+$RC_EXTERNAL_BIN_DIRS:}$PATH"
exec bash "$RC_ROOT/_servdash.sh" start_mainland.ini
