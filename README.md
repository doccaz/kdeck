<p align="center">
  <img src="docs/images/banner.svg" alt="KDeck: your Ulanzi D200 stream deck, at home on KDE Plasma 6" width="100%">
</p>

<p align="center">
  <img alt="status: early (0.0.1)" src="https://img.shields.io/badge/status-early%20(0.0.1)-orange">
  <img alt="KDE Plasma 6" src="https://img.shields.io/badge/KDE%20Plasma-6-1d99f3?logo=kde&logoColor=white">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6-41cd52?logo=qt&logoColor=white">
  <a href="#licence"><img alt="licence" src="https://img.shields.io/badge/licence-GPL--2.0%20%7C%20GPL--3.0%20%28KDE%29-blue"></a>
</p>

<p align="center">
  <b>A System Settings module and a tray daemon for the Ulanzi D200 stream deck on Linux.</b><br>
  Pages of keys with your own pictures, key actions, pages that follow the focused application, and OBS Studio control with the state shown on the keys.
</p>

<p align="center">
  <img src="docs/images/hero.png" alt="The Streamdeck module in System Settings, with the ready-made OBS Replay and clips profile loaded" width="80%">
</p>

> KDeck is an independent project. It is not affiliated with or endorsed by Ulanzi; "Ulanzi" and "D200" name the hardware it works with.

## Why

The D200 is a nice piece of hardware: thirteen keys with small screens, a large cell that can show a clock or the machine's
stats, and a USB interface. On Windows and macOS it is run by Ulanzi's own program. On Linux there was no way to set it up from the desktop, so KDeck talks to
the deck directly (the protocol is written down in [docs/protocol.md](docs/protocol.md), checked against a real device) and puts
the setup where a Plasma user looks for it: a page in System Settings and a tray icon.

> **Status: early (0.0.1).** It is developed and tested on one D200 (firmware 5.3.1): everything below works on that deck and is
> covered by automated tests. Other firmware versions and the D200H and D200X are untested. See the [roadmap](#roadmap).

## What works today

- **A System Settings module, "Streamdeck"**: the deck drawn as it is, pages as tabs, click a key to change what it shows and does,
  drag one onto another to swap them. Changes wait for *Apply*, and a change made behind its back (another window, a script) is
  noticed.
- **Pages, page keys and folders**: next, previous, back, go to a page, open a page as a folder, and a home page that is shown first.
- **Pages that follow the application you are working in**, by application, on KDE Plasma (it watches the focused window through KWin).
- **Your own labels and pictures**: a picture file, or an icon from your desktop's icon theme drawn at upload time. A key can have
  up to eight pictures ("looks"), advanced by pressing it or set by a script, and the large cell can show a clock, the machine's
  stats, or a picture.
- **Key actions**: key combinations, mouse clicks and scrolling, run a command, macros (`ctrl+a; wait 100; click left`), typed text,
  open a web address or a file, start an application, show a notification, and the OBS actions below. A key can mean three things:
  pressed, held, or pressed twice.
- **OBS Studio control**: record, stream, virtual camera, replay buffer, save the replay, Studio Mode and its transition, scenes,
  the preview scene, transitions, scene collections, profiles, source visibility, mute, and a screenshot of the live scene. A key
  shows what OBS is doing (recording, live, muted, ...) and follows OBS even when you change things in OBS itself. The key editor
  offers the scenes, inputs and sources OBS actually has to choose from. See [docs/obs.md](docs/obs.md).
- **Ready-made profiles** to start from: everyday KDE apps and browsers (it starts on a Home page with a key for each group and one that
  opens the notification test as a folder with a Back key; every page has a Home key), a notification test, and four for OBS (record and stream, Studio Mode, replay and clips, collections and
  sources). Profiles made with Ulanzi's own software can be imported.
- **Press feedback** on the keys, a tray icon that says what the deck is doing, and desktop notifications when an action fails
  and why.
- **Translated**: English and Brazilian Portuguese; a new language is one `.po` file ([docs/translating.md](docs/translating.md)).

<p align="center">
  <img src="docs/images/key-editor.png" alt="The key editor: the looks of a key, its label and picture, the action and, for OBS, a list of the inputs OBS has" width="80%">
</p>

## Install

### From a package

`packaging/` holds the openSUSE and Fedora spec (`kdeck.spec`, `kdeck.changes`). No repository is published yet, so build it
yourself: `git archive --prefix=kdeck-0.0.1/ -o ~/rpmbuild/SOURCES/kdeck-0.0.1.tar.gz HEAD && rpmbuild -ba packaging/kdeck.spec`.
The daemon is a systemd **user** unit and is not enabled by the package.

### From source

You need Qt 6.6 or newer (Core, DBus, Gui, Widgets, Qml, Quick, QuickControls2, WebSockets), KDE Frameworks 6 (CoreAddons, DBusAddons,
I18n, KCMUtils, Kirigami, Notifications, StatusNotifierItem), extra-cmake-modules, zlib and a C++ compiler. Then:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && sudo cmake --install build
systemctl --user enable --now kdeck-daemon
```

Open **System Settings ▸ Streamdeck**. Plug the deck in after installing, or run
`sudo udevadm control --reload && sudo udevadm trigger`, so that the udev rules let you open it (`70-ulanzi-d200.rules` gives the
person at the seat access to the deck, `70-kdeck-uinput.rules` to `/dev/uinput`, which key actions use to type and click; the daemon
creates its virtual keyboard and mouse only the first time a key action fires).

To try it without installing: `cmake --build build`, then `build/bin/kdeck-daemon` and
`QT_PLUGIN_PATH=$PWD/build/bin kcmshell6 kcm_kdeck`. `ctest` in the build folder runs the tests (about forty programs: the
protocol, the daemon, the actions, OBS against a stand-in server, the panel's QML, the packaging).

## OBS Studio

KDeck uses OBS's own WebSocket server (built into OBS 28 and later; nothing to install). In OBS, *Tools ▸ WebSocket Server
Settings*, enable it; then enter the address and password on the module's **Settings** tab. The password is kept in
`~/.config/kdeck/obs.json`, readable by you only, and never in the profile file, which is shown over D-Bus and exported in
profiles. The full guide, with every action and how the keys show state, is [docs/obs.md](docs/obs.md).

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
- reading the firmware version (read-only: KDeck will never flash a deck), the sleep timeout, and other models of the same family;
- packages on the openSUSE Build Service, and for Debian and Arch.

## Contributing

Bug reports and pull requests are welcome. Please run `ctest` before sending a change, add a test with it, and keep the text of
the interface translatable (`i18n()`); the `catalogues_complete` test fails until the Portuguese catalogue has the new text too.
Reports that include the output of `kdeck-daemon` and the deck's USB id (`lsusb`: it should be `2207:0019`) are the most useful.

## Licence

`GPL-2.0-only OR GPL-3.0-only` (the sources also allow the later versions that the KDE e.V. accepts). Small files such as the udev
rules, the metadata and the build files are under BSD-3-Clause or CC0-1.0. Every file's licence is stated by an SPDX header or by
[REUSE.toml](REUSE.toml), and the texts are in [LICENSES/](LICENSES/).
