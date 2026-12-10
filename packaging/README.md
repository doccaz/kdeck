<!--
SPDX-FileCopyrightText: 2026 KDeck contributors
SPDX-License-Identifier: CC0-1.0
-->
# Packaging

- `kdeck.spec`, `kdeck.changes`: openSUSE and Fedora RPMs. `debian/` (with `debian.tar.xz`, made by `make-debian-tarball.sh`) and `kdeck.dsc`:
  Debian and Ubuntu. `PKGBUILD`: Arch. `_service` is an OBS source service that builds the tarball from a git tag and takes all of these
  from `packaging/` in the same commit. The project is `home:emendonca:kdeck` on build.opensuse.org, with the same repositories as
  kspacemouse (the maintainer line of the Debian and Arch files is GitHub's no-reply address: change it to a real one if you take the
  package over). The Debian tests are not run while building (they need a session bus and a font); the RPM builds run them.
- `check-consistency.sh` (the `packaging_consistency` test) fails when a packaging file does not carry the project version.
- Release checklist: bump `project(... VERSION)` in `CMakeLists.txt` **and** `"Version"` in `src/kcm/kcm_kdeck.json` (CMake refuses to
  configure when they differ), then `revision` in `_service` (the tag that is about to be made, `vX.Y.Z`: the Build Service builds that tag and not `main`, so a rebuild never packages newer code under an old version), the spec, the `.changes` file, `kdeck.dsc`, `PKGBUILD`, `debian/changelog` (and `sh packaging/make-debian-tarball.sh`) and the metainfo `<releases>`; run the tests (`packaging_consistency`
  tells you what you missed); commit; tag `vX.Y.Z`.
- **Notes for a distribution reviewer.** The spec runs the unit tests in `%check` (under `dbus-run-session`, offscreen); the QML tests and
  the checks that read the source tree are left out. `70-ulanzi-d200.rules` tags the deck's hidraw node with `uaccess` and
  `70-kdeck-uinput.rules` tags `/dev/uinput` the same way, so whoever sits at the active seat can open them; the daemon only creates its
  virtual keyboard and mouse the first time a key action fires. The daemon is a systemd **user** unit and is not enabled by the package:
  `systemctl --user enable --now kdeck-daemon`. The licence tag is `GPL-2.0-only OR GPL-3.0-only` (the sources also allow later versions
  the KDE e.V. accepts, which has no distribution tag). OBS Studio control talks plain `ws://` to the address the user enters, with the
  password kept in `~/.config/kdeck/obs.json` (mode 0600).
