
# The programs of the development web stack on a Linux host, for configure_web.py: the packages of the host run as
# processes of this user under servdash (web_dash.ini), never as services of the host. Nothing is installed here: a
# missing program is reported with the apt command that installs it.
# phpMyAdmin is not packaged for a stack that is not the host's own, so the release of the Windows externals package is
# downloaded once into .nel/temp and checked against the checksum that its site publishes.

import sys, os, glob, shutil, subprocess, hashlib, tarfile, urllib.request, stat

from quick_start.common import *

PmaVersion = "5.2.3"
PmaUrl = "https://files.phpmyadmin.net/phpMyAdmin/" + PmaVersion + "/phpMyAdmin-" + PmaVersion + "-all-languages.tar.xz"

def Which(names, extra = ()):
	for name in names:
		path = shutil.which(name)
		if path:
			return path
		for dir in extra:
			path = os.path.join(dir, name)
			if os.path.isfile(path) and os.access(path, os.X_OK):
				return path
	return None

def Require(path, what, package):
	if not path:
		sys.exit("ERROR: " + what + " was not found. Install it with: sudo apt install " + package)
	return path

WebNginxExe = Require(Which([ "nginx" ], [ "/usr/sbin" ]), "nginx", "nginx")
WebMysqld = Require(Which([ "mariadbd", "mysqld" ], [ "/usr/sbin" ]), "MariaDB", "mariadb-server")
WebMysqladmin = Require(Which([ "mariadb-admin", "mysqladmin" ]), "mariadb-admin", "mariadb-server")
WebMysqlInstallDb = Require(Which([ "mariadb-install-db", "mysql_install_db" ], [ "/usr/bin", "/usr/scripts" ]), "mariadb-install-db", "mariadb-server")
WebMysql = Require(Which([ "mariadb", "mysql" ]), "the mariadb client", "mariadb-client")

WebNginxMimeTypes = "/etc/nginx/mime.types"
WebNginxFastCgiParams = "/etc/nginx/fastcgi_params"
for path in [ WebNginxMimeTypes, WebNginxFastCgiParams ]:
	if not os.path.isfile(path):
		sys.exit("ERROR: " + path + " was not found. Install it with: sudo apt install nginx")

# php-cgi and its ini template
phpCgi = Require(Which([ "php-cgi" ]), "php-cgi", "php-cgi php-mysql php-mbstring php-gd php-xml php-curl")
iniTemplates = sorted(glob.glob("/usr/lib/php/*/php.ini-development"))
if not iniTemplates:
	sys.exit("ERROR: php.ini-development was not found under /usr/lib/php. Install it with: sudo apt install php-cgi")
WebPhpIniDevelopment = iniTemplates[-1]

# A program that the kernel refuses to start (WSL1 does not map the 2 MiB aligned segments of the PHP of Ubuntu
# 26.04: "Exec format error") starts through the dynamic loader of the system, which maps it itself.
def StartsDirectly(exe):
	try:
		return subprocess.run([ exe, "-v" ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
	except OSError:
		return False

WebPhpCgi = phpCgi
if not StartsDirectly(phpCgi):
	loader = "/lib64/ld-linux-x86-64.so.2"
	real = os.path.realpath(phpCgi)
	if not os.path.isfile(loader) or subprocess.run([ loader, real, "-v" ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
		sys.exit("ERROR: " + phpCgi + " does not start. Install a PHP that runs on this host.")
	wrapperDir = os.path.join(NeLWebDir, "php")
	os.makedirs(wrapperDir, exist_ok=True)
	WebPhpCgi = os.path.join(wrapperDir, "php-cgi.sh")
	with open(WebPhpCgi, 'w', newline='\n') as fo:
		fo.write("#!/bin/sh\n# written by configure_web.py: this host cannot start " + real + " directly, the loader does\n")
		fo.write("exec " + loader + " " + real + " \"$@\"\n")
	os.chmod(WebPhpCgi, os.stat(WebPhpCgi).st_mode | stat.S_IXUSR)
	print("NOTE: " + real + " does not start directly on this host (WSL1); " + WebPhpCgi + " starts it through " + loader)

# phpMyAdmin
def PmaDownload():
	dir = os.path.join(NeLTempDir, "phpmyadmin_" + PmaVersion)
	if os.path.isfile(os.path.join(dir, "RELEASE-DATE-" + PmaVersion)):
		return dir
	os.makedirs(NeLTempDir, exist_ok=True)
	work = dir + "_download"
	if os.path.isdir(work):
		shutil.rmtree(work)
	os.makedirs(work)
	archive = os.path.join(work, "pma.tar.xz")
	print("Downloading " + PmaUrl)
	urllib.request.urlretrieve(PmaUrl, archive)
	sumFile = os.path.join(work, "pma.sha256")
	urllib.request.urlretrieve(PmaUrl + ".sha256", sumFile)
	with open(sumFile, 'r') as fi:
		expected = fi.read().split()[0].lower()
	h = hashlib.sha256()
	with open(archive, 'rb') as fi:
		for block in iter(lambda: fi.read(1 << 20), b''):
			h.update(block)
	if h.hexdigest() != expected:
		sys.exit("ERROR: the checksum of " + PmaUrl + " does not match the one that the site publishes")
	with tarfile.open(archive, 'r:xz') as tar:
		members = [ m for m in tar.getmembers() if not (m.name.startswith('/') or '..' in m.name.split('/')) ]
		tar.extractall(os.path.join(work, "x"), members=members)
	inner = os.path.join(work, "x", "phpMyAdmin-" + PmaVersion + "-all-languages")
	if os.path.isdir(dir):
		shutil.rmtree(dir)
	shutil.move(inner, dir)
	shutil.rmtree(work)
	return dir

WebPmaSourceDir = PmaDownload()

# php-cgi reads the conf.d folder of the distribution beside the php.ini given with -c, which loads the extensions
# (mysqlnd, pdo, mysqli, pdo_mysql, mbstring, gd, ...) in their dependency order: the php.ini of this root names none.
