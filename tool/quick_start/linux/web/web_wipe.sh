#!/bin/bash
# Wipes the development web of this root: stops it, and removes the database, the web configuration of this root
# (RC_WEB_DIR) and the configuration the web setup wrote into code/web/public_php
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RC_ROOT="${RC_ROOT:-$(cd "$HERE/../../../../.." && pwd)}"
RC_WEB_DIR="${RC_WEB_DIR:-$RC_ROOT/pipeline/shard_dev/web}"
RC_CODE_DIR="${RC_CODE_DIR:-$RC_ROOT/code}"
bash "$HERE/web_off.sh"
rm -rf "$RC_ROOT/pipeline/shard_dev/mysql" "$RC_WEB_DIR"
for f in config.php is_installed db_version_lib db_version_shard db_version_tool db_version_web db_version_ring role_service role_support role_admin role_domain config_user.php; do
	rm -f "$RC_CODE_DIR/web/public_php/$f"
done
