
# This pre-configures the development web stack of this root: the MySQL password (with a batch script that has it
# in the environment), and the configuration of the packaged MariaDB, PHP, nginx and phpMyAdmin under Paths/Web
# (pipeline/shard_dev/web). The programs run from the externals package as they are, nothing is written there.
# The database itself is set up the first time the web is started (win32/web/mariadb_setup.bat).

import sys, os, pathlib, secrets, shutil
sys.path.append(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))

from quick_start.common import *

def EscapeArg(arg):
	return '"' + arg.replace('"', r'\"') + '"'

def ForwardSlashes(path):
	return path.replace("\\", "/")

shardDevDir = os.path.join(NeLRootDir, os.path.normcase("pipeline/shard_dev"))
pathlib.Path(shardDevDir).mkdir(parents=True, exist_ok=True)

# This is the master file for the password
passwordFile = os.path.join(shardDevDir, "rc_mysql_password.txt")
password = os.getenv('RC_MYSQL_PASSWORD')
if password:
	password = password.strip()
if not os.path.isfile(passwordFile):
	if not password:
		password = secrets.token_urlsafe(16).strip()
	fo = open(passwordFile, 'w')
	fo.write(password + '\n')
	fo.close()
else:
	fi = open(passwordFile, 'r')
	password = fi.readline().strip()
	fi.close()

# Generate environment script for web setup
fo = open(os.path.join(NeLConfigDir, "web_config.bat"), 'w')
fo.write("set " + EscapeArg("RC_MYSQL_PASSWORD=" + password) + "\n")
fo.close()

# The same for the shell scripts of a Linux host
IsWindows = os.name == 'nt'
if not IsWindows:
	import shlex
	with open(os.path.join(NeLConfigDir, "web_config.sh"), 'w', newline='\n') as fo:
		fo.write("export RC_MYSQL_PASSWORD=" + shlex.quote(password) + "\n")

def RequireDir(path, what):
	if not os.path.isdir(path):
		sys.exit("ERROR: " + what + " was not found in " + path + ". Extract the externals package to C:\\, or set Paths in .nel/config.json.")

# What the web stack runs from: the externals package on Windows; on Linux the programs of the host (apt: nginx,
# mariadb-server, php-cgi, php-mysql, php-mbstring, php-gd, php-xml, php-curl), which run as processes of this user
# under servdash, bound to 127.0.0.1, and never as services of the host. phpMyAdmin is downloaded (configure_web_linux.py).
if IsWindows:
	RequireDir(NeLMariaDBDir, "MariaDB")
	RequireDir(NeLPHPDir, "PHP")
	RequireDir(NeLNginxDir, "nginx")
	RequireDir(NeLphpMyAdminDir, "phpMyAdmin")
	WebNginxExe = os.path.join(NeLNginxDir, "nginx.exe")
	WebNginxMimeTypes = os.path.join(NeLNginxDir, "conf", "mime.types")
	WebNginxFastCgiParams = os.path.join(NeLNginxDir, "conf", "fastcgi_params")
	WebMysqld = os.path.join(NeLMariaDBDir, "bin", "mysqld.exe")
	WebMysqladmin = os.path.join(NeLMariaDBDir, "bin", "mysqladmin.exe")
	WebPhpCgi = os.path.join(NeLPHPDir, "php-cgi.exe")
	WebPhpIniDevelopment = os.path.join(NeLPHPDir, "php.ini-development")
	WebPmaSourceDir = NeLphpMyAdminDir
else:
	from quick_start.configure_web_linux import *

webPhpDir = os.path.join(NeLWebDir, "php")
webNginxDir = os.path.join(NeLWebDir, "nginx")
webPmaDir = os.path.join(NeLWebDir, "phpmyadmin")
mysqlDataDir = os.path.join(shardDevDir, "mysql")
# The only folder that LOAD_FILE, LOAD DATA and SELECT ... INTO OUTFILE reach (secure-file-priv). Without it they
# reach every file of the developer, for whoever reaches root over 127.0.0.1: other local processes, Docker
# containers and WSL among them. (Root without a password can still move the server's own log files; only a root
# password closes that.)
mysqlFilesDir = os.path.join(shardDevDir, "mysql_files")
for dir in [ webPhpDir, os.path.join(webNginxDir, "conf"), os.path.join(webNginxDir, "logs"), os.path.join(webNginxDir, "temp"), mysqlFilesDir ]:
	pathlib.Path(dir).mkdir(parents=True, exist_ok=True)

