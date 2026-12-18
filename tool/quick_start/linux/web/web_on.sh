#!/bin/bash
# Starts the development web stack of this root in the service dashboard: MariaDB, PHP-CGI and nginx of the host, as
# processes of this user bound to 127.0.0.1, with the configuration configure_web.py wrote in pipeline/shard_dev/web
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RC_ROOT="${RC_ROOT:-$(cd "$HERE/../../../../.." && pwd)}"
export RC_ROOT
RC_WEB_DIR="${RC_WEB_DIR:-$RC_ROOT/pipeline/shard_dev/web}"
if [ ! -f "$RC_WEB_DIR/web_dash.ini" ]; then
	echo "ERROR: $RC_WEB_DIR/web_dash.ini was not found, run _configure.sh to configure the web" >&2
	exit 1
fi
. "$RC_ROOT/.nel/web_config.sh" || exit 1
for d in "$RC_WEB_DIR/nginx/logs" "$RC_ROOT/save" "$RC_ROOT/save/dev" "$RC_ROOT/save/dev/mysql" "$RC_ROOT/save/dev/www"; do
	[ -d "$d" ] || mkdir "$d" || exit 1
done
: > "$RC_WEB_DIR/nginx/logs/access.log"
: > "$RC_WEB_DIR/nginx/logs/error.log"
bash "$HERE/mariadb_setup.sh" || exit 1
exec bash "$RC_ROOT/_servdash.sh" "$RC_WEB_DIR/web_dash.ini"
