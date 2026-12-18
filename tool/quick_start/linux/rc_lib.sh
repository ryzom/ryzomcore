# Helpers of the Ryzom Core quick start scripts for Linux. Sourced by .nel/path_config.sh, never run on its own.
# ASCII only, LF line endings.

# Sets the title of the terminal window
rc_title() {
	if [ -t 1 ]; then
		printf '\033]0;%s\007' "$1"
	fi
}

# Makes a folder and the folders above it. Written as a loop over the components: mkdir -p is not reliable on every
# mount (the drvfs of WSL1).
rc_mkdirs() {
	local path="$1" cur="" part
	local IFS=/
	for part in $path; do
		[ -n "$part" ] || continue
		cur="$cur/$part"
		[ -d "$cur" ] || mkdir "$cur" || return 1
	done
	return 0
}

# Runs a command; when it fails and there is a terminal, asks whether to retry, skip or abort
rc_step() {
	local status answer
	while true; do
		"$@" && return 0
		status=$?
		if [ ! -t 0 ]; then
			echo "ERROR: failed ($status): $*" >&2
			return $status
		fi
		printf '[R]etry, [S]kip, or [A]bort? '
		read -r answer
		case "$answer" in
			[Rr]*) ;;
			[Ss]*) return 0 ;;
			*) return $status ;;
		esac
	done
}

# Checks that the programs are there
rc_check_tools() {
	local tool missing=0
	for tool in "$@"; do
		if ! command -v "$tool" > /dev/null 2>&1; then
			echo "ERROR: $tool is not installed (run code/tool/quick_start/linux/check_packages.sh)" >&2
			missing=1
		fi
	done
	return $missing
}

# Empties a build folder, and only a folder of build_linux
rc_erase_dir() {
	case "$1" in
		*/build_linux/?*) ;;
		*) echo "ERROR: $1 is not a folder of build_linux, not erased" >&2; return 1 ;;
	esac
	[ -d "$1" ] || return 0
	find "$1" -mindepth 1 -delete
}

# True on WSL
rc_is_wsl() {
	[ -n "$WSL_DISTRO_NAME" ] || [ -n "$WSL_INTEROP" ] || grep -qi microsoft /proc/version 2> /dev/null
}

# True when the service dashboard runs as servdash_cli in this console: RC_HEADLESS (from "Headless" in .nel/config.json)
# is 1 or 0, or auto: servdash_cli on WSL and on any host without a display, servdash_gui otherwise
rc_headless() {
	case "${RC_HEADLESS:-auto}" in
		1|true) return 0 ;;
		0|false) return 1 ;;
	esac
	if rc_is_wsl; then
		return 0
	fi
	if [ -z "$DISPLAY" ] && [ -z "$WAYLAND_DISPLAY" ]; then
		return 0
	fi
	return 1
}

# Finds a program in the folders of a PATH-like list
rc_find_in() {
	local dirs="$1" name="$2" dir
	local IFS=:
	for dir in $dirs; do
		if [ -x "$dir/$name" ] && [ ! -d "$dir/$name" ]; then
			echo "$dir/$name"
			return 0
		fi
	done
	return 1
}

# servdash_cli keeps its sockets in XDG_RUNTIME_DIR and never falls back on /tmp. A host without a login session that
# sets it (WSL1, a plain ssh shell) gets a folder of this user, mode 0700.
if [ -z "$XDG_RUNTIME_DIR" ]; then
	XDG_RUNTIME_DIR="$HOME/.cache/ryzomcore/run"
	if [ ! -d "$XDG_RUNTIME_DIR" ]; then
		mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
	fi
	export XDG_RUNTIME_DIR
fi

# end of file
