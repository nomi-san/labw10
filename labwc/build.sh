#!/usr/bin/env bash
# Build labwc for Debian 13 (trixie), Arch Linux, Fedora 45 or openSUSE Tumbleweed into its own prefix, with the patches in ./patches.
#
# Debian 13's wayland, wayland-protocols, libdrm, libxkbcommon and pixman are
# too old for wlroots 0.20. Newer copies go in $PREFIX, and only labwc uses
# them (through an embedded library path). No Debian package is replaced.
# The other systems have all of them new enough, so there only labwc itself is built. openSUSE has no libsfdo, so it gets that too.
#
#   ./build.sh                 build and install; finished libraries are not rebuilt
#   REBUILD=1 ./build.sh       build everything again
#   SKIP_APT=1 ./build.sh      do not install packages
#   sudo rm -rf /opt/labwc /usr/local/bin/labwc ~/.cache/labw10-build   uninstall
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
PREFIX=${PREFIX:-/opt/labwc}
WORK=${WORK:-${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build}

WAYLAND=1.24.0
PROTOCOLS=1.47
LIBDRM=2.4.131
XKBCOMMON=1.13.1
PIXMAN=0.46.4
LIBSFDO=0.1.4
WLROOTS=0.20.3
LABWC=0.20.3

FDO=https://gitlab.freedesktop.org
say() { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }

[ "$(id -u)" -ne 0 ] || [ -n "${ALLOW_ROOT:-}" ] || {
	echo "Run this as your normal user. It calls sudo when it needs to." >&2; exit 1; }
SUDO=sudo; [ "$(id -u)" -ne 0 ] || SUDO=
PATH=$PATH:/usr/sbin # openSUSE leaves it out for normal users

if [ -n "${SKIP_APT:-}" ]; then
	:
elif command -v pacman >/dev/null; then
	say "Installing build tools and libraries"
	$SUDO pacman -S --needed --noconfirm base-devel git meson ninja wayland-protocols wlroots0.20 \
		cairo glib2 libinput librsvg libsfdo libxcb libxkbcommon libxml2 pango wayland xcb-util-wm xorg-xwayland
elif command -v dnf >/dev/null; then
	say "Installing build tools and libraries"
	$SUDO dnf install -y --setopt=install_weak_deps=False gcc git meson ninja-build gettext wayland-protocols-devel wlroots-devel \
		cairo-devel glib2-devel libinput-devel librsvg2-devel libsfdo-devel libxcb-devel libxkbcommon-devel libxml2-devel pango-devel \
		wayland-devel xcb-util-wm-devel xorg-x11-server-Xwayland-devel
elif command -v zypper >/dev/null; then
	say "Installing build tools and libraries"
	$SUDO zypper --non-interactive install --no-recommends gcc git meson ninja gettext-tools wayland-protocols-devel wlroots-devel \
		cairo-devel glib2-devel libinput-devel librsvg-devel libxcb-devel libxkbcommon-devel libxml2-devel pango-devel \
		wayland-devel xcb-util-wm-devel xwayland-devel || [ $? -ge 100 ] # above 100 it worked, and there is something to tell
else
	say "Installing build tools and libraries"
	$SUDO apt-get update
	$SUDO apt-get install -y --no-install-recommends \
		build-essential git ca-certificates meson ninja-build pkgconf cmake \
		bison scdoc gettext hwdata glslang-tools xkb-data xwayland libgl1-mesa-dri \
		libffi-dev libexpat1-dev libxml2-dev libglib2.0-dev libcairo2-dev \
		libpango1.0-dev libpng-dev librsvg2-dev libudev-dev libseat-dev \
		libdisplay-info-dev libliftoff-dev libgbm-dev libegl-dev libgles-dev \
		liblcms2-dev libinput-dev libsfdo-dev libxcb1-dev libxcb-ewmh-dev \
		libxcb-icccm4-dev libxcb-composite0-dev libxcb-render-util0-dev \
		libxcb-res0-dev libxcb-xinput-dev libxcb-dri3-dev libxcb-present-dev \
		libxcb-xfixes0-dev libxcb-shm0-dev
fi

# Installed as root at the end; owned by you while building.
$SUDO install -d "$PREFIX"
$SUDO chown -R "$(id -un):$(id -gn)" "$PREFIX"
trap '$SUDO chown -R root:root "$PREFIX"' EXIT
mkdir -p "$WORK" "$PREFIX/.built"

# too_old <pkg-config name> <version>: whether the system's copy of a library is older than wlroots or labwc needs
too_old() { ! env -u PKG_CONFIG_PATH pkg-config --atleast-version="$2" "$1"; }

export PATH="$PREFIX/bin:$PATH"
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig"
# RPATH rather than RUNPATH, so that indirect dependencies resolve here too.
export LDFLAGS="-Wl,-rpath,$PREFIX/lib -Wl,--disable-new-dtags"

# fetch <name> <version> <git url> <tag>
# The version is part of the folder name, so changing a version above always
# fetches the new source instead of silently reusing the old one.
fetch() {
	SRC="$WORK/$1-$2"
	[ -d "$SRC/.git" ] || { rm -rf "$SRC"; git -c advice.detachedHead=false clone -q --depth 1 --branch "$4" "$3" "$SRC"; }
}

# build <name> <version> [meson options], from $SRC
build() {
	local stamp="$PREFIX/.built/$1"; local want="$2"; shift 2
	if [ -z "${REBUILD:-}" ] && [ "$(cat "$stamp" 2>/dev/null)" = "$want" ]; then
		echo "already built"; return
	fi
	rm -f "$stamp"; rm -rf "$SRC/_build"
	meson setup "$SRC/_build" "$SRC" --prefix="$PREFIX" --libdir=lib \
		--buildtype=release --wrap-mode=nodownload "$@"
	meson compile -C "$SRC/_build"
	meson install -C "$SRC/_build" --quiet
	echo "$want" > "$stamp"
}

if too_old wayland-server 1.24; then
	say "wayland $WAYLAND"
	fetch wayland $WAYLAND $FDO/wayland/wayland.git $WAYLAND
	build wayland $WAYLAND -Dtests=false -Ddocumentation=false -Ddtd_validation=false
fi

if too_old wayland-protocols 1.47; then
	say "wayland-protocols $PROTOCOLS"
	fetch wayland-protocols $PROTOCOLS $FDO/wayland/wayland-protocols.git $PROTOCOLS
	build wayland-protocols $PROTOCOLS -Dtests=false
fi

if too_old libdrm 2.4.129; then
	say "libdrm $LIBDRM"
	fetch libdrm $LIBDRM $FDO/mesa/libdrm.git libdrm-$LIBDRM
	build libdrm $LIBDRM -Dtests=false -Dman-pages=disabled -Dvalgrind=disabled \
		-Dcairo-tests=disabled -Dintel=disabled -Dradeon=disabled \
		-Damdgpu=disabled -Dnouveau=disabled -Dvmwgfx=disabled
fi

if too_old xkbcommon 1.8; then
	say "libxkbcommon $XKBCOMMON"
	fetch libxkbcommon $XKBCOMMON https://github.com/xkbcommon/libxkbcommon.git xkbcommon-$XKBCOMMON
	build libxkbcommon $XKBCOMMON -Denable-docs=false -Denable-tools=false -Denable-x11=false \
		-Denable-wayland=false -Denable-xkbregistry=false \
		-Dxkb-config-root=/usr/share/X11/xkb
fi

if too_old pixman-1 0.46; then
	say "pixman $PIXMAN"
	fetch pixman $PIXMAN $FDO/pixman/pixman.git pixman-$PIXMAN
	build pixman $PIXMAN -Dtests=disabled -Ddemos=disabled
fi

if too_old wlroots-0.20 0.20.2; then
	say "wlroots $WLROOTS"
	fetch wlroots $WLROOTS $FDO/wlroots/wlroots.git $WLROOTS
	build wlroots $WLROOTS -Dexamples=false -Dwerror=false -Dbackends=drm,libinput,x11 \
		-Drenderers=gles2 -Dxwayland=enabled -Dsession=enabled -Db_ndebug=false
fi

if too_old libsfdo-icon 0.1; then
	say "libsfdo $LIBSFDO"
	fetch libsfdo $LIBSFDO $FDO/vyivel/libsfdo.git v$LIBSFDO
	build libsfdo $LIBSFDO -Dexamples=false -Dtests=false
fi

say "labwc $LABWC"
fetch labwc $LABWC https://github.com/labwc/labwc.git $LABWC
git -C "$SRC" reset -q --hard && git -C "$SRC" clean -qfd -e _build
applied=
for p in "$HERE"/patches/*.patch; do
	[ -e "$p" ] || break
	name=$(basename "$p" .patch)
	# A patch that no longer fits a newer labwc costs one detail of the look, not the desktop.
	if git -C "$SRC" apply --3way "$p" 2>/dev/null; then echo "applied $name"; applied="$applied $name"
	else git -C "$SRC" checkout -q -f HEAD -- . 2>/dev/null || true
		echo "WARNING: $name does not fit labwc $LABWC and was skipped" >&2
		for q in $applied; do git -C "$SRC" apply --3way "$HERE/patches/$q.patch" 2>/dev/null; done
	fi
done
REBUILD=1 build labwc $LABWC -Dxwayland=enabled -Dsvg=enabled -Dicon=enabled -Dman-pages=disabled -Dsystemd-session=disabled

! command -v restorecon >/dev/null || $SUDO restorecon -R "$PREFIX" # Fedora and openSUSE have rules about what each file may be used for

say "Checking"
if ldd "$PREFIX/bin/labwc" | grep 'not found'; then exit 1; fi
ldd "$PREFIX/bin/labwc" | grep -E 'wayland-server|libdrm\.|xkbcommon\.|pixman|wlroots'
$SUDO install -d /usr/local/bin
$SUDO ln -sfn "$PREFIX/bin/labwc" /usr/local/bin/labwc
"$PREFIX/bin/labwc" --version

say "Done"