# Map of php.ini configuration lines to change
configLines = {
	"max_execution_time = 30": "max_execution_time = 90",
	"max_input_time = 60": "max_input_time = 90",
	"memory_limit = 128M": "memory_limit = 256M",
	"post_max_size = 8M": "post_max_size = 32M",
	"upload_max_filesize = 2M": "upload_max_filesize = 32M",
	";date.timezone =": "date.timezone = UTC",
	";extension=gd2": "extension=gd2",
	";extension=gd": "extension=gd",
	";extension=mbstring": "extension=mbstring",
	";extension=mysqli": "extension=mysqli",
	";extension=pdo_mysql": "extension=pdo_mysql",
}

if not IsWindows:
	# the extensions of a Linux host come from the conf.d folder of the distribution, which php-cgi reads beside this php.ini
	for key in [ ";extension=gd2", ";extension=gd", ";extension=mbstring", ";extension=mysqli", ";extension=pdo_mysql" ]:
		configLines.pop(key, None)
if IsWindows:
	configLines[";extension_dir = \"ext\""] = "extension_dir = \"" + os.path.join(NeLPHPDir, "ext") + "\""
	configLines[";extension=openssl"] = "extension=openssl"

# Generate php.ini from php.ini-development of the packaged PHP, php-cgi reads it with -c
phpIni = os.path.join(webPhpDir, "php.ini")
phpIniDevelopment = WebPhpIniDevelopment
if not os.path.isfile(phpIniDevelopment):
	sys.exit("ERROR: " + phpIniDevelopment + " was not found")
with open(phpIni, 'w') as fo:
	with open(phpIniDevelopment, 'r') as fi:
		for line in fi:
			line = line.strip()
			if line in configLines:
				fo.write(configLines[line] + '\n')
				del configLines[line]
			else:
				fo.write(line + '\n')
	# Remove duplicates
	if ";extension=gd2" in configLines and not ";extension=gd" in configLines:
		del configLines[";extension=gd2"]
	if ";extension=gd" in configLines and not ";extension=gd2" in configLines:
		del configLines[";extension=gd"]
	# Append any remaining lines to php.ini
	if len(configLines) > 0:
		fo.write('\n')
		fo.write('; The following lines were added by configure_web.py\n')
		print("WARNING: The following lines could not be found in php.ini-development and must be configured manually:")
		for line in configLines:
			fo.write(";" + configLines[line] + '\n')
			print("  - " + configLines[line])
		print("Please improve configure_web.py appropriately and submit a pull request.")
		print()
	# php-cgi must not run the file a path only starts with (/login/x.log/x.php running x.log). Written at the
	# end, where it holds whatever the lines above say, so it never depends on the wording of php.ini-development.
	fo.write('\n')
	fo.write('; Added by configure_web.py: run only the script the path names\n')
	fo.write('cgi.fix_pathinfo = 0\n')
	# PHP messages go to a file of their own: through php-cgi they ended in nginx's error.log with the request line,
	# and that line carries the password of a login (the access log leaves those requests out)
	fo.write('error_log = "' + ForwardSlashes(os.path.join(webPhpDir, "php_errors.log")) + '"\n')

# phpMyAdmin reads its configuration from its own folder and writes its cache there, so this root serves a copy of
# the packaged one, refreshed when the package brings another release
def PmaRelease(dir):
	if not os.path.isdir(dir):
		return None
	for name in os.listdir(dir):
		if name.startswith("RELEASE-DATE-"):
			return name
	return None

pmaRelease = PmaRelease(WebPmaSourceDir)
if not pmaRelease:
	sys.exit("ERROR: " + WebPmaSourceDir + " has no RELEASE-DATE file, it does not look like phpMyAdmin")
if PmaRelease(webPmaDir) != pmaRelease:
	if os.path.isdir(webPmaDir):
		print("phpMyAdmin " + pmaRelease[len("RELEASE-DATE-"):] + " replaces the copy in " + webPmaDir)
		shutil.rmtree(webPmaDir)
	shutil.copytree(WebPmaSourceDir, webPmaDir)
pathlib.Path(os.path.join(webPmaDir, "tmp")).mkdir(parents=True, exist_ok=True)

