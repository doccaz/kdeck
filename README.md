<p align="center">
  <img src="docs/images/banner.svg" alt="KDeck: your Ulanzi D200 stream deck, at home on KDE Plasma 6" width="100%">
</p>

<p align="center">
  <a href="https://github.com/doccaz/kdeck/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/doccaz/kdeck?include_prereleases&sort=semver"></a>
  <a href="https://github.com/doccaz/kdeck/commits/main"><img alt="Last commit" src="https://img.shields.io/github/last-commit/doccaz/kdeck"></a>
  <img alt="status: early" src="https://img.shields.io/badge/status-early%20(0.9.1)-orange">
  <img alt="KDE Plasma 6" src="https://img.shields.io/badge/KDE%20Plasma-6-1d99f3?logo=kde&logoColor=white">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6-41cd52?logo=qt&logoColor=white">
  <a href="#licence"><img alt="licence" src="https://img.shields.io/badge/licence-GPL--2.0%20%7C%20GPL--3.0%20%28KDE%29-blue"></a>
  <a href="https://build.opensuse.org/package/show/home:emendonca:kdeck/kdeck"><img alt="OBS build status" src="https://build.opensuse.org/projects/home:emendonca:kdeck/packages/kdeck/badge.svg?type=default"></a>
</p>

<p align="center">
  <b>A System Settings module and a tray daemon for the Ulanzi D200 stream deck on Linux.</b><br>
  Pages of keys with your own pictures, key actions, pages that follow the focused application, and OBS Studio control with the state shown on the keys.
</p>

<p align="center">
  <img src="docs/images/hero.png" alt="The Streamdeck module in System Settings, showing the Home page of the Everyday profile" width="80%">
</p>

> KDeck is an independent project. It is not affiliated with or endorsed by Ulanzi; "Ulanzi" and "D200" name the hardware it works with.

## Why

The D200 is a nice piece of hardware: thirteen keys with small screens, a large cell that can show a clock or the machine's
stats, and a USB interface. On Windows and macOS it is run by Ulanzi's own program. On Linux there was no way to set it up from the
desktop, so KDeck talks to the deck directly (the protocol is written down in [docs/protocol.md](docs/protocol.md), checked against a
real device) and puts the setup where a Plasma user looks for it: a page in System Settings and a tray icon.

> **Status: early (0.9.1).** It is developed and tested on one D200 (firmware 5.3.1): everything below works on that deck and is
> covered by automated tests. Other firmware versions and the D200H and D200X are untested. See the [roadmap](#roadmap).

## What works today

- **A System Settings module, "Streamdeck"**: the deck drawn as it is, pages as tabs, click a key to change what it shows and does,
  drag one onto another to swap them. Changes wait for *Apply*, and a change made behind its back (another window, a script) is
  noticed.
- **Pages, page keys and folders**: next, previous, back, go to a page, open a page as a folder, and a home page that is shown first.
- **Pages that follow the application you are working in**, by application, on KDE Plasma (it watches the focused window through KWin).
- **Your own labels and pictures**: a picture file, or an icon from your desktop's icon theme drawn at upload time. A key can have
  up to eight pictures ("looks"), advanced by pressing it or set by a script, a look can carry a **badge** (a coloured strip with
  REC, LIVE, PVW, ON, IN USE, MUTED or REPLAY) that may flash, and the large cell can show a clock, the machine's stats, or a picture.
- **Key actions**: key combinations, mouse clicks and scrolling, run a command, macros (`ctrl+a; wait 100; click left`), typed text,
  open a web address or a file, start an application, show a notification, mute the system's microphone or speakers (with the muted
  state shown on the key), and the OBS actions below. A key can mean three things: pressed, held, or pressed twice. A ready-made
  **Meetings** profile has the mute keys and the shortcuts of Google Meet, Microsoft Teams and Slack, on pages that come up by themselves
  when that call's window has the focus: [docs/meetings.md](docs/meetings.md). The icons it uses (and the marks of OBS Studio, Google Meet, Microsoft
  Teams and Slack) are described in [docs/icons.md](docs/icons.md).
- **OBS Studio control**: record, stream, virtual camera, replay buffer, save the replay, Studio Mode and its transition, scenes,
  the preview scene, transitions, scene collections, profiles, source visibility, mute, and a screenshot of the live scene. A key
  shows what OBS is doing (recording, live, muted, ...) and follows OBS even when you change things in OBS itself. The key editor
  offers the scenes, inputs and sources OBS actually has to choose from. See [docs/obs.md](docs/obs.md).
- **Ready-made profiles** to start from: everyday KDE apps and browsers (it starts on a Home page with a key for each group and one that
  opens the notification test as a folder with a Back key; every page has a Home key), a notification test, and four for OBS (record and
  stream, Studio Mode, replay and clips, collections and sources). *Load* replaces your pages with one; *Add pages* puts its pages after your
  own and leaves everything else as it is (and, if you tick the box, adds a key for them on the page shown first). Profiles made with Ulanzi's own software can be imported.
