# labw10

Your Windows 10 workspace on Linux.

labw10 is a desktop for Debian 13 that looks and works like Windows 10: the taskbar, the start menu, the tray popups, the
window frames, and a matching style for Qt 6 and GTK programs. It runs on Wayland with the [labwc](https://labwc.github.io)
window manager. The shell is written from scratch in C++ and Qt 6.

> **Status:** young. It is developed and tested in a virtual machine. Wi-Fi, Bluetooth, battery and brightness have only
> been tested with simulated hardware so far. Reports from real computers are very welcome. The messages of the desktop
> help with that: `journalctl -b -t labw10 -t labw10-login`

## What you get

- **Taskbar** with pinned programs, live window previews, right-click lists, tray icons and a clock. On several screens,
  every screen has one.
- **Start menu** with an app list, tiles you can move and resize, and app search as you type.
- **Popups** for volume, network, Bluetooth, battery, calendar and notifications.
- **Windows** with the familiar frame, system menu and snapping at the screen edges.
- **Login and lock screen** with a picture of their own, the large clock, and a sign-in page with a power menu.
- **Qt 6, GTK 3 and GTK 4 programs** in the Windows 10 style, including the newer ones of GNOME. A file manager, a
  terminal and a text editor come with it.
- **An "Activate Windows" watermark**, or "Activate Linux". It is a joke and it is off by default.

## Install

You need Debian 13 (trixie) on a 64-bit PC, an internet connection and a user who may use `sudo`. A fresh Debian without
a desktop is best. The installer adds about 500 Debian packages, most of them for building labw10.

### 1. Get the real look (optional)

This repository contains no files from Windows. If you have a Windows 10 PC, a script can collect the icons, control
images, mouse pointers and pictures for the desktop and the lock screen from it, for your own use:

```powershell
powershell -ExecutionPolicy Bypass -File assets\extract-windows.ps1 -SegoeUI
```

Then copy the new folder `.local\extracted` to the same place in the project folder on the Debian computer. Leave out
`-SegoeUI` if you do not want the font. Without these files, labw10 uses open icons, the open font Selawik and a plainer
look.

### 2. Run the installer

```sh
sudo apt install git
git clone https://github.com/nomi-san/labw10.git
cd labw10
./install.sh
sudo reboot
```

It takes a few minutes. Run it as your normal user; it asks for your password when it needs to.

| Option | What it does |
| --- | --- |
| `--font "Segoe UI"` | uses another installed font than Selawik |
| `--assets <folder>` | takes the Windows files from another folder |
| `--autologin` | signs you in without asking for a password |
| `--no-apps` | leaves out the file manager, terminal and text editor |
| `--keep-network` | does not touch the network setup; the network popup then stays empty |
| `--only <steps>` | runs only some steps, such as `assets,shell` |
| `--uninstall` | removes labw10 again; the Debian packages stay |

### What it changes on your computer

- labwc and newer versions of the libraries it needs go to `/opt/labwc`, and labw10 goes to `/opt/labw10`. No Debian
  package is replaced.
- The computer starts to the login screen of labw10. The service greetd runs it. If it does not work on your computer, a
  login with text takes its place.
- NetworkManager takes over network cards that use plain DHCP, including Wi-Fi with a normal password. If that fails, the
  old setup comes back. The original file is kept as `/etc/network/interfaces.before-labw10`.

## Settings

Win+I opens the Settings app. It does not have everything yet. All settings are in `~/.config/labw10/labw10.conf`, and
changes apply when you save the file.

| Section | Setting | Example |
| --- | --- | --- |
| `[General]` | `accent` | `#0078d7` |
| | `font` | `Selawik`, or any installed font |
| | `wallpaper` | `~/Pictures/beach.jpg` |
| | `watermark` | `off`, `windows` or `linux` |
| `[screens]` | name of the screen | `eDP-1=1920x1080 125%` |
| `[clock]` | `time`, `date` | `h:mm AP`, `M/d/yy` |
| `[taskbar]` | `search` | `true` shows the search box |
| | `screen` | the screen with the tray, such as `DP-1` |
| `[tray]` | `showAll` | `false` hides icons behind an arrow |
| `[lock]` | `wallpaper` | another picture for the lock and login screen |
| | `blur` | `false` keeps that picture sharp while you type the password |
| `[power]` | `lockOnSleep` | `true` locks the screen before sleep |

The sign-in page shows your own picture if you save one as `~/.face`.

The login screen looks like the desktop of the user who signed in last. For that, the desktop keeps a copy of a few
settings and pictures in `/var/lib/labw10/login`. After adding a user to the computer, run `./install.sh --only login`
once, so that this user gets a folder there too.

The keyboard layout is the one you chose while installing Debian. It is in `/etc/default/keyboard`.

To change key bindings or window behaviour, copy `/opt/labw10/share/labw10/labwc` to `~/.config/labw10/labwc` and edit
the copy.

### Programs that draw their own title bar

Some programs draw their window buttons themselves. This gives them the ones of labw10:

| Program | What to do |
| --- | --- |
| Firefox | nothing |
| programs of GNOME | nothing |
| Chromium from Debian | nothing in a new profile, otherwise Settings > Appearance > **Use GTK** |
| Chrome, Edge, Brave and others | Settings > Appearance > **Use GTK** |
| VS Code | the setting `"window.titleBarStyle": "native"` |

If you prefer another look for GTK programs, run `gsettings set org.gnome.desktop.interface gtk-theme Adwaita` and log in
again.

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| Win, Ctrl+Esc | start menu |
| Win+S | search |
| Win+A | notifications |
| Win+E | file manager |
| Win+I | Settings |
| Win+D | show the desktop |
| Win+L | lock |
| Win+Left, Win+Right | snap the window to that half |
| Win+Up, Win+Down | maximize or restore, minimize |
| Alt+Tab, Alt+F4, Alt+Space | switch, close, system menu |
| Print | screenshot to `Pictures/Screenshots` |

## Not there yet

- dark mode for programs, and a settings window
- searching for files, and icons on the desktop
- switching between keyboard layouts
- window animations

## How it is built

| Folder | Contents |
| --- | --- |
| `src/shell` | taskbar, start menu, popups, wallpaper |
| `src/settings` | the Settings app |
| `src/lock` | the login and lock screen, a small program of its own |
| `src/style` | the style for Qt 6 programs |
| `src/session` | a small helper that keeps the desktop from freezing inside VMware |
| `labwc` | build script, small patches, theme and key bindings for labwc |
| `gtk` | the look of GTK 3 and GTK 4 programs, written in CSS |
| `assets` | the script for Windows files, and the font Selawik |
| `tests` | small helpers for trying things out |

The labwc patches only add details. If one does not fit a newer labwc, the build skips it and goes on.

## Licence

labw10 is free software under the [GNU General Public License, version 2](LICENSE), or any later version if you prefer.

- The Qt style is based on the Windows style of [Qt](https://www.qt.io), © The Qt Company Ltd. Those files are under
  version 2 or version 3 of the licence, as their first lines say.
- The patches in `labwc/patches` belong to labwc, which is under version 2 only.
- The font Selawik is © Microsoft Corporation, under the [SIL Open Font License](assets/fonts/selawik/LICENSE.txt).
- The file in `protocols` has its own licence at the top.

labw10 is an independent project. It is not made, supported or approved by Microsoft. Windows and Segoe UI are trademarks
of Microsoft. The files that `extract-windows.ps1` collects belong to Microsoft: use them on your own computers and do not
publish them.
