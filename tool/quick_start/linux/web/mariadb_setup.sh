#!/bin/sh
# Creates the development database of this root in pipeline/shard_dev/mysql the first time, with the MariaDB of the
# host (a process of this user, never the service of the host): phpMyAdmin tables, no anonymous users, and the
# shard user. Needs RC_ROOT and RC_MYSQL_PASSWORD (.nel/path_config.sh and .nel/web_config.sh).
: "${RC_ROOT:?RC_ROOT is not set, source .nel/path_config.sh first}"
: "${RC_MYSQL_PASSWORD:?RC_MYSQL_PASSWORD is not set, source .nel/web_config.sh first}"
HERE=$(cd "$(dirname "$0")" && pwd)
DATA="$RC_ROOT/pipeline/shard_dev/mysql"
FILES="$RC_ROOT/pipeline/shard_dev/mysql_files"
WEB="$RC_ROOT/pipeline/shard_dev/web"
# the unix socket cannot live on a drive of Windows
SOCK="${XDG_RUNTIME_DIR:-/tmp}/ryzomcore_mysql_9040.sock"
echo "MariaDB on 127.0.0.1:9040"
if [ -f "$DATA/rc_setup_done" ]; then
	exit 0
fi
INSTALL=$(command -v mariadb-install-db || command -v mysql_install_db)
SERVER=$(command -v mariadbd || command -v mysqld || echo /usr/sbin/mariadbd)
ADMIN=$(command -v mariadb-admin || command -v mysqladmin)
CLIENT=$(command -v mariadb || command -v mysql)
[ -n "$INSTALL" ] || { echo "ERROR: mariadb-install-db was not found: sudo apt install mariadb-server" >&2; exit 1; }
if [ -d "$DATA" ]; then
	echo "removing an unfinished setup in $DATA"
	rm -rf "$DATA"
fi
for d in "$DATA" "$FILES" "$WEB"; do
	[ -d "$d" ] || mkdir "$d" || exit 1
done
SQL="$CLIENT -u root -h 127.0.0.1 -P 9040 --protocol=tcp"
"$INSTALL" --no-defaults --datadir="$DATA" --basedir=/usr --auth-root-authentication-method=normal --skip-test-db || exit 1
"$SERVER" --no-defaults --bind-address=127.0.0.1 --port=9040 --datadir="$DATA" --socket="$SOCK" --pid-file="$WEB/mysql.pid" --secure-file-priv="$FILES" --character-set-server=utf8mb4 --collation-server=utf8mb4_general_ci &
SERVER_PID=$!
"$ADMIN" -u root -h 127.0.0.1 -P 9040 --protocol=tcp --connect-timeout=2 --wait=30 ping || exit 1
$SQL < "$HERE/../../win32/web/phpmyadmin.sql" || exit 1
$SQL -e "SELECT GROUP_CONCAT(QUOTE(user),'@',QUOTE(host)) INTO @accounts FROM mysql.user WHERE user = ''; EXECUTE IMMEDIATE IFNULL(CONCAT('DROP USER ', @accounts), 'DO 0');" || exit 1
# The database only listens on 127.0.0.1, the shard user is limited to localhost as well. It gets no FILE
# privilege: nothing of the shard reads or writes files through the database
$SQL -e "CREATE USER 'shard_dev'@'localhost' IDENTIFIED BY '$RC_MYSQL_PASSWORD'; GRANT SELECT, INSERT, UPDATE, DELETE ON *.* TO 'shard_dev'@'localhost';" || exit 1
"$ADMIN" -u root -h 127.0.0.1 -P 9040 --protocol=tcp shutdown || exit 1
wait $SERVER_PID
touch "$DATA/rc_setup_done"