# Generate the phpMyAdmin configuration with its own cookie secret, from the template in the web folder
pmaSecretFile = os.path.join(shardDevDir, "rc_pma_blowfish_secret.txt")
if not os.path.isfile(pmaSecretFile):
	pmaSecret = secrets.token_urlsafe(24) # 32 characters, the length phpMyAdmin expects
	fo = open(pmaSecretFile, 'w')
	fo.write(pmaSecret + '\n')
	fo.close()
else:
	fi = open(pmaSecretFile, 'r')
	pmaSecret = fi.readline().strip()
	fi.close()

pmaTemplate = os.path.join(os.path.dirname(os.path.realpath(__file__)), "win32", "web", "config.inc.php")
pmaPlaceholder = "$cfg['blowfish_secret'] = '';"
with open(pmaTemplate, 'r') as fi:
	pmaConfig = fi.read()
if not pmaPlaceholder in pmaConfig:
	sys.exit("ERROR: The blowfish_secret placeholder was not found in " + pmaTemplate)
pmaConfig = pmaConfig.replace(pmaPlaceholder, "$cfg['blowfish_secret'] = '" + pmaSecret + "';")
if not IsWindows:
	# 'localhost' is the unix socket of the distribution for mysqli on Linux, and it ignores the port: the database of
	# this root listens on 127.0.0.1 only
	pmaConfig = pmaConfig.replace("['host'] = 'localhost';", "['host'] = '127.0.0.1';")
with open(os.path.join(webPmaDir, "config.inc.php"), 'w') as fo:
	fo.write(pmaConfig)

# nginx runs with this root's folder as prefix (-p), for its configuration, logs and temporary files
def FastCgi(indent):
	return [
		# only a .php file that exists goes to php-cgi, never a path below another file
		indent + "try_files      $fastcgi_script_name =404;",
		indent + "fastcgi_pass   127.0.0.1:9041;",
		indent + "fastcgi_index  index.php;",
		indent + "fastcgi_param  SCRIPT_FILENAME    $document_root$fastcgi_script_name;",
		indent + "include        \"" + ForwardSlashes(WebNginxFastCgiParams) + "\";",
	]

def LocalOnly(indent):
	return [
		indent + "allow 127.0.0.1;",
		indent + "allow ::1;",
		indent + "deny  all;",
	] + LocalHost(indent)

# A page on another site that points its own host name at 127.0.0.1 (DNS rebinding) reaches this server from this
# machine: the local-only locations also want a local host name. The rewrite directives are not inherited by nested
# locations, so each nested location repeats this.
def LocalHost(indent):
	return [
		indent + "if ($rc_local_host = 0) {",
		indent + "    return 403;",
		indent + "}",
	]

# Files that are never pages, wherever a script or a checkout put them: logs, template sources and their backups, perl
# and shell scripts. A prefix location with ^~ skips the regular expressions of the server, so /admin and /setup repeat
# this.
def NotPages(indent):
	return [
		indent + "location ~* \\.(log|tpl|backup|pl|sh)$ {",
		indent + "    return 404;",
		indent + "}",
	]

# The parts of the admin tool that are no pages: its templates and the compiled copies that Smarty writes beside them
# (php files), its cron and shell scripts, logs, and the libraries its pages include. The pages request neltool.css,
# imgs/, overlib/ and the graph images. The graphs, which the admin tool writes, are served as images and as nothing
# else, so a script there never runs.
def AdminNotPages(indent):
	return [
		indent + "location ~* ^/admin/(templates|crons|scripts|logs|nel|smarty|jpgraph)(/|$) {",
		indent + "    return 404;",
		indent + "}",
		indent + "location ^~ /admin/graphs_output/ {",
		indent + "    location ~* ^/admin/graphs_output/[^/]+\\.(gif|png)$ {",
	] + LocalHost(indent + "        ") + [
		indent + "    }",
		indent + "    return 404;",
		indent + "}",
	]

