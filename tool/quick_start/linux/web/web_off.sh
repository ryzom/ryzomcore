#!/bin/bash
# Stops the development web stack of this root, when it runs outside of its service dashboard
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RC_ROOT="${RC_ROOT:-$(cd "$HERE/../../../../.." && pwd)}"
RC_WEB_DIR="${RC_WEB_DIR:-$RC_ROOT/pipeline/shard_dev/web}"
NGINX=$(command -v nginx || echo /usr/sbin/nginx)
if [ -f "$RC_WEB_DIR/nginx/logs/nginx.pid" ]; then
	"$NGINX" -p "$RC_WEB_DIR/nginx/" -c conf/nginx.conf -s stop
fi
ADMIN=$(command -v mariadb-admin || command -v mysqladmin)
if [ -f "$RC_WEB_DIR/mysql.pid" ] && kill -0 "$(cat "$RC_WEB_DIR/mysql.pid")" 2>/dev/null; then
	"$ADMIN" -u root -h 127.0.0.1 -P 9040 --protocol=tcp shutdown
fi
# php-cgi of this root only
pkill -f "$RC_WEB_DIR/php/php.ini" 2>/dev/null
exit 0
