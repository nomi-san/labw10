#!/usr/bin/env bash
# Install the labw10 desktop on Debian 13 (trixie), Arch Linux, Fedora 45 or openSUSE Tumbleweed.
#
#   ./install.sh                      install everything
#   ./install.sh --assets <folder>    folder made by assets/extract-windows.ps1 (default: .local/extracted)
#   ./install.sh --font <name>        use another installed font than Selawik, such as "Segoe UI" from the folder above
#   ./install.sh --autologin          log in automatically instead of showing the login screen
#   ./install.sh --no-apps            leave out the file manager, terminal and text editor
#   ./install.sh --login-screen       replace the login screen of another desktop with the one of labw10; otherwise it stays
#   ./install.sh --keep-network       do not hand the network card to NetworkManager; the network popup stays empty
#   ./install.sh --only <step,...>    run only some steps: packages, labwc, assets, shell, network, login
#   ./install.sh --uninstall          remove labw10 (the packages it needed stay)
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
PREFIX=/opt/labw10
ASSETS=$HERE/.local/extracted
PATH=$PATH:/usr/sbin # openSUSE leaves it out for normal users
STEPS=packages,labwc,assets,shell,network,login
APPS=yes AUTOLOGIN=no NETWORK=yes OWN_LOGIN=no FONT=

say() { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
die() { echo "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
	case $1 in
	--assets) ASSETS=$(realpath "${2:?--assets needs a folder}"); shift ;;
	--font) FONT=${2:?--font needs a name}; shift ;;
	--only) STEPS=${2:?--only needs a list of steps}; shift ;;
	--no-apps) APPS=no ;;
	--keep-network) NETWORK=no ;;
	--autologin) AUTOLOGIN=yes ;;
	--login-screen) OWN_LOGIN=yes ;;
	--uninstall) STEPS=uninstall ;;
	-h | --help) sed -n '2,14s/^# \{0,1\}//p' "$0"; exit 0 ;;
	*) die "unknown option $1, see --help" ;;
	esac
	shift
done
[ "$(id -u)" -ne 0 ] || die "Run this as your normal user. It calls sudo when it needs to."

. /etc/os-release
case " $ID ${ID_LIKE:-} " in
*" debian "*) SYSTEM=debian ;;
*" arch "*) SYSTEM=arch ;;
*" fedora "*) SYSTEM=fedora ;;
*" suse "*) SYSTEM=suse ;;
*) die "labw10 needs Debian 13, Arch Linux, Fedora 45, openSUSE Tumbleweed, or a system that is based on one of them. This is ${PRETTY_NAME:-unknown}." ;;
esac
[ ! -e /run/ostree-booted ] || die "This kind of Fedora comes as one fixed image, so labw10 cannot add its packages. Use Fedora Server or Workstation."
! command -v transactional-update >/dev/null || die "This kind of openSUSE does not allow changes while it runs, so labw10 cannot add its packages. Use the normal Tumbleweed."

# Installs packages that are missing.
packages() {
	case $SYSTEM in
	debian) sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "$@" ;;
	fedora) sudo dnf install -y --setopt=install_weak_deps=False "$@" ;;
	suse) sudo zypper --non-interactive install --no-recommends "$@" || [ $? -ge 100 ] ;; # above 100 it worked, and there is something to tell
	arch)
		sudo pacman -S --needed --noconfirm "$@" ||
			die "If files were not found, the package list of this computer is too old. Update it first (sudo pacman -Syu) and run this again."
		;;
	esac
}
# Fedora and openSUSE have rules about what each file may be used for. New files get the ones that their place asks for.
labels() {
	command -v restorecon >/dev/null || return 0
	sudo restorecon -R "$@"
	# A login screen may start services only through a program that is marked like this.
	[ ! -e "$PREFIX/libexec/labw10-start-services" ] || sudo chcon -t xdm_unconfined_exec_t "$PREFIX/libexec/labw10-start-services" 2>/dev/null || true
}
bluetooth() { compgen -G "/sys/class/bluetooth/hci*" >/dev/null; }
# Only one program can look after the power modes, so a computer that has one keeps it.
has_modes() {
	local p
	for p in /usr/{bin,sbin}/{powerprofilesctl,tuned-ppd,tlp,laptop_mode,auto-cpufreq,system76-power}; do [ ! -e $p ] || return 0; done
	systemctl is-active --quiet tuned
}