nginxConf = [] if IsWindows else [
	# the compiled-in defaults of the distribution point into /var and need root: everything stays in the prefix
	"error_log  logs/error.log;",
	"pid        logs/nginx.pid;",
	# servdash owns the process: nginx stays in the foreground
	"daemon     off;",
]
nginxConf += [
	"worker_processes  1;",
	"events {",
	"    worker_connections  1024;",
	"}",
	"http {",
	"    include       \"" + ForwardSlashes(WebNginxMimeTypes) + "\";",
	"    default_type  application/octet-stream;",
	"    sendfile        on;",
	"    keepalive_timeout  65;",
] + ([] if IsWindows else [
	"    client_body_temp_path temp/client_body;",
	"    proxy_temp_path temp/proxy;",
	"    fastcgi_temp_path temp/fastcgi;",
	"    uwsgi_temp_path temp/uwsgi;",
	"    scgi_temp_path temp/scgi;",
]) + [
	"    # The game client sends its crypted password (which works as the password) and the session cookie of the",
	"    # in-game mail and forum pages in the query string, and the guild actions of the admin tool are links with its",
	"    # form token (csrf): such requests stay out of the access log, and so do those whose Referer is such an address",
	"    # (the in-game browser sends the address of the page that a link or a form was on).",
	"    map \"$args $http_referer\" $rc_loggable {",
	"        \"~(^|[?&])(password|session_cookie|token|authkey|csrf)=\" 0;",
	"        default 1;",
	"    }",
	"    access_log  logs/access.log  combined  if=$rc_loggable;",
	"    map $host $rc_local_host {",
	"        default      0;",
	"        localhost    1;",
	"        127.0.0.1    1;",
	"        \"[::1]\"      1;",
	"    }",
	"    server {",
	"        listen       9042;",
	"        server_name  localhost;",
	"        root         \"" + ForwardSlashes(os.path.join(NeLCodeDir, "web", "public_php")) + "\";",
	"        index        index.php index.html index.htm;",
	"        location ~ /\\.ht {",
	"            deny  all;",
	"        }",
] + NotPages("        ") + [
	"        # The mail library and the log folder of the login pages",
	"        location ~* ^/login/(email|logs)(/|$) {",
	"            return 404;",
	"        }",
	"        # The database console, the web admin and the installer are served to this machine only.",
	"        # The web root stays open on the network for the in-game browser of clients on other machines.",
	"        location ^~ /phpmyadmin {",
] + LocalOnly("            ") + [
	"            root  \"" + ForwardSlashes(NeLWebDir) + "\";",
	"            location ~ ^/phpmyadmin/(.+\\.php)$ {",
] + LocalHost("                ") + FastCgi("                ") + [
	"            }",
	"        }",
]
for location in [ "/admin", "/setup" ]:
	nginxConf += [ "        location ^~ " + location + " {" ] + LocalOnly("            ") + NotPages("            ")
	if location == "/admin":
		nginxConf += AdminNotPages("            ")
	nginxConf += [ "            location ~ \\.php$ {" ] + LocalHost("                ") + FastCgi("                ") + [ "            }", "        }" ]
nginxConf += [ "        location ~ \\.php$ {" ] + FastCgi("            ") + [ "        }", "    }", "}" ]
with open(os.path.join(webNginxDir, "conf", "nginx.conf"), 'w') as fo:
	fo.write("\n".join(nginxConf) + "\n")

# The service dashboard of the web stack, opened by web_on.bat
nginxExe = WebNginxExe
MysqladminShutdownArgs = "-u root -P 9040 shutdown" if IsWindows else "-u root -h 127.0.0.1 -P 9040 --protocol=tcp shutdown"
nginxPrefix = "-p " + EscapeArg(ForwardSlashes(webNginxDir) + "/") + " -c conf/nginx.conf"
mysqldArgs = "--no-defaults --bind-address=127.0.0.1 --port=9040 --datadir=" + EscapeArg(mysqlDataDir) + " --secure-file-priv=" + EscapeArg(mysqlFilesDir) + " --character-set-server=utf8mb4 --collation-server=utf8mb4_general_ci --console --standalone"
if not IsWindows:
	# no --console and --standalone on Linux; the unix socket lives on the local file system (a drive of Windows cannot hold one), the pid file in this root's web folder
	mysqldArgs = "--no-defaults --bind-address=127.0.0.1 --port=9040 --datadir=" + EscapeArg(mysqlDataDir) + " --socket=" + EscapeArg(os.path.join(os.getenv("XDG_RUNTIME_DIR") or "/tmp", "ryzomcore_mysql_9040.sock")) + " --pid-file=" + EscapeArg(os.path.join(NeLWebDir, "mysql.pid")) + " --secure-file-priv=" + EscapeArg(mysqlFilesDir) + " --character-set-server=utf8mb4 --collation-server=utf8mb4_general_ci"