- **Dark while the screen is locked**: the deck turns off with the lock screen (a setting, on by default), and its keys do nothing
  until you unlock.
- **Press feedback** on the keys, a tray icon that says what the deck is doing, and desktop notifications when an action fails
  and why.
- **Translated**: English and Brazilian Portuguese; a new language is one `.po` file ([docs/translating.md](docs/translating.md)).

## A look around

**The deck, key by key.** Choose a ready-made profile or start from nothing; here the OBS profile for replays and clips, with the
microphone key selected:

<p align="center">
  <img src="docs/images/obs.png" alt="The OBS Replay and clips profile on the Deck tab" width="80%">
</p>

**The key editor.** Each key has up to eight looks, three ways of pressing it, and an action. For OBS the editor lists what OBS has, in
OBS's own order, instead of asking you to type a name exactly:

<p align="center">
  <img src="docs/images/key-editor.png" alt="The key editor: the looks of a key, its label and picture, the action and a list of the inputs OBS has" width="80%">
</p>

**Pages that follow the application.** Show the Browser page when Chrome or Firefox is in front, the Edit page for Kdenlive, and
go back to the page you chose when no rule fits:

<p align="center">
  <img src="docs/images/apps.png" alt="The Applications tab with three rules" width="80%">
</p>

**OBS Studio.** Enter the address and password of OBS's WebSocket server once; the status says whether KDeck is connected:

<p align="center">
  <img src="docs/images/settings-obs.png" alt="The OBS Studio section of the Settings tab, connected" width="80%">
</p>

## Installing from the build service

