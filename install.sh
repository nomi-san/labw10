#!/usr/bin/env bash
# Install the labw10 desktop on Debian 13 (trixie).
#
#   ./install.sh                      install everything
#   ./install.sh --assets <folder>    folder made by assets/extract-windows.ps1 (default: .local/extracted)
#   ./install.sh --autologin          log in automatically instead of showing the login screen
#   ./install.sh --no-apps            leave out the file manager, terminal and text editor
#   ./install.sh --only <step,...>    run only some steps: packages, labwc, assets, shell, login
#   ./install.sh --uninstall          remove labw10 (Debian packages stay)
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
PREFIX=/opt/labw10
ASSETS=$HERE/.local/extracted
STEPS=packages,labwc,assets,shell,login
APPS=yes AUTOLOGIN=no

say() { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
die() { echo "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
	case $1 in
	--assets) ASSETS=$(realpath "${2:?--assets needs a folder}"); shift ;;
	--only) STEPS=${2:?--only needs a list of steps}; shift ;;
	--no-apps) APPS=no ;;
	--autologin) AUTOLOGIN=yes ;;
	--uninstall) STEPS=uninstall ;;
	-h | --help) sed -n '2,11s/^# \{0,1\}//p' "$0"; exit 0 ;;
	*) die "unknown option $1, see --help" ;;
	esac
	shift
done
[ "$(id -u)" -ne 0 ] || die "Run this as your normal user. It calls sudo when it needs to."

step_packages() {
	say "Debian packages"
	. /etc/os-release
	[ "${VERSION_CODENAME:-}" = trixie ] || echo "Warning: made for Debian 13 (trixie), this is ${PRETTY_NAME:-unknown}." >&2
	local pk=(
		# to build the shell and the style
		build-essential cmake ninja-build pkgconf qt6-base-dev qt6-base-private-dev qt6-wayland-dev qt6-wayland-dev-tools
		qt6-wayland-private-dev qt6-svg-dev liblayershellqtinterface-dev libkf6networkmanagerqt-dev libkf6pulseaudioqt-dev
		libdbusmenu-lxqt-dev wayland-protocols
		# to run them
		qt6-wayland qt6-svg-plugins layer-shell-qt fontconfig fonts-open-sans polkitd dbus-user-session swaylock grim wlr-randr
		xdg-utils xdg-user-dirs libglib2.0-bin
	)
	[ $APPS = no ] || pk+=(pcmanfm-qt qterminal featherpad)
	sudo apt-get update
	sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${pk[@]}"
}

step_labwc() { bash "$HERE/labwc/build.sh"; }

step_assets() {
	say "Theme, icons, fonts and pointers"
	local s=$PREFIX/share
	sudo install -d "$s/themes/labw10/labwc" "$s/labw10/labwc" "$s/icons" /usr/local/share/fonts/selawik
	sudo install -m644 "$HERE"/labwc/theme/themerc "$HERE"/labwc/theme/*.svg "$s/themes/labw10/labwc/"
	sudo install -m644 "$HERE"/labwc/session/{rc.xml,menu.xml,autostart} "$s/labw10/labwc/"
	sudo install -Dm755 "$HERE/labwc/session/labw10-session" "$PREFIX/bin/labw10-session"
	sudo install -m644 "$HERE"/assets/fonts/selawik/* /usr/local/share/fonts/selawik/
	fc-cache -f >/dev/null

	sudo rm -rf "$s/icons/labw10" "$s/labw10/theme" "$s/labw10/glyphs" "$s/labw10/icons" "$s/labw10/wallpaper.jpg"
	if [ -f "$ASSETS/theme/theme.json" ]; then
		echo "using Windows files from $ASSETS"
		sudo cp -r "$ASSETS/icons" "$s/icons/labw10"
		sudo cp -r "$ASSETS/cursors/cursors" "$s/icons/labw10/"
		sudo cp -r "$ASSETS/theme" "$ASSETS/glyphs" "$s/labw10/"
		[ ! -f "$ASSETS/wallpaper.jpg" ] || sudo cp "$ASSETS/wallpaper.jpg" "$s/labw10/"
	else
		echo "No Windows files in $ASSETS." >&2
		die "Run assets/extract-windows.ps1 on a Windows 10 PC and copy the folder here."
	fi
	sudo install -Dm644 -t "$s/icons/labw10/scalable/labw10" "$HERE"/labwc/theme/menu-icons/*.svg
	sudo chown -R root:root "$PREFIX"; sudo chmod -R u=rwX,go=rX "$PREFIX/share"
}

step_shell() {
	say "Shell and Qt6 style"
	local b=${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build/shell
	cmake -S "$HERE/src" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$PREFIX" >/dev/null
	cmake --build "$b"
	sudo cmake --install "$b" >/dev/null
}

step_login() {
	say "Login screen"
	sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends greetd tuigreet
	sudo install -d /usr/share/wayland-sessions
	printf '[Desktop Entry]\nName=labw10\nComment=Windows 10 style desktop on labwc\nExec=%s/bin/labw10-session\nType=Application\n' "$PREFIX" |
		sudo tee /usr/share/wayland-sessions/labw10.desktop >/dev/null
	[ -e /etc/greetd/config.toml.before-labw10 ] || sudo cp /etc/greetd/config.toml /etc/greetd/config.toml.before-labw10
	{
		printf '[terminal]\nvt = 7\n\n[default_session]\ncommand = "tuigreet --time --remember --cmd %s/bin/labw10-session"\nuser = "_greetd"\n' "$PREFIX"
		[ $AUTOLOGIN = no ] || printf '\n# automatic login, once per boot\n[initial_session]\ncommand = "%s/bin/labw10-session"\nuser = "%s"\n' "$PREFIX" "$(id -un)"
	} | sudo tee /etc/greetd/config.toml >/dev/null
	sudo systemctl enable greetd >/dev/null 2>&1
	sudo systemctl set-default graphical.target >/dev/null 2>&1
}

step_uninstall() {
	say "Removing labw10"
	[ ! -e /etc/greetd/config.toml.before-labw10 ] || sudo mv /etc/greetd/config.toml.before-labw10 /etc/greetd/config.toml
	sudo rm -rf "$PREFIX" /opt/labwc /usr/local/bin/labwc /usr/share/wayland-sessions/labw10.desktop /usr/local/share/fonts/selawik
	rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build"
	echo "Your settings in ~/.config/labw10 were kept."
}

for s in ${STEPS//,/ }; do
	declare -F "step_$s" >/dev/null || die "unknown step $s"
	"step_$s"
done
say "Done"
