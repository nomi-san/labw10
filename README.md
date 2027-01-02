# labw10

Your Windows 10 workspace on Linux.

labw10 is a desktop for Debian 13, Arch Linux, Fedora 45 and openSUSE Tumbleweed that looks and works like Windows 10: the
taskbar, the start menu, the tray popups, the window frames, and a matching style for Qt and GTK programs. It runs on Wayland
with the [labwc](https://labwc.github.io) window manager. The shell is written from scratch in C++ and Qt 6.

> **Status:** young. It is developed in a virtual machine, and one laptop runs it so far. Wi-Fi, Bluetooth, battery,
> brightness, power modes and sleep have had little testing on real hardware. Reports from other computers are very welcome.
> The messages of the desktop help with that: `journalctl -b -t labw10 -t labw10-login`

## What you get

- **Icons on the desktop** that you can arrange, rename and drag, with the right-click menus, the copy window and the
  Recycle Bin you know.
- **Taskbar** with pinned programs, live window previews, right-click lists, tray icons and a clock. It can be at any
  edge of the screen, with small buttons, and hide itself. On several screens, every screen has one.
- **Start menu** with an app list, tiles you can move and resize, and app search as you type. Its button shows the logo of
  your distribution.
- **Popups** for volume, network, Bluetooth, battery, calendar and notifications, with switches for Bluetooth, night light and
  battery saver.
- **Snips** of the screen with Win+Shift+S. They are ready to paste at once, and a click on the notification opens them for
  marking and cropping.
- **Photo Viewer** for pictures of all usual kinds, from JPEG to WebP and AVIF, with pens and cropping.
- **Clipboard history** with Win+V, for the texts and pictures that you copied lately. It is off until you turn it on.
- **Several screens** that you arrange with the mouse, a projector with Win+P, and virtual displays that other devices can
  show over the network.
- **Night light** with warm colors, at set hours or from sunset to sunrise.
- **Power settings** as on a Windows laptop: when the screen goes off and the computer sleeps, the power mode, and battery
  saver.
- **Windows** with the familiar frame, system menu and snapping at the screen edges.
- **Animations and shadows** as in Windows 10, for windows, menus, the taskbar and its popups. You can turn off each kind.
- **Settings app** for displays, power, the clipboard, background, colors, fonts, the lock screen, Start, the taskbar and
  visual effects.
- **Task Manager** with processes, performance graphs, startup programs, details and services.
- **Login and lock screen** with a picture of their own, the large clock, and a sign-in page with a power menu. The login
  screen can start other desktops too.
- **Password window** in the look of "Windows Security", for programs that need administrator rights.
- **Qt 5, Qt 6, GTK 3 and GTK 4 programs** in the Windows 10 style, including the newer ones of GNOME. A file manager, a
  terminal and a text editor come with it.
- **An "Activate Windows" watermark**, or "Activate Linux". It is a joke and it is off by default.

## Install

You need a 64-bit PC with one of these systems, an internet connection and a user who may use `sudo`:

- **Debian 13** (trixie). A fresh one without a desktop is best. The installer adds about 500 packages, most of them for
  building labw10.
- **Arch Linux**, or a system based on it such as CachyOS. Update it first: `sudo pacman -Syu`.
- **Fedora 45**. The Server edition is best, because it comes without a desktop. The editions with a fixed system, such as
  Silverblue, do not work.
- **openSUSE Tumbleweed**. Update it first: `sudo zypper dup`. The versions with a fixed system, such as Aeon and MicroOS, do
  not work.

If the computer already has another desktop, such as KDE Plasma, both can live side by side. See
[below](#next-to-another-desktop).

### 1. Get the real look (optional)

This repository contains no files from Windows. If you have a Windows 10 PC, a script can collect the icons, control
images, mouse pointers and pictures for the desktop and the lock screen from it, for your own use:

```powershell
powershell -ExecutionPolicy Bypass -File assets\extract-windows.ps1 -SegoeUI
```

Then copy the new folder `.local\extracted` to the same place in the project folder on the Linux computer. Leave out
`-SegoeUI` if you do not want the font. Without these files, labw10 uses open icons, the open font Selawik and a plainer
look.

### 2. Run the installer

```sh
sudo apt install git        # Arch: sudo pacman -S git, Fedora: sudo dnf install git, openSUSE: sudo zypper install git
git clone https://github.com/nomi-san/labw10.git
cd labw10
./install.sh
sudo reboot
```

It takes a few minutes. Run it as your normal user; it asks for your password when it needs to. On openSUSE that is the
password of root.

| Option | What it does |
| --- | --- |
| `--font "Segoe UI"` | uses another installed font than Selawik |
| `--assets <folder>` | takes the Windows files from another folder |
| `--autologin` | signs you in without asking for a password |
| `--no-apps` | leaves out the file manager, terminal and text editor |
| `--login-screen` | replaces the login screen of another desktop with the one of labw10, which offers all desktops too |
| `--keep-network` | does not touch the network setup; the network popup then stays empty |
| `--only <steps>` | runs only some steps, such as `assets,shell` |
| `--uninstall` | removes labw10 again; the packages it needed stay |

### What it changes on your computer

- labwc goes to `/opt/labwc`, on Debian together with newer versions of the libraries it needs, and labw10 goes to
  `/opt/labw10`. No package is replaced.
- The computer starts to the login screen of labw10, unless it already has one. The service greetd runs it. If it does not
  work on your computer, a login with text takes its place.
- Programs that are registered to start at sign-in start here too. [Task Manager](#task-manager) can turn them off.
- A small service for Task Manager is added. It runs as root, but only while Task Manager is open.
- The service `power-profiles-daemon` is installed for the [power modes](#battery-and-power). A computer that already has
  TLP, `tuned-ppd` or another program of this kind keeps it, and nothing is added.
- On Arch, Fedora and openSUSE, another service builds labw10 again [after updates of Qt](#after-updates-of-qt).
- On Debian, NetworkManager takes over network cards that use plain DHCP, including Wi-Fi with a normal password. If that
  fails, the old setup comes back. The original file is kept as `/etc/network/interfaces.before-labw10`.

### Next to another desktop

The login screen of the computer stays. Sign out, choose **labw10** in its list of desktops, and sign in.

If you prefer the login screen of labw10, run `./install.sh --only login --login-screen`. It has a button for choosing the
desktop next to the one for the power, and it remembers the last choice of every user. The stores in which GNOME and KDE keep
passwords open with your password, as before. If the old login screen signed you in by itself, this one asks for your password,
unless you add `--autologin`.

The other desktop keeps its look: programs of GTK and KDE get the one of labw10 only here. labw10 takes over the language you
chose in Plasma. The fonts Selawik and Segoe UI are there for all desktops, so some websites may use them.

### After updates of Qt

labw10 uses internal parts of Qt, and Arch, Fedora and openSUSE get a new version of Qt every few months. labw10 then builds
itself again in the background, right after the update. That takes a few minutes, and the new version counts from the next
sign-in on. If the computer restarts before that, it finishes the work before the login screen appears and says so.

If building fails, `journalctl -u labw10-rebuild` tells why. A newer labw10 may already fit: `git pull`, then
`./install.sh --only shell`.

## Icons on the desktop

The desktop shows what is in your `Desktop` folder, together with This PC and the Recycle Bin. A right-click on a free place
offers the size and the order of the icons, new files, Paste and Undo. Ctrl and the mouse wheel change the size too. Settings >
Background > **Desktop icon settings** chooses which icons of the system are there.

You can drag files between the desktop, file managers and web browsers, onto folders, programs and the Recycle Bin, and
programs out of Start. The words next to the pointer tell what is going to happen:

| While dragging | What happens |
| --- | --- |
| nothing else | the files move. To a folder on another drive they are copied |
| Ctrl | they are copied |
| Shift | they move |
| Alt | you get shortcuts |
| right mouse button | a menu asks |
| Esc | nothing |

If you rest on a button of the taskbar meanwhile, its window comes to the front. The strip at the far end brings up the desktop.

The usual keys work as well: F2, F5, Delete, Shift+Delete, Alt+Enter, and Ctrl with A, C, X, V or Z.

Some things are different from Windows:

- Programs and scripts from elsewhere ask before they run for the first time. labw10 keeps your answer outside of the file, so
  nothing you download can bring its own permission. If the file changes, the question comes again.
- Shortcuts to files and folders are links, which every program on Linux understands. Those to programs and websites are
  `.desktop` files.
- Undoing a copy puts it into the Recycle Bin. Undo remembers the last 50 changes since you signed in.
- **New** in the right-click menu also offers what you put into your `Templates` folder.
- Programs that still use the older window system X11 can take files, but dragging something out of them does not work yet.
  Copying and pasting does.

## Snips and photos

Win+Shift+S freezes the screens and shows a bar with four ways to take a snip:

| Button | What it takes |
| --- | --- |
| Rectangle | the area that you drag over |
| Freeform | what you draw a line around. Everything else becomes transparent |
| Window | the window that you click on, or the whole screen if you click on the desktop |
| Full screen | all screens in one picture |

You can paste the snip right away. A click on its notification opens it in **Photo Viewer**, where you can mark and crop it.
Every change is copied again by itself. The last ten snips stay in the notification list until you remove them or sign out. They
are only in memory, so save the ones that you want to keep with Ctrl+S.

If you need some seconds to prepare the screen, search for "snip" and choose "Snip in 3 seconds", or 5 or 10.

Photo Viewer opens when you double-click a picture:

| Keys | Action |
| --- | --- |
| Left, Right | the picture before or after this one in the folder |
| mouse wheel, double click | zoom, or switch between the whole picture and its actual size |
| F11 | full screen |
| Ctrl+E | mark and crop. Shift draws straight lines, and a second click on a pen shows its colors, sizes and arrows |
| Ctrl+, Ctrl+. | rotate left, rotate right |
| Delete, Ctrl+Z | to the Recycle Bin, and back |

- Rotating only turns the picture in the window. To keep it, press Ctrl+E and **Save**, or Ctrl+S for a new file. JPEG, PNG,
  TIFF and BMP files that are only rotated lose no quality. Marks and cropping are only saved when you say so, too.
- HEIC, the format of iPhone photos, works on Debian and Arch. Fedora and openSUSE leave its decoder out. The package
  `libheif-freeworld` from RPM Fusion or `libheif-HEIF` from Packman brings it.
- To use another program for pictures, right-click one and choose **Open with**.

## Clipboard

Win+V shows the last 25 texts and pictures that you copied. This is off at first, and the window offers to turn it on. A click
on one of them pastes it into the program you are using.

| Keys | Action |
| --- | --- |
| Up, Down, Home, End | choose one |
| Enter | paste it |
| T | paste only its text, without colors and sizes |
| P, U | pin it, unpin it |
| Delete | remove it |
| Esc, Win+V | close the window |

- The list is only in memory, and it is gone when you sign out. What you pin is saved as a file, which only you can read. It is
  not encrypted.
- Programs can mark what you copy as secret, and then it is not in the list. Password managers such as KeePassXC do that, and
  Firefox in private windows. Chromium does not.
- Copied files are not in the list, and nothing that is larger than 50 MB.
- The window opens at the text cursor. Older programs that use X11 do not tell where that is. For them, it opens at the lower
  right of the screen.
- What you copied last stays there when you close its program, also while the list is off.

## Task Manager

Ctrl+Shift+Esc opens it, or a right-click on the taskbar. It starts as a small list of the open programs. **More details**
shows all of it:

| Tab | What it is for |
| --- | --- |
| Processes | what every program uses of the processor, memory, disks, network and graphics card, and ending it |
| Performance | graphs of the last minute, and details about the hardware. A double click makes a small window of one graph |
| Startup | the programs that start when you sign in, how much each one slows that down, and turning them off |
| Details | every single process, with its priority, the processors it may use, and ending it with all that it has started |
| Services | the services of the system and your own: start, stop and restart |

Ending a program of the system or changing one of its services needs your password.

Some things are different from Windows, because Linux works differently:

- Linux tells only root what other users' programs do with disks and the network. So a small service, `labw10-taskmgr`,
  reads these numbers. It has no other function, it answers only the person who sits at the computer, and it ends together
  with Task Manager. It counts bytes and does not look at what is sent.
- Numbers of graphics cards come from the drivers that are part of Linux. They are tested with AMD, and Intel should work
  the same way. Nvidia's own driver does not give them.
- Turning a program off under Startup counts only for labw10. Another desktop still starts it.
- **Always on top** in the Options menu keeps it above all other windows, but not above the taskbar and Start.

Win+R opens the Run window. It takes programs, folders, documents and web addresses, and can start a program with `sudo`
rights. Close such a program when you are done with it: while its window is open, your other programs could press keys in it.

## When a program needs your password

Some things need the rights of an administrator, such as changing a service or starting a program with `sudo` rights. Linux
then asks for your password in a window called **Linux Security**. It names the program that asks, and for `sudo` rights it
shows the whole command that is going to run. If you did not start anything like that, choose **Cancel**.

- **More choices** is there if other people on this computer may answer too.
- openSUSE asks for the password of root here.
- Cancelling does not count as a wrong password. That matters on Arch, where three wrong ones lock your account for ten minutes.
- Fingerprint readers and second factors work if they are set up for polkit, the part of Linux that asks. With one of them,
  cancelling can count as a wrong try.

## Settings

Win+I opens the Settings app. Changes apply at once.

| Page | What you can change |
| --- | --- |
| Display | brightness, night light, scale, resolution, orientation, refresh rate, how several screens are arranged, virtual displays, the details of each screen, and the graphics settings |
| Power & sleep | when the screen goes off and the computer sleeps, and the power mode |
| Battery | battery saver. This page is only there on computers with a battery |
| Clipboard | whether Win+V shows what you copied, and a button that clears the clipboard |
| Background | a picture, a color, a slideshow, or a new picture every day |
| Colors | the accent color, and whether the taskbar, Start and title bars show it |
| Lock screen | the picture of the lock screen and the login screen |
| Fonts | the font of the desktop and its programs |
| Start | what the menu lists, more tiles, and the folders in its sidebar |
| Taskbar | its edge of the screen, small buttons, hiding, the icons next to the clock, and several screens |
| Visual effects | what moves, and what casts a shadow |
| Activation | the watermark |

The app writes the file `~/.config/labw10/labw10.conf`. You can edit it as well: changes apply when you save it. A few
settings are only there:

| Section | Setting | Example |
| --- | --- | --- |
| `[General]` | `terminal` | `qterminal`, for programs that run in a terminal |
| `[clock]` | `time`, `date` | `h:mm AP`, `M/d/yy` |
| `[graphics]` | `gtk4` | `auto`, after you have used the switch: labw10 decides again |
| `[start]` | `height` | `605` |
| `[taskbar]` | `searchPicture` | another SVG picture for the search box, or `off` |
| `[power]` | `lockOnSleep` | `false` does not lock the screen before sleep |

### Night light

The switch is on the Display page and in the notifications popup. The link below it leads to the strength and the schedule.

- **Set hours** or **Sunset to sunrise**. labw10 works out the sunset itself, from the city of your time zone and without the
  internet. If you live far away from that city, this can be wrong by an hour or more. Then use set hours.
- If you switch it by hand, that lasts until the next change in the schedule. The login screen follows it too.
- The graphics card makes the colors warmer on its way to the screen, so games and videos stay as fast as before. Where its
  driver cannot do that, as in VMware, the switch is not there.

### Several screens and virtual displays

- **Win+P** opens a panel for a projector or another screen: PC screen only, Duplicate, Extend, or Second screen only. The last
  one asks whether you can see the picture. Without an answer, everything goes back after 15 seconds.
- **A virtual display** exists only in memory. Another device can show it with a program such as Sunshine, but that has not
  been tested yet. You can add two of them on the Display page, with up to 2560 × 1600 and 30, 60 or 120 Hz. They come back
  when you sign in, and one real screen is always on then.
- Win+Shift+Left and Win+Shift+Right move a window to another display, and back from one that you cannot see.

Scripts can add and remove virtual displays too. A size or rate that is not possible becomes the closest one that is:

```sh
labw10-shell add-display 1920x1080@60
labw10-shell remove-display
```

### Graphics settings

This page is behind a link on the Display page.

- **Variable refresh rate** is there if one of your screens supports it. It works while a window fills the whole screen, for
  example a game.
- **Hardware-accelerated GTK 4 apps** counts for programs that you open afterwards. Where programs cannot use the graphics
  card, as in VMware, it is off from the start. There, each of these programs would load a driver that draws with the
  processor and takes 50 to 120 MB. GTK 3 programs never use the graphics card for their windows.

### Battery and power

These are the times at first. You can change them under Power & sleep.

| | The screen goes off after | The computer sleeps after |
| --- | --- | --- |
| Laptop on battery | 5 minutes | 15 minutes |
| Laptop that is plugged in, or a computer without a battery | 10 minutes | never |
| Virtual machine | never | never |

- A video keeps the screen on, and music keeps the computer awake. Firefox reports only videos with sound.
- After sleep you need your password again, but not if only the screen was off.
- The lock screen and the login screen go dark after a minute, except in virtual machines.
- **Power mode:** the slider in the battery popup and under Power & sleep chooses between battery life and speed. A laptop
  remembers one choice for battery and one for when it is plugged in. If the slider is missing, the computer has no service
  for it, or uses TLP or laptop-mode-tools, which labw10 cannot change.
- **Battery saver** turns on by itself at 20%, and off again when you plug in the computer. Meanwhile the most economical
  power mode counts, the screen is 30% darker, nothing moves, and the slideshow and new daily pictures have to wait.
  Notifications still appear.

### Visual effects

This page is behind the tile **Ease of Access**. One switch is for everything that moves and one for all shadows. The boxes
below them turn off single kinds, such as the animations of windows or the shadow under menus. GTK programs and Firefox follow
the switch for animations too. While battery saver is on, nothing moves, whatever you have chosen here.

- The shadow under the mouse pointer is off at first, as in Windows 10. Programs made with Qt 5 and those that use the older
  window system X11 change their pointer only when you start them again.
- Programs that draw their whole window themselves, such as Chrome, can keep a shadow of their own.

### A new picture every day

**Spotlight** on the Background and Lock screen pages gets the picture of the day from Bing or from Wikimedia Commons. It
is off until you choose it, and each page has a source of its own. Then the computer asks that service about once a day, and
keeps the last two pictures in `~/.local/share/labw10/spotlight`. Bing allows its pictures only as a wallpaper. Those of
Wikimedia Commons have free licences. The page names the author of today's picture.

### Users, login and keyboard

The sign-in page shows your own picture if you save one as `~/.face`.

The login screen looks like the desktop of the user who signed in last. For that, the desktop keeps a copy of a few
settings and pictures in `/var/lib/labw10/login`. After adding a user to the computer, run `./install.sh --only login`
once, so that this user gets a folder there too.

The keyboard layout is the one you chose while installing the system. Debian keeps it in `/etc/default/keyboard`, Arch and
openSUSE in `/etc/vconsole.conf`, and Fedora in `/etc/X11/xorg.conf.d/00-keyboard.conf`. On a sharp screen everything is larger
from the first start on. You can change that under Display.

To change key bindings or window behaviour, copy `/opt/labw10/share/labw10/labwc` to `~/.config/labw10/labwc` and edit
the copy. There you can also turn around the direction of scrolling on a touchpad (`naturalScroll` in `rc.xml`).

### Programs that look like modern Windows apps

Most programs look like the classic ones of Windows. These two are laid out like the Settings app, so they get its look
instead:

| Program | What to do |
| --- | --- |
| CachyOS Package Installer | choose **Windows 10** under Settings > Colors |
| Shelly | nothing; Settings > Look & Feel > **Use System Title Bar** also gives it the title bar of labw10 |

### Programs that draw their own title bar

Some programs draw their window buttons themselves. This gives them the ones of labw10:

| Program | What to do |
| --- | --- |
| Firefox | nothing; a new profile gets them with the next sign-in |
| programs of GNOME | nothing |
| Chromium on Debian | nothing in a new profile, otherwise Settings > Appearance > **Use GTK** |
| Chromium elsewhere, Chrome, Edge, Brave and others | Settings > Appearance > **Use GTK** |
| VS Code | the setting `"window.titleBarStyle": "native"` |

If you prefer another look for GTK programs, run `gsettings set org.gnome.desktop.interface gtk-theme Adwaita` and log in
again.

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| Win, Ctrl+Esc | start menu |
| Ctrl+Shift+Esc | Task Manager |
| Win+R | Run |
| Win+S | search |
| Win+A | notifications |
| Win+E | file manager |
| Win+I | Settings |
| Win+P | projector or second screen |
| Win+V | what you [copied](#clipboard) lately |
| Win+D | show the desktop |
| Win+L | lock |
| Win+Left, Win+Right | snap the window to that half |
| Win+Up, Win+Down | maximize or restore, minimize |
| Win+Shift+Left, Win+Shift+Right | move the window to another display |
| Alt+Tab, Alt+F4, Alt+Space | switch, close, system menu |
| Win+Shift+S | [snip](#snips-and-photos) a part of the screen |
| Print | copy the whole screen |
| Alt+Print | copy the active window |
| Win+Print | save the whole screen to `Pictures/Screenshots` |

## Not there yet

- dark mode for programs
- names next to the icons on the taskbar
- searching for files
- a file manager of its own: folders open in PCManFM-Qt, or in the one you have chosen for the system
- switching between keyboard layouts

## How it is built

| Folder | Contents |
| --- | --- |
| `src/shell` | taskbar, start menu, popups, wallpaper, the icons on the desktop |
| `src/files` | copies, moves and deletes files, with all windows that belong to it |
| `src/photos` | Photo Viewer, also for marking and cropping snips |
| `src/thumbnailer` | makes the small previews of pictures, in a program of its own |
| `src/settings` | the Settings app |
| `src/taskmgr` | Task Manager, the Run window, and the small service that reads numbers as root |
| `src/spotlight` | fetches the picture of the day |
| `src/lock` | the login and lock screen, a small program of its own |
| `src/security` | the window that asks for your password, and the small program that waits for such questions |
| `src/style` | the style, colors and icons of Qt 5 and Qt 6 programs |
| `src/common` | what the programs above share, such as the settings file, screens and colors |
| `src/session` | two small helpers: one keeps the desktop from freezing inside VMware, the other lets programs with `sudo` rights open X11 windows |
| `labwc` | build script, small patches, theme and key bindings for labwc |
| `gtk` | the look of GTK 3 and GTK 4 programs, written in CSS |
| `assets` | the script for Windows files, the tool that gives the mouse pointers a shadow, and the font Selawik |
| `scripts` | small helpers for the network and for building labw10 again after updates of Qt, which the installer uses |
| `tests` | small helpers for trying things out |

Most of the labwc patches only add details. The two largest are for the animations of windows and for the shadows and
animations of menus. If a patch does not fit a newer labwc, the build skips it and goes on, and only that part is missing.

## Licence

labw10 is free software under the [GNU General Public License, version 2](LICENSE), or any later version if you prefer.

- The Qt style is based on the Windows style of [Qt](https://www.qt.io), © The Qt Company Ltd. Those files are under
  version 2 or version 3 of the licence, as their first lines say.
- The patches in `labwc/patches` belong to labwc, which is under version 2 only.
- The font Selawik is © Microsoft Corporation, under the [SIL Open Font License](assets/fonts/selawik/LICENSE.txt).
- The files in `protocols` have their own licence at the top.

labw10 is an independent project. It is not made, supported or approved by Microsoft. Windows and Segoe UI are trademarks
of Microsoft. The files that `extract-windows.ps1` collects belong to Microsoft: use them on your own computers and do not
publish them.
