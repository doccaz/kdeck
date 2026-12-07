# Kulanzi: plan

Plasma 6-native control panel, tray daemon and plugin host for the Ulanzi D200 (later D200H/X, Dial, AU05),
aiming at feature parity with Ulanzi Studio on Windows. Stack: C++/Qt6/KF6, same shape and workflow as
kspacemouse (tests first, mutation checks, KCM verified with offscreen screenshots). Name is a placeholder.

## Principles
- Native hidraw over `QSocketNotifier`, no hidapi dependency (as kspacemouse speaks spnav natively).
- Never send an unverified command to the real device. Outbound commands go through a whitelist; each entry
  is verified (disassembly **and** observed behaviour) before it is added. Nothing near firmware update, ever.
- Plugin protocol: implemented from the official Apache-2.0 SDK's documented behaviour (never copy source), checked
  against the bundled plugins. Do not commit Ulanzi binaries, images or firmware.

## Status (2026-12-07)
Phases 0 to 3 are done and verified on a real D200: the core layer, the settings store, the device manager, the
settings service, the D-Bus interface and a running tray daemon (commits 5ab6d50 .. df49eca, 10 test targets,
all mutation-checked). See docs/protocol.md for what is verified on hardware versus reported by third parties.
Next: phase 5 (actions), started 2026-12-07.

## Phases
0. **Repo + findings** (done): `docs/protocol.md`, `tools/extract_installer.py`, udev rule.
1. **Protocol recon** (done enough to build on): framing, brightness 0x000A, small window / keep-alive 0x0006,
   button upload 0x0001, label style 0x000B and key events 0x0101 verified on hardware. Left over: partial update 0x000D,
   keep-alive timeout (10 s works, 40 s does not), device-info trigger (0x0303, replied once), large-cell icon.
2. **Core** `src/core` (done): `D200Frame` codec, `PageZip` builder (continuation-byte workaround), `D200Transport`
   interface, `HidrawTransport` (sysfs discovery, QSocketNotifier), `FakeD200` (tests), `D200Client` (session,
   keep-alive, key events, brightness, upload, replug).
3. **Daemon** `src/daemon` (done, except what is marked open): hotplug by polling (udev later), `D200Client` lifecycle, D-Bus `org.kde.kulanzi`, tray
   (KStatusNotifierItem), page/profile store (JSON v1, atomic save, file watching), per-app profile switching via
   the KWin tracker ported from kspacemouse (open), re-upload of the current page after a replug (done).
   Done: DeckStore/DeckManager/DeckService, D-Bus org.kde.kulanzi.Daemon, tray + notifications, install files.
   Open: enable/test the systemd user unit with systemctl, translation catalogs, tray tooltip details.
4. **Content** `src/deck`: layout model (5x3 + large cell), `.ulanziDeckProfile` import/export, icon pipeline
   (196x196 PNG), pages and folders.
5. **Actions** (in progress): uinput `InputSender` (port from kspacemouse), hotkeys, run command, multi-action, pages,
   long/double-press, sound, system actions. Host-side only: the device's factory keys type macOS-style chords.
6. **Plugin host** `src/plugin`: WebSocket server on 127.0.0.1:3906 (QtWebSockets), plugin launcher (system node/python,
   argv = address port language), manifest loader, property-inspector hosting, built-in plugins reimplemented natively.
   **Validating the host (use the SDK itself):** (a) run the SDK's `demo/` plugins (an HTML one and a Node one with a
   property inspector) against our host as conformance plugins; (b) drive our host with the `common-node` client library
   (the same code real plugins use) in tests; (c) diff our host's message shapes against `UlanziDeckSimulator` (it is
   "reference only", so differences are questions for a live Windows host, not bugs by definition); (d) check every manifest
   in the installer (`System/Plugins`, `Plugins/Uclock`) loads in our manifest loader. No schema or test suite ships with the SDK.
7. **KCM**: live 5x3 grid editor, drag-and-drop actions, icon picker, brightness/label style, profiles, plugin
   manager, device info. Visual checks via offscreen screenshots like kspacemouse's tst_kcmqml.
8. **Packaging**: udev rule, systemd user unit, OBS (openSUSE), REUSE compliance.
9. **Later**: OBS plugin, small-window rendering (stats), firmware info (read-only, never flashing), other models.

## Open questions
- Keep-alive timeout between 10 s and about 40 s (measure by watching the screens revert).
- Does a label style alone restyle an already uploaded page? Does 0x000D update only the given keys?
- What triggers the one-shot 0x0303 device-info reply (seen once; not reproduced after a 90 s idle or after time and mode changes; a longer idle was never tested)?
- How to draw on the large cell (manifest key unknown; clock mode overlays a stored logo).
- Plugin WebSocket details beyond the SDK's client side (what the host sends on `add`, `run`, params); check against
  the bundled plugins and a live exchange.
- Licence: KDE form like kspacemouse (`GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL`).
