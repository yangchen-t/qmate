#!/bin/sh
#
# One-click build for the self-contained qmate-ssh-server source tree.
#
set -eu

die()
{
	echo "build.sh: $*" >&2
	exit 1
}

usage()
{
	cat <<EOF
Usage: ./build.sh [release|debug] [options]

Build qmate-ssh-server from this directory.

Arguments:
  release            optimized build (default)
  debug              debug symbols and warnings

Options:
  --jobs=N           parallel make jobs (default: number of CPUs)
  --prefix=PATH      install prefix (default: /usr/local)
  --install-deps     install missing build dependencies (needs root;
                     Ubuntu/Debian or Alpine only)
  -h, --help         show this help

Examples:
  ./build.sh
  ./build.sh debug
  ./build.sh release --prefix=/usr --jobs=4
EOF
}

MODE=release
JOBS="$( (nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2) )"
PREFIX=/usr/local
INSTALL_DEPS=0

while [ "$#" -gt 0 ]; do
	case "$1" in
	release|debug)
		MODE=$1
		;;
	--jobs=*)
		JOBS=${1#--jobs=}
		case "$JOBS" in
		''|*[!0-9]*) die "--jobs must be a positive integer" ;;
		esac
		;;
	--prefix=*)
		PREFIX=${1#--prefix=}
		[ -n "$PREFIX" ] || die "--prefix must not be empty"
		;;
	--install-deps)
		INSTALL_DEPS=1
		;;
	-h|--help)
		usage
		exit 0
		;;
	*)
		die "unknown argument '$1' (try --help)"
		;;
	esac
	shift
done

cd "$(dirname "$0")"

APT_PKGS="build-essential autoconf automake pkg-config libmsgpack-dev libssh-dev libevent-dev libncurses-dev"
APK_PKGS="autoconf automake pkgconf msgpack-c-dev libssh-dev libevent-dev ncurses-dev gcc make musl-dev linux-headers"

detect_distro()
{
	[ -r /etc/os-release ] || return 1
	. /etc/os-release
	case "$ID" in
	debian|ubuntu|linuxmint|pop|raspbian|kali|elementary)
		echo apt
		;;
	alpine)
		echo apk
		;;
	*)
		return 1
		;;
	esac
}

print_hints()
{
	cat >&2 <<EOF
Install the build dependencies first:

  Ubuntu / Debian:
    sudo apt-get update && sudo apt-get install -y $APT_PKGS

  Alpine:
    apk add --no-cache $APK_PKGS

Or run '$0 --install-deps' as root on a supported distribution.
EOF
}

install_deps()
{
	[ "$(id -u)" -eq 0 ] || die "--install-deps must be run as root"

	DISTRO=$(detect_distro || true)
	case "$DISTRO" in
	apt)
		echo "==> installing build dependencies with apt-get"
		apt-get update
		apt-get install -y $APT_PKGS
		;;
	apk)
		echo "==> installing build dependencies with apk"
		apk add --no-cache $APK_PKGS
		;;
	*)
		die "--install-deps supports only Ubuntu/Debian and Alpine"
		;;
	esac
}

check_deps()
{
	MISSING_CMDS=""
	for cmd in autoconf automake aclocal autoreconf pkg-config make cc; do
		command -v "$cmd" >/dev/null 2>&1 || MISSING_CMDS="$MISSING_CMDS $cmd"
	done

	MISSING_PKGS=""
	# msgpack: 旧版提供 msgpack.pc；alpine 3.20+ 的 msgpack-c 6.x 提供 msgpack-c.pc
	if pkg-config --exists 'msgpack >= 1.2.0' 2>/dev/null || \
	   pkg-config --exists 'msgpack-c >= 4.0.0' 2>/dev/null; then
		:
	else
		MISSING_PKGS="$MISSING_PKGS 'msgpack >= 1.2.0'"
	fi
	for pkg in 'libssh >= 0.7.0' libevent ncurses; do
		pkg-config --exists "$pkg" 2>/dev/null || MISSING_PKGS="$MISSING_PKGS $pkg"
	done

	if [ -n "$MISSING_CMDS$MISSING_PKGS" ]; then
		[ -z "$MISSING_CMDS" ] || echo "Missing commands:$MISSING_CMDS" >&2
		[ -z "$MISSING_PKGS" ] || echo "Missing libraries:$MISSING_PKGS" >&2
		return 1
	fi
	return 0
}

if [ "$INSTALL_DEPS" -eq 1 ]; then
	install_deps
fi

if ! check_deps; then
	print_hints
	exit 1
fi

# configure.ac defaults to found_debug=yes, so a release build must opt out.
if [ "$MODE" = debug ]; then
	DEBUG_FLAG=--enable-debug
	BUILD_CFLAGS="-D_GNU_SOURCE -g -O0"
else
	DEBUG_FLAG=--disable-debug
	BUILD_CFLAGS="-D_GNU_SOURCE -O2"
fi

echo "==> generating autotools files"
./autogen.sh

echo "==> configuring ($MODE, prefix=$PREFIX)"
./configure --prefix="$PREFIX" "$DEBUG_FLAG" CFLAGS="$BUILD_CFLAGS"

echo "==> building ($JOBS jobs)"
make -j"$JOBS"

# qmate-slave is a runtime alias for the server binary.
[ -L qmate-slave ] || ln -sf qmate-ssh-server qmate-slave

echo "==> done: ./qmate-ssh-server"