TailLogCmd = "powershell" if IsWindows else "tail"
def TailLogArgs(path):
	# one command string, so a path with spaces survives the argument parsing of powershell
	if not IsWindows:
		return "-n 200 -F " + EscapeArg(path)
	return "-NoProfile -Command \"Get-Content -LiteralPath '" + path.replace("'", "''") + "' -Wait\""
dashIni = [
	"[]",
	"Title=Web",
	"",
	"[access_log]",
	"Terminal=1",
	"Title=Access Log",
	"LaunchCmd=" + TailLogCmd,
	"LaunchArgs=" + TailLogArgs(os.path.join(webNginxDir, "logs", "access.log")),
	"",
	"[error_log]",
	"Terminal=1",
	"Title=Error Log",
	"LaunchCmd=" + TailLogCmd,
	"LaunchArgs=" + TailLogArgs(os.path.join(webNginxDir, "logs", "error.log")),
	"",
	"[mariadb]",
	"Terminal=1",
	"Title=MariaDB",
	"WorkingDirectory=" + NeLWebDir,
	"LaunchCmd=" + WebMysqld,
	"LaunchArgs=" + mysqldArgs,
	"ShutdownCmd=" + WebMysqladmin,
	"ShutdownArgs=" + MysqladminShutdownArgs,
	"",
	"[php]",
	"Terminal=1",
	"Title=PHP-CGI",
	"WorkingDirectory=" + webPhpDir,
	"LaunchCmd=" + WebPhpCgi,
	"LaunchArgs=-c " + EscapeArg(phpIni) + " -b 127.0.0.1:9041",
	"; php-cgi exits after PHP_FCGI_MAX_REQUESTS requests",
	"RestartDelay=1",
	"",
	"[nginx]",
	"Terminal=1",
	"Title=Nginx",
	"WorkingDirectory=" + webNginxDir,
	"LaunchCmd=" + nginxExe,
	"LaunchArgs=" + nginxPrefix,
	"ShutdownCmd=" + nginxExe,
	"ShutdownArgs=" + nginxPrefix + " -s stop",
	"",
]
with open(os.path.join(NeLWebDir, "web_dash.ini"), 'w') as fo:
	fo.write("\n".join(dashIni))

# The web pages reach the database at 127.0.0.1. MariaDB listens there only (mysqldArgs), and with the
# 'localhost' of the default configuration PHP on Windows tries ::1 first: each connection then waits about
# 2 seconds before it falls back, and a page of the Ring window connects four times. The web setup copies
# config_user.php only when it is missing (setup_cli.php), so the quick start writes it first; the default stays
# 'localhost', which on Linux means the local socket. A config_user.php that is there already is not changed.
configUserFile = os.path.join(NeLCodeDir, "web", "public_php", "config_user.php")
configUserHosts = [ "$cfg['db']['" + db + "']['host'] = '127.0.0.1';" for db in [ "shard", "ring", "tool" ] ]
if not os.path.isfile(configUserFile):
	configUser = [
		"<?php",
		"",
		"// Add overrides for config.php into this file",
		"//",
		"// To lock the /setup/ web UI after install, create an empty file next to",
		"// the generated public config: public_php/setup.disabled",
		"// (see web/public_php/setup/header.php).",
		"//",
		"// Installer stats viewer (stats_query.php):",
		"//   $cfg['stats_query']['private_network'] = '/^10\\\\.0\\\\.0\\\\./'; // REMOTE_ADDR regex",
		"//   $cfg['stats_query']['secret'] = 'long-random-token';       // ?token= or X-Stats-Token",
		"",
		"// Written by the quick start (tool/quick_start/configure_web.py): its MariaDB listens on 127.0.0.1 only, and",
		"// with 'localhost' PHP on Windows tries ::1 first and waits about 2 seconds at each connection",
	] + configUserHosts + [
		"",
		"/* end of file */",
	]
	with open(configUserFile, 'w', encoding='utf-8', newline='\n') as fo:
		fo.write("\n".join(configUser) + "\n")
else:
	with open(configUserFile, 'r', encoding='utf-8') as fi:
		configUserText = fi.read()
	missing = [ line for line in configUserHosts if line not in configUserText ]
	if missing:
		print("NOTE: " + configUserFile + " does not set the database hosts to 127.0.0.1, and each connection of a web")
		print("      page waits about 2 seconds (PHP tries ::1 first, MariaDB listens on 127.0.0.1). Add these lines:")
		for line in missing:
			print("      " + line)

# end of file
