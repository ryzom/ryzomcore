#!/bin/bash
# Checks the packages the Ryzom Core quick start needs on a Linux host and names the ones that are missing, with the
# `apt install` line for them. Nothing is installed by this script.
# Exit status: 0 when everything required is there, 1 when something required is missing.
# An alternative package name is written with |, the first of them is the one to install.

RC_MISSING_REQUIRED=""
RC_MISSING_OPTIONAL=""
RC_HAVE_DPKG=0
command -v dpkg-query > /dev/null 2>&1 && RC_HAVE_DPKG=1

pkg_installed() {
	[ "$(dpkg-query -W -f='${Status}' "$1" 2> /dev/null)" = "install ok installed" ]
}

# check_group <required|optional> <package or alt1|alt2>...
check_group() {
	local kind="$1" entry alt found first
	shift
	for entry in "$@"; do
		found=0
		first="${entry%%|*}"
		local IFS='|'
		for alt in $entry; do
			if pkg_installed "$alt"; then
				found=1
				break
			fi
		done
		unset IFS
		if [ $found -eq 0 ]; then
			if [ "$kind" = required ]; then
				RC_MISSING_REQUIRED="$RC_MISSING_REQUIRED $first"
			else
				RC_MISSING_OPTIONAL="$RC_MISSING_OPTIONAL $first"
			fi
		fi
	done
}

echo "Checking the packages of the Ryzom Core quick start"

if [ "$(uname -s)" != "Linux" ]; then
	echo "ERROR: this is not a Linux host"
	exit 1
fi

# The programs, wherever they came from
RC_MISSING_PROGRAMS=""
for tool in git cmake ninja gcc g++ python3 pkg-config bison; do
	command -v "$tool" > /dev/null 2>&1 || RC_MISSING_PROGRAMS="$RC_MISSING_PROGRAMS $tool"
done

if [ $RC_HAVE_DPKG -eq 1 ]; then
	# build toolchain, the libraries of NeL and Ryzom, Qt 5, Lua 5.4
	check_group required build-essential git cmake ninja-build python3 pkg-config bison \
		libpng-dev libjpeg-dev libgif-dev "libfreetype-dev|libfreetype6-dev" \
		libxml2-dev libcurl4-openssl-dev libssl-dev liblua5.4-dev libboost-dev \
		libogg-dev libvorbis-dev libopenal-dev libgl-dev freeglut3-dev \
		libx11-dev libxrandr-dev libxxf86vm-dev libxrender-dev libxext-dev \
		liblzma-dev "libmysqlclient-dev|libmariadb-dev" libsquish-dev libgsf-1-dev libcpptest-dev \
		qtbase5-dev qttools5-dev qttools5-dev-tools
	# the service dashboard (Rust, built natively)
	check_group required rustc cargo
	# the development web stack and the shard
	check_group optional mariadb-server nginx php-cgi php-mysql php-xml php-curl php-mbstring php-gd rrdtool
	# the maps of the Ring islands are drawn on a virtual screen, by the software OpenGL of Mesa
	check_group optional xvfb libgl1-mesa-dri
	# assimp (the tools are configured without it when it is missing)
	check_group optional libassimp-dev
else
	echo "NOTE: dpkg was not found, this is not a Debian or Ubuntu host: install the equivalents of the packages in this script"
fi

# Not packages of the distribution
RC_MISSING_OTHER=""
if ! compgen -G "/usr/local/lib/libluabind09.*" > /dev/null && ! compgen -G "/usr/lib/libluabind09.*" > /dev/null && ! compgen -G "/usr/lib/*/libluabind09.*" > /dev/null; then
	RC_MISSING_OTHER="$RC_MISSING_OTHER luabind"
fi
if [ ! -f /usr/include/msquic.h ]; then
	RC_MISSING_OTHER="$RC_MISSING_OTHER msquic"
fi

status=0
if [ -n "$RC_MISSING_PROGRAMS" ]; then
	echo "ERROR: programs not found:$RC_MISSING_PROGRAMS"
	status=1
fi
if [ -n "$RC_MISSING_REQUIRED" ]; then
	echo "ERROR: required packages are missing. Install them with:"
	echo "  sudo apt install$RC_MISSING_REQUIRED"
	status=1
fi
if [ -n "$RC_MISSING_OPTIONAL" ]; then
	echo "NOTE: optional packages are missing (the development web stack, the shard, assimp). Install them with:"
	echo "  sudo apt install$RC_MISSING_OPTIONAL"
fi
case "$RC_MISSING_OTHER" in
	*luabind*)
		echo "ERROR: the ryzom/luabind fork is missing (the luabind package of the distribution does not work). Build and install it in /usr/local:"
		echo "  code/.github/scripts/build-luabind.sh   (read it first, it installs with cmake --install)"
		status=1 ;;
esac
case "$RC_MISSING_OTHER" in
	*msquic*)
		echo "ERROR: the MsQuic headers (/usr/include/msquic.h) are missing. libmsquic comes from packages.microsoft.com, and the headers"
		echo "  msquic.h, msquic_posix.h and quic_sal_stub.h of the same release from github.com/microsoft/msquic (src/inc) go to /usr/include."
		status=1 ;;
esac

if [ $status -eq 0 ]; then
	echo "OK: nothing required is missing"
fi
exit $status

# end of file