step_packages() {
	say "Packages"
	local pk apps=(pcmanfm-qt gvfs qterminal featherpad) # without gvfs, the file manager cannot open the trash
	[ $APPS = yes ] || apps=()
	if [ $SYSTEM = arch ]; then
		pk=(
			# to build the shell and the style
			base-devel cmake ninja git qt6-base qt6-svg layer-shell-qt networkmanager-qt pulseaudio-qt libdbusmenu-lxqt pam wayland-protocols libxcb
			qt6-declarative # for programs that are written in QML
			qt5-base # for the style of Qt 5 programs
			# to run them
			qt5-wayland qt5-svg
			fontconfig ttf-opensans polkit swaylock xdg-utils xdg-user-dirs glib2 gsettings-desktop-schemas dconf ca-certificates
			networkmanager upower file
			qt6-imageformats kimageformats libavif libheif libjxl # for the pictures of phones and of the web
			xdg-desktop-portal-gtk # GTK 4 programs get the font, the icons and the pointer from it, newer ones from nowhere else
			"${apps[@]}"
		)
		# Another desktop has brought sound already.
		[ -n "$(pacman -Qq pipewire-pulse pulseaudio 2>/dev/null)" ] || pk+=(pipewire pipewire-pulse pipewire-alsa wireplumber rtkit)
		local start=()
		! bluetooth || pacman -Qq bluez >/dev/null 2>&1 || { pk+=(bluez); start+=(bluetooth); }
		has_modes || { pk+=(power-profiles-daemon); start+=(power-profiles-daemon); }
		packages "${pk[@]}"
		[ ${#start[@]} = 0 ] || sudo systemctl enable --now "${start[@]}" # Arch does not start new services by itself
		return
	fi
	if [ $SYSTEM = fedora ]; then
		[ "${VERSION_ID%%.*}" -ge 45 ] 2>/dev/null || echo "Warning: made for Fedora 45, this is ${PRETTY_NAME:-unknown}." >&2
		pk=(
			# to build the shell and the style
			gcc-c++ cmake ninja-build git pkgconf-pkg-config qt6-qtbase-private-devel qt6-qtsvg-devel layer-shell-qt-devel
			kf6-networkmanager-qt-devel pulseaudio-qt-qt6-devel libdbusmenu-lxqt-devel pam-devel polkit-devel systemd-devel wayland-protocols-devel libxcb-devel
			qt6-qtdeclarative-devel # for programs that are written in QML
			qt5-qtbase-private-devel qt5-qtbase-static # for the style of Qt 5 programs
			# to run them
			qt5-qtwayland qt5-qtsvg
			mesa-dri-drivers fontconfig open-sans-fonts polkit swaylock xdg-utils xdg-user-dirs dbus-tools glib2 gsettings-desktop-schemas dconf
			ca-certificates NetworkManager-wifi wpa_supplicant upower file
			qt6-qtimageformats kf6-kimageformats # for the pictures of phones and of the web
			xdg-desktop-portal-gtk # GTK 4 programs get the font, the icons and the pointer from it, newer ones from nowhere else
			libdnf5-plugin-actions # tells labw10 about updates, see step_shell
			"${apps[@]}"
		)
	elif [ $SYSTEM = suse ]; then
		[ "$ID" = opensuse-tumbleweed ] || echo "Warning: made for openSUSE Tumbleweed, this is ${PRETTY_NAME:-unknown}." >&2
		pk=(
			# to build the shell and the style
			gcc-c++ cmake ninja git pkgconf-pkg-config qt6-base-private-devel qt6-waylandclient-private-devel qt6-svg-devel layer-shell-qt6-devel
			kf6-networkmanager-qt-devel pulseaudio-qt6-devel libdbusmenu-lxqt-devel pam-devel polkit-devel systemd-devel wayland-protocols-devel libxcb-devel
			qt6-quick-private-devel # for programs that are written in QML
			libqt5-qtbase-private-headers-devel libQt5PlatformSupport-devel-static # for the style of Qt 5 programs
			# to run them
			libqt5-qtwayland libQt5Svg5
			Mesa-dri Mesa-libEGL1 fontconfig google-opensans-fonts polkit pkexec swaylock xdg-utils xdg-user-dirs dbus-1-tools glib2-tools
			gsettings-desktop-schemas dconf ca-certificates NetworkManager wpa_supplicant upower file
			qt6-imageformats kf6-kimageformats # for the pictures of phones and of the web
			xdg-desktop-portal-gtk # GTK 4 programs get the font, the icons and the pointer from it, newer ones from nowhere else
			gnome-tour-data # has the chameleon for the Start button
			"${apps[@]/#gvfs/gvfs-backends}" # the trash is in this part
		)
	fi
	if [ $SYSTEM != debian ]; then
		# Another desktop has brought sound already.
		rpm -q pipewire-pulseaudio >/dev/null || rpm -q pulseaudio >/dev/null || pk+=(pipewire pipewire-pulseaudio pipewire-alsa wireplumber rtkit)
		local start=()
		! bluetooth || rpm -q bluez >/dev/null || { pk+=(bluez); start+=(bluetooth); }
		has_modes || { pk+=(power-profiles-daemon); start+=(power-profiles-daemon); }
		packages "${pk[@]}"
		[ ${#start[@]} = 0 ] || sudo systemctl enable --now "${start[@]}"
		return
	fi
	[ "${VERSION_CODENAME:-}" = trixie ] || echo "Warning: made for Debian 13 (trixie), this is ${PRETTY_NAME:-unknown}." >&2
	pk=(
		# to build the shell and the style
		build-essential cmake ninja-build pkgconf qt6-base-dev qt6-base-private-dev qt6-wayland-dev qt6-wayland-dev-tools
		qt6-declarative-private-dev # for programs that are written in QML
		qtbase5-dev qtbase5-private-dev # for the style of Qt 5 programs
		qt6-wayland-private-dev qt6-svg-dev liblayershellqtinterface-dev libkf6networkmanagerqt-dev libkf6pulseaudioqt-dev
		libdbusmenu-lxqt-dev libpam0g-dev libpolkit-agent-1-dev libsystemd-dev wayland-protocols libxcb1-dev
		# to run them
		qt6-wayland qt6-svg-plugins layer-shell-qt fontconfig fonts-open-sans polkitd pkexec dbus-user-session swaylock
		qtwayland5 libqt5svg5 # Qt 5 programs that are installed later would not bring these any more
		xdg-utils xdg-user-dirs libglib2.0-bin ca-certificates
		pipewire pipewire-pulse pipewire-alsa wireplumber rtkit network-manager wpasupplicant upower file
		qt6-image-formats-plugins kimageformat6-plugins # for the pictures of phones and of the web
		xdg-desktop-portal-gtk # GTK 4 programs get the font, the icons and the pointer from it, newer ones from nowhere else
		"${apps[@]}"
	)
	! bluetooth || pk+=(bluez libspa-0.2-bluetooth) # the second one plays sound on headphones
	has_modes || pk+=(power-profiles-daemon)
	sudo apt-get update
	packages "${pk[@]}"
}

step_labwc() { bash "$HERE/labwc/build.sh"; }

# Writes the font into this user's settings.
choose_font() {
	fc-list -q "$1" || die "The font $1 is not installed. For Segoe UI, run assets/extract-windows.ps1 -SegoeUI on a Windows 10 PC and copy the folder here."
	local f=${XDG_CONFIG_HOME:-$HOME/.config}/labw10/labw10.conf
	mkdir -p "$(dirname "$f")"
	[ -s "$f" ] || echo '[General]' >"$f"
	grep -q '^\[General\]' "$f" || sed -i '1i [General]' "$f"
	sed -i -e '/^font=/d' -e "/^\[General\]/a font=$1" "$f"
	echo "font: $1"
}

step_assets() {
	say "Theme, icons, fonts and pointers"
	local s=$PREFIX/share pointers=$ASSETS/cursors/cursors
	sudo install -d "$s/themes/labw10/labwc" "$s/labw10/labwc" "$s/icons" /usr/local/share/fonts/selawik
	sudo install -m644 "$HERE"/labwc/theme/themerc "$HERE"/labwc/theme/*.svg "$s/themes/labw10/labwc/"
	# the same with white symbols, for title bars in a dark accent color
	sudo rm -rf "$s/themes/labw10-white"; sudo cp -r "$s/themes/labw10" "$s/themes/labw10-white"
	sudo sed -i 's/"#000"/"#fff"/g' "$s"/themes/labw10-white/labwc/*-active.svg
	sudo install -m644 "$HERE"/labwc/session/{rc.xml,menu.xml,autostart,shutdown} "$s/labw10/labwc/"
	sudo install -Dm644 -t "$s/labw10/login" "$HERE"/labwc/login/{rc.xml,menu.xml}
	for v in 3.0 4.0; do
		sudo install -Dm644 -t "$s/themes/labw10/gtk-$v" "$HERE/gtk/gtk-$v"/*
		sudo install -Dm644 -t "$s/themes/labw10/gtk-$v/assets" "$HERE"/gtk/assets/*.svg
	done
	# The system compiles this again whenever a package adds settings, so it also works for programs that are installed later
	sudo install -Dm644 "$HERE/gtk/labw10.gschema.override" /usr/share/glib-2.0/schemas/90_labw10.gschema.override
	[ ! -e /usr/share/glib-2.0/schemas/org.gnome.desktop.interface.gschema.xml ] || sudo glib-compile-schemas /usr/share/glib-2.0/schemas
	sudo install -Dm644 "$HERE/labwc/session/dconf-profile" "$s/dconf/profile/labw10"
	[ $SYSTEM != debian ] || sudo install -Dm644 "$HERE/gtk/chromium" /etc/chromium.d/labw10
	sudo install -Dm644 "$HERE/gtk/firefox.css" "$s/labw10/firefox.css" # labw10-session links it into the profiles
	sudo install -Dm755 "$HERE/labwc/session/labw10-session" "$PREFIX/bin/labw10-session"
	sudo install -Dm644 "$HERE/labwc/session/labw10-mimeapps.list" "$s/applications/labw10-mimeapps.list"
	sudo install -Dm644 "$HERE/labwc/session/labw10-portals.conf" "$s/xdg-desktop-portal/labw10-portals.conf"
	sudo install -m644 "$HERE"/assets/fonts/selawik/* /usr/local/share/fonts/selawik/
	if compgen -G "$ASSETS/fonts/*.ttf" >/dev/null; then # Segoe UI, if extract-windows.ps1 was told to copy it
		sudo install -Dm644 -t /usr/local/share/fonts/segoe-ui "$ASSETS"/fonts/*.ttf
	fi
	sudo install -Dm644 -t /etc/fonts/conf.d "$HERE/assets/fonts/60-labw10.conf"
	fc-cache -f >/dev/null
	[ -z "$FONT" ] || choose_font "$FONT"

	sudo rm -rf "$s"/icons/{labw10,labw10-shadow,labw10-small,labw10-small-shadow,default} "$s/labw10/theme" "$s/labw10/glyphs" "$s"/labw10/{wallpapers,wallpaper.jpg,lockscreen.jpg,search-highlight.svg}
	if [ -f "$ASSETS/theme/Button.json" ]; then
		echo "using Windows files from $ASSETS"
		sudo cp -r "$ASSETS/icons" "$s/icons/labw10"
		sudo cp -r "$pointers" "$s/icons/labw10/"
		# X11 programs made with Qt do not know XCURSOR_THEME. They take the pointers of the theme "default",
		# and not every one of them can read a list of themes here.
		printf '[Icon Theme]\nInherits=labw10\n' | sudo install -Dm644 /dev/stdin "$s/icons/default/index.theme"
		# Qt goes through the sizes from the last name to the first. Above 100%, Qt 6.9 and later pass over the picture that fits
		# if a larger one follows, as 256x256 does after 32x32. The word "large" is behind all numbers, so these come first.
		sudo mkdir "$s/icons/labw10/large"
		for f in "$s"/icons/labw10/[0-9][0-9][0-9]*x*; do [ ! -d "$f" ] || sudo mv "$f" "$s/icons/labw10/large/"; done
		sudo sed -Ei 's#\b[0-9]{3,}x[0-9]+/#large/&#g' "$s/icons/labw10/index.theme"
		sudo cp -r "$ASSETS/theme" "$ASSETS/glyphs" "$s/labw10/"
		for f in wallpaper.jpg lockscreen.jpg search-highlight.svg; do
			[ ! -f "$ASSETS/$f" ] || sudo cp "$ASSETS/$f" "$s/labw10/"
		done
		[ ! -d "$ASSETS/wallpapers" ] || sudo cp -r "$ASSETS/wallpapers" "$s/labw10/"
		# for icons that an older folder does not have, and for documents of which Windows has no picture
		for f in "$HERE"/assets/fallback/*.svg "$HERE"/assets/fallback/documents/*.svg; do
			n=$(basename "$f" .svg); compgen -G "$ASSETS/icons/*/*/$n.png" > /dev/null || sudo install -Dm644 -t "$s/icons/labw10/scalable/labw10" "$f"
		done
	else
		echo "No Windows files in $ASSETS: using open icons and a plain look instead."
		echo "For the real thing, run assets/extract-windows.ps1 on a Windows 10 PC, copy the folder here and run: $0 --only assets"
		case $SYSTEM in
		debian) packages breeze-icon-theme dmz-cursor-theme ;;
		arch) packages breeze-icons xcursor-vanilla-dmz ;;
		fedora) packages breeze-icon-theme adwaita-cursor-theme ;;
		suse) packages kf6-breeze-icons dmz-icon-theme-cursors ;;
		esac
		for pointers in /usr/share/icons/{DMZ-White,Vanilla-DMZ,DMZ,Adwaita}/cursors; do [ ! -d "$pointers" ] || break; done
		sudo install -Dm644 "$HERE/assets/fallback/index.theme" "$s/icons/labw10/index.theme"
		sudo install -Dm644 -t "$s/icons/labw10/scalable/labw10" "$HERE"/assets/fallback/*.svg
	fi
	sudo install -Dm644 -t "$s/icons/labw10/scalable/labw10" "$HERE"/labwc/theme/menu-icons/*.svg "$HERE"/gtk/icons/*.svg "$HERE"/src/settings/data/*.svg

	# The same pointers with a shadow, for those who switch it on, and small sets for labwc itself. labw10-session exchanges them.
	if [ -d "$pointers" ]; then
		local b=${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build
		rm -rf "$b/pointers"; mkdir -p "$b/pointers"
		c++ -O2 -std=c++20 -o "$b/pointer-shadow" "$HERE/assets/pointer-shadow.cpp"
		"$b/pointer-shadow" "$pointers" "$b/pointers"
		printf '[Icon Theme]\nName=labw10-shadow\nInherits=labw10\nHidden=true\n' | sudo install -Dm644 /dev/stdin "$s/icons/labw10-shadow/index.theme"
		sudo cp -r "$b"/pointers/* "$s/icons/"
	fi
	sudo chown -R root:root "$PREFIX"; sudo chmod -R u=rwX,go=rX "$PREFIX/share"
	labels "$PREFIX" /usr/local/share/fonts /etc/fonts/conf.d /usr/share/glib-2.0/schemas
}

step_shell() {
	say "Shell, lock screen and Qt style"
	local b=${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build/shell
	# The build folder remembers where the source was. Start again if that has changed.
	[ ! -f "$b/CMakeCache.txt" ] || grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$HERE/src" "$b/CMakeCache.txt" || rm -rf "$b"
	cmake -S "$HERE/src" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$PREFIX" ${CMAKE_EXTRA:-} >/dev/null
	cmake --build "$b"
	sudo cmake --install "$b" >/dev/null
	# Every system has its own name for the rules that all logins share.
	local rules=system-auth
	[ ! -e /etc/pam.d/common-auth ] || rules=common-auth
	sed "s/@rules@/$rules/" "$HERE/src/lock/labw10-lock.pam" | sudo install -Dm644 /dev/stdin /etc/pam.d/labw10-lock
	# The part of Task Manager that reads the numbers of all programs. systemd starts it only while Task Manager is open.
	local h=$HERE/src/taskmgr/helper
	sed "s|@prefix@|$PREFIX|" "$h/labw10-taskmgr.service" | sudo install -Dm644 /dev/stdin /etc/systemd/system/labw10-taskmgr.service
	sudo install -Dm644 -t /usr/share/dbus-1/system-services "$h/org.labw10.TaskManager1.service"
	sudo install -Dm644 -t /usr/share/dbus-1/system.d "$h/org.labw10.TaskManager1.conf"
	sudo install -Dm644 -t /usr/share/polkit-1/actions "$h/org.labw10.taskmanager.policy"
	labels "$PREFIX" /etc/pam.d /etc/systemd/system/labw10-taskmgr.service /usr/share/dbus-1 /usr/share/polkit-1/actions
	sudo systemctl daemon-reload
	sudo systemctl reload dbus 2>/dev/null || true # it notices new files by itself, but this is quicker
	[ $SYSTEM != debian ] || return 0
	# The other systems get new versions of Qt all the time. labw10 uses parts of Qt that can change with them, and on openSUSE
	# they fit exactly one version. So labw10 builds itself again when it has to, from a copy of its source that only root can change.
	pkg-config --modversion Qt6Core | sudo install -Dm644 /dev/stdin "$PREFIX/share/labw10/qt-version"
	sudo rm -rf "$PREFIX/source" /var/cache/labw10 "$PREFIX/bin/labw10-check-qt" # the last one is from older versions
	sudo install -d "$PREFIX/source"
	sudo cp -r "$HERE/src" "$HERE/protocols" "$PREFIX/source/"
	sudo chown -R root:root "$PREFIX/source"; sudo chmod -R u=rwX,go=rX "$PREFIX/source"
	sudo install -Dm755 -t "$PREFIX/libexec" "$HERE/scripts/labw10-rebuild"
	sudo install -Dm644 -t /etc/systemd/system "$HERE/scripts/labw10-rebuild.service"
	local news # how each system tells labw10 about updates
	case $SYSTEM in
	arch) news=/etc/pacman.d/hooks/labw10.hook; sudo install -Dm644 "$HERE/scripts/labw10.hook" $news ;;
	fedora) news=/etc/dnf/libdnf5-plugins/actions.d/labw10.actions; sudo install -Dm644 "$HERE/scripts/labw10.actions" $news ;;
	suse) news=/usr/lib/zypp/plugins/commit/labw10; sudo install -Dm755 "$HERE/scripts/labw10-zypp-plugin" $news ;;
	esac
	labels "$PREFIX" /etc/systemd/system/labw10-rebuild.service $news
	sudo systemctl daemon-reload
	sudo systemctl enable labw10-rebuild.service >/dev/null 2>&1
}

step_network() {
	say "Network"
	[ $NETWORK = yes ] || { echo "left as it is"; return; }
	systemctl -q is-active NetworkManager ||
		echo "NetworkManager is not running, so the network popup stays empty. To use it: sudo systemctl enable --now NetworkManager"
	[ -r /etc/network/interfaces ] || { echo "nothing to do"; return; }
	local cards=() other=() name method
	# Debian's installer puts the card into this file, and NetworkManager does not touch cards that are in it.
	# It is readable by root only when there is a Wi-Fi password in it.
	while read -r name method extra; do
		case $method$extra in
		dhcp) cards+=("$name") ;;
		*) other+=("$name ($method${extra:+, $extra})") ;;
		esac
	done < <(sudo awk '
		$1 == "iface" { name = $3 == "inet" && $2 != "lo" ? $2 : ""; if (name) how[name] = $4 }
		name && $1 ~ /^(wpa-conf|wpa-roam|wpa-eap|wpa-identity|wireless-key[0-9]*)$/ { extra[name] = " " $1 }
		END { for (n in how) print n, how[n] extra[n] }' /etc/network/interfaces | sort)
	[ ${#other[@]} -eq 0 ] || echo "Not changed, because only DHCP with a normal Wi-Fi password can be moved safely: ${other[*]}"
	[ ${#cards[@]} -gt 0 ] || { echo "nothing to do"; return; }
	echo "Handing ${cards[*]} to NetworkManager. A remote connection will pause for a few seconds."
	sudo install -m755 "$HERE/scripts/network-handover" /run/labw10-network-handover
	# a separate service, so that it finishes even if this terminal loses its connection
	if sudo systemd-run --quiet --collect --wait --unit=labw10-network sh /run/labw10-network-handover "${cards[@]}"; then
		for name in "${cards[@]}"; do echo "$name: address $(nmcli -g IP4.ADDRESS device show "$name")"; done
	else
		echo "That did not work. What happened: journalctl -u labw10-network -t labw10-network" >&2
	fi
}

step_login() {
	say "Login screen"
	local other name mine=no greeter=greeter
	sudo install -d /usr/share/wayland-sessions
	printf '[Desktop Entry]\nName=labw10\nComment=Windows 10 style desktop on labwc\nExec=%s/bin/labw10-session\nType=Application\n' "$PREFIX" |
		sudo tee /usr/share/wayland-sessions/labw10.desktop >/dev/null
	other=$(basename "$(readlink /etc/systemd/system/display-manager.service)" .service) name=$other
	# openSUSE starts all login screens through one service.
	[ "$other" != display-manager-legacy ] || name=$(basename "$(readlink -f /etc/alternatives/default-displaymanager)")
	if [ -n "$other" ] && [ "$other" != greetd ] && [ $OWN_LOGIN = no ]; then
		echo "This computer already has a login screen ($name), and it stays. Choose labw10 in its list of desktops."
		echo "To use the login screen of labw10 instead, which offers all desktops too: $0 --only login --login-screen"
		return
	fi
	command -v greetd >/dev/null || mine=yes
	case $SYSTEM in # each has its own name for the user that the login screen runs as
	debian) packages greetd tuigreet; greeter=_greetd ;;
	arch) packages greetd greetd-tuigreet ;;
	suse) packages greetd tuigreet ;;
	fedora) packages greetd tuigreet; greeter=greetd ;;
	esac
	# The login screen offers the other desktops of the computer too. The older ones need a program that starts Xorg for them.
	if compgen -G "/usr/share/xsessions/*.desktop" >/dev/null && command -v Xorg >/dev/null && ! command -v startx >/dev/null; then
		case $SYSTEM in
		debian | suse) packages xinit ;;
		arch) packages xorg-xinit ;;
		fedora) packages xorg-x11-xinit ;;
		esac
	fi
	[ $mine = no ] || sudo touch /etc/greetd/installed-by-labw10
	[ -e /etc/greetd/config.toml.before-labw10 ] || sudo cp /etc/greetd/config.toml /etc/greetd/config.toml.before-labw10
	# The login screen cannot look into home folders. Every user gets a folder here, and the shell copies a few settings into it.
	getent passwd | awk -F: '$3 >= 1000 && $3 < 60000 && $7 !~ /(nologin|false)$/ { print $1, $4 }' | while read -r name group; do
		sudo install -d -o "$name" -g "$group" "/var/lib/labw10/login/$name" </dev/null
	done
	"$PREFIX/bin/labw10-shell" share-login
	sudo install -d -o "$greeter" -g "$(id -gn "$greeter")" /var/lib/labw10/greeter # what the login screen remembers, see labw10-session
	local stores=()
	case $SYSTEM in debian | fedora) stores=(-e '/^# The stores/,$d') ;; esac # greetd opens them itself there
	sed "${stores[@]}" -e "s|@prefix@|$PREFIX|" "$HERE/src/lock/labw10-login.pam" | sudo install -Dm644 /dev/stdin /etc/pam.d/labw10-login
	labels /etc/pam.d/labw10-login
	{
		printf '[terminal]\nvt = 7\n\n[general]\nservice = "labw10-login"\n\n[default_session]\ncommand = "%s/bin/labw10-session --login"\nuser = "%s"\n' "$PREFIX" "$greeter"
		# for the login screen itself, unless greetd has rules of its own for that
		[ -e /etc/pam.d/greetd-greeter ] || [ -e /usr/lib/pam.d/greetd-greeter ] || echo 'service = "greetd"'
		[ $AUTOLOGIN = no ] || printf '\n# automatic login, once per boot\n[initial_session]\ncommand = "%s/bin/labw10-session"\nuser = "%s"\n' "$PREFIX" "$(id -un)"
	} | sudo tee /etc/greetd/config.toml >/dev/null
	# Only now, when everything is in place, the other one goes. If something fails before this, the computer still has a login screen.
	if [ -n "$other" ] && [ "$other" != greetd ]; then
		sudo systemctl disable "$other"
		echo "$other" | sudo install -Dm644 /dev/stdin /etc/greetd/replaced-by-labw10
	fi
	sudo systemctl enable greetd >/dev/null 2>&1
	sudo systemctl set-default graphical.target >/dev/null 2>&1
}

step_uninstall() {
	say "Removing labw10"
	[ ! -e /etc/greetd/config.toml.before-labw10 ] || sudo mv /etc/greetd/config.toml.before-labw10 /etc/greetd/config.toml
	if [ -e /etc/greetd/installed-by-labw10 ] || [ -e /etc/greetd/replaced-by-labw10 ]; then
		sudo rm -f /etc/greetd/installed-by-labw10
		sudo systemctl disable greetd >/dev/null 2>&1
		if [ -e /etc/greetd/replaced-by-labw10 ]; then
			sudo systemctl enable "$(cat /etc/greetd/replaced-by-labw10)"
			sudo rm /etc/greetd/replaced-by-labw10
			echo "The computer starts to its former login screen again."
		else
			echo "The computer starts to a login with text again."
		fi
	fi
	[ ! -e /etc/network/interfaces.before-labw10 ] ||
		echo "The network stays with NetworkManager. The old setup is in /etc/network/interfaces.before-labw10."
	sudo rm -rf "$PREFIX" /opt/labwc /usr/local/bin/labwc /usr/share/wayland-sessions/labw10.desktop /usr/local/share/fonts/{selawik,segoe-ui} /etc/fonts/conf.d/60-labw10.conf /etc/pam.d/labw10-{lock,login}
	sudo systemctl stop labw10-taskmgr labw10-rebuild 2>/dev/null || true
	[ ! -e /etc/systemd/system/labw10-rebuild.service ] || sudo systemctl disable labw10-rebuild.service >/dev/null 2>&1
	sudo rm -f /etc/systemd/system/labw10-{taskmgr,rebuild}.service /usr/lib/zypp/plugins/commit/labw10 /usr/share/dbus-1/{system-services/org.labw10.TaskManager1.service,system.d/org.labw10.TaskManager1.conf} /usr/share/polkit-1/actions/org.labw10.taskmanager.policy
	sudo systemctl daemon-reload
	sudo rm -f /usr/share/glib-2.0/schemas/90_labw10.gschema.override /etc/chromium.d/labw10 /etc/pacman.d/hooks/labw10.hook /etc/dnf/libdnf5-plugins/actions.d/labw10.actions
	[ ! -e /usr/share/glib-2.0/schemas/gschemas.compiled ] || sudo glib-compile-schemas /usr/share/glib-2.0/schemas
	sudo rm -rf /var/lib/labw10 /var/cache/labw10 /var/lib/greetd/.local/state/labw10
	rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/labw10-build" "${XDG_CONFIG_HOME:-$HOME/.config}/CachyOS/cachyos-pi/labw10"
	find "$HOME/.mozilla/firefox" "${XDG_CONFIG_HOME:-$HOME/.config}/mozilla/firefox" -maxdepth 3 -name userChrome.css -lname "$PREFIX/*" -delete 2>/dev/null || true
	echo "Your settings in ~/.config/labw10 were kept."
}

for s in ${STEPS//,/ }; do
	declare -F "step_$s" >/dev/null || die "unknown step $s"
	"step_$s"
done
case $STEPS in
*login*)
	if systemctl -q is-enabled greetd 2>/dev/null; then say "Done. Restart the computer to get to the new desktop: sudo reboot"
	else say "Done. Sign out and choose labw10 on the login screen."; fi ;;
*) say "Done" ;;
esac