Packages are built on the [openSUSE Build Service](https://build.opensuse.org/project/show/home:emendonca:kdeck)
(project `home:emendonca:kdeck`) for **openSUSE Tumbleweed, Slowroll and Leap 16.0 and 16.1, Fedora 43 and 44, Debian 13, Ubuntu 25.10
and 26.04, and Arch**. Pick your system, paste the block, then follow [After installing](#after-installing). The
repositories are signed with the project key, fingerprint `7F0B E066 4FD8 9DC8 70EC 7D43 8E95 5315 2D76 C052`.

The Debian, Ubuntu and Arch packages build cleanly but have not been tried on those systems yet; reports are welcome.

### openSUSE Tumbleweed

```bash
sudo zypper addrepo --refresh https://download.opensuse.org/repositories/home:/emendonca:/kdeck/openSUSE_Tumbleweed/home:emendonca:kdeck.repo
sudo zypper --gpg-auto-import-keys refresh
sudo zypper install kdeck
```

### openSUSE Leap 16.0

```bash
sudo zypper addrepo --refresh https://download.opensuse.org/repositories/home:/emendonca:/kdeck/openSUSE_Leap_16.0/home:emendonca:kdeck.repo
sudo zypper --gpg-auto-import-keys refresh
sudo zypper install kdeck
```

### Fedora 43 or 44

```bash
# use Fedora_43 instead of Fedora_44 on Fedora 43
sudo dnf config-manager addrepo --from-repofile=https://download.opensuse.org/repositories/home:/emendonca:/kdeck/Fedora_44/home:emendonca:kdeck.repo
sudo dnf install kdeck
```

### Debian 13

```bash
REPO=https://download.opensuse.org/repositories/home:/emendonca:/kdeck/Debian_13
curl -fsSL $REPO/Release.key | gpg --dearmor | sudo tee /etc/apt/trusted.gpg.d/home_emendonca_kdeck.gpg >/dev/null
echo "deb $REPO/ /" | sudo tee /etc/apt/sources.list.d/home_emendonca_kdeck.list
sudo apt update
sudo apt install kdeck
```

### Ubuntu 25.10 or 26.04

```bash
# use xUbuntu_26.04 instead of xUbuntu_25.10 on Ubuntu 26.04
REPO=https://download.opensuse.org/repositories/home:/emendonca:/kdeck/xUbuntu_25.10
curl -fsSL $REPO/Release.key | gpg --dearmor | sudo tee /etc/apt/trusted.gpg.d/home_emendonca_kdeck.gpg >/dev/null
echo "deb $REPO/ /" | sudo tee /etc/apt/sources.list.d/home_emendonca_kdeck.list
sudo apt update
sudo apt install kdeck
```

### Arch Linux

```bash
curl -fsSL https://download.opensuse.org/repositories/home:/emendonca:/kdeck/Arch_Extra/x86_64/home_emendonca_kdeck_Arch_Extra.key | sudo pacman-key --add -
sudo pacman-key --lsign-key 7F0BE0664FD89DC870EC7D438E9553152D76C052
printf '\n[home_emendonca_kdeck_Arch_Extra]\nServer = https://download.opensuse.org/repositories/home:/emendonca:/kdeck/Arch_Extra/$arch\n' | sudo tee -a /etc/pacman.conf >/dev/null
sudo pacman -Sy kdeck
```

### After installing

```bash
# 1. Let the logged-in user open the deck and create the virtual keyboard and mouse that key actions use
sudo udevadm control --reload && sudo udevadm trigger

# 2. The tray daemon, for your user (it then starts with every graphical session)
systemctl --user enable --now kdeck-daemon.service

# 3. Open the settings: System Settings > Streamdeck, or
kcmshell6 kcm_kdeck
```

Plug the deck in after installing (or unplug and plug it again) so that the udev rule applies. If System Settings does not list the
**Streamdeck** page yet, restart it (`kquitapp6 systemsettings`, then start it again). If key actions say they cannot send input, log
out and in once so the udev rule's access applies to your session. The daemon creates its virtual keyboard and mouse only the first
time a key action fires.

### Updating and removing

Updates arrive with your normal system updates. To remove KDeck and its repository:

```bash
# openSUSE
sudo zypper remove kdeck && sudo zypper removerepo home_emendonca_kdeck
# Fedora
sudo dnf remove kdeck && sudo rm /etc/yum.repos.d/*emendonca*kdeck*.repo
# Debian and Ubuntu
sudo apt remove kdeck && sudo rm /etc/apt/sources.list.d/home_emendonca_kdeck.list /etc/apt/trusted.gpg.d/home_emendonca_kdeck.gpg
# Arch: delete the [home_emendonca_kdeck_Arch_Extra] block from /etc/pacman.conf, then
sudo pacman -R kdeck
```

## Building from source

You need Qt 6.6 or newer (Core, DBus, Gui, Widgets, Qml, Quick, QuickControls2, WebSockets), KDE Frameworks 6 (CoreAddons, DBusAddons,
I18n, KCMUtils, Kirigami, Notifications, StatusNotifierItem), extra-cmake-modules, zlib and a C++ compiler. Then:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && sudo cmake --install build
```

and follow [After installing](#after-installing). `packaging/` has the RPM spec, the Debian files and the PKGBUILD, if you would rather
build a package yourself.

To try it without installing: `cmake --build build`, then `build/bin/kdeck-daemon` and
`QT_PLUGIN_PATH=$PWD/build/bin kcmshell6 kcm_kdeck`. `ctest` in the build folder runs the tests (about forty programs: the
protocol, the daemon, the actions, OBS against a stand-in server, the panel's QML, the packaging).

## OBS Studio

KDeck uses OBS's own WebSocket server (built into OBS 28 and later; nothing to install). In OBS, *Tools ▸ WebSocket Server
Settings*, enable it; then enter the address and password on the module's **Settings** tab. The password is kept in
`~/.config/kdeck/obs.json`, readable by you only, and never in the profile file, which is shown over D-Bus and exported in
profiles. The full guide, with every action and how the keys show state, is [docs/obs.md](docs/obs.md).

The profile a new installation starts with does not control OBS, so KDeck does not look for OBS on a machine that does not use it:
load one of the OBS profiles from the *Ready-made profile* list, or give a key an OBS action, and it connects.

## How it fits together

```
 System Settings module  ──D-Bus──▶  kdeck-daemon (tray)  ──hidraw──▶  Ulanzi D200
 (QML, Kirigami; edits a             ├─ pages, looks, per-app pages     │
  working copy, Apply sends it)      ├─ actions ──uinput──▶ keyboard and mouse
                                     └─ OBS ──WebSocket──▶ OBS Studio
```

The profile is one JSON file, `~/.config/kdeck/deck.json`, written atomically and strictly validated. The daemon sends the deck
only the keys that changed, spaced to what the firmware has been measured to accept. See [docs/protocol.md](docs/protocol.md) for
the device protocol and what is verified and what is not, and [PLAN.md](PLAN.md) for the design notes.

## Roadmap

Not built yet, roughly in order of how likely they are:

- OBS actions as steps of a macro, a program/preview target on the scene key, and keys generated from OBS's scene list;
- a host for Ulanzi's own plugins (`ws://127.0.0.1:3906`), only if a real plugin turns out to be wanted;
- reading the firmware version (read-only: KDeck will never flash a deck), an idle timeout of its own, and other models of the same family.

## Contributing

Bug reports and pull requests are welcome. Please run `ctest` before sending a change, add a test with it, and keep the text of
the interface translatable (`i18n()`); the `catalogues_complete` test fails until the Brazilian Portuguese (pt-BR) catalogue has the new text too.
Reports that include the output of `kdeck-daemon` and the deck's USB id (`lsusb`: it should be `2207:0019`) are the most useful.
See [CHANGELOG.md](CHANGELOG.md) for what changed in each release.

## Licence

`GPL-2.0-only OR GPL-3.0-only` (the sources also allow the later versions that the KDE e.V. accepts). Small files such as the udev
rules, the metadata and the build files are under BSD-3-Clause or CC0-1.0. Every file's licence is stated by an SPDX header or by
[REUSE.toml](REUSE.toml), and the texts are in [LICENSES/](LICENSES/). The key glyphs are Google's Material Symbols (Apache-2.0). The logos of OBS Studio,
Google Meet, Microsoft Teams and Slack are **trademarks of their owners**, included only to identify those programs and not under the licence of the code
([docs/icons.md](docs/icons.md)).
