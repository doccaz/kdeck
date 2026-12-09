# KDeck
KDeck: a KDE control panel, tray daemon and plugin host for the Ulanzi Stream Deck D200 on Linux. Work in progress.

The name is generic on purpose: other decks can follow. KDeck is an independent project, not affiliated with or endorsed by Ulanzi; "Ulanzi" and "D200" name the hardware it works with.

See [PLAN.md](PLAN.md) and [docs/protocol.md](docs/protocol.md).

Translations: see [docs/translating.md](docs/translating.md).

## Install

From a package (openSUSE and Fedora, see [packaging/](packaging/)), or from source:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && sudo cmake --install build
systemctl --user enable --now kdeck-daemon      # the daemon is a systemd user unit and is not enabled by the package
```

The panel appears in System Settings as **Streamdeck**. Plug the deck in after installing, or run `sudo udevadm control --reload && sudo udevadm trigger`,
so that the udev rules let you open it. Qt WebSockets is a build dependency (`qt6-websockets-devel` on openSUSE).

OBS Studio control (record, stream, scenes, mute, with the state shown on the keys): see [docs/obs.md](docs/obs.md).
