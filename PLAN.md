# KDeck: plan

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
The core, the daemon, key actions, pages (model, navigation, D-Bus), the control panel with editing, the presets, the built-in
Notify action and the large cell (black picture instead of the logo, analog and digital clocks, stats, a custom picture and caption,
host-painted key labels with an inset, drag to swap keys) are built; the daemon and panel were run live against a real D200 and
confirmed by the user at each step. 25 test targets, mutation-checked as they were written (survivors judged equivalent or
defensive, noted in CLAUDE.md). Checked 2026-12-07 after the user's last three commits (6f2b1ec, b650fc8, 14b15d9): the tree
builds and all 25 targets pass. Two `tst_deckmanager` assertions that predated the painted key labels were updated (they now count
messages, not reports, and expect a picture per labelled key); no product change. See docs/protocol.md
for what is verified on hardware versus reported by third parties.
Environment notes: `notify-send` is not installed here (a Run action of it reports through D-Bus `ActionsError`);
KNotification events stay silent until `kdeck.notifyrc` is installed, so build-tree runs use `kdialog --passivepopup`
for visible feedback. The F24 key tap was not observed by any application (key delivery is covered by tests only).
Loose ends done 2026-12-07: systemd unit verified, tray tooltip shows the page, built-in Notify action, presets (everyday + notification test, first-run default, Load preset in the panel). Presets carry theme icons and the chooser is on the first tab. Large cell: the deck's logo is replaced by a plain black picture (verified on the device), the time is the default, with Nothing / Time / Stats selectable. A custom large-cell picture is a possible later feature. Still open: long/double press, translations scaffolding, keep-alive timeout.
Next: `.ulanziProfile` import, per-app profiles, the plugin host, packaging (install the KCM, notifyrc, presets, systemd unit).

## Phases
0. **Repo + findings** (done): `docs/protocol.md`, `tools/extract_installer.py`, udev rule.
1. **Protocol recon** (done enough to build on): framing, brightness 0x000A, small window / keep-alive 0x0006,
   button upload 0x0001, label style 0x000B and key events 0x0101 verified on hardware. Left over: partial update 0x000D,
   keep-alive timeout (10 s works, 40 s does not), device-info trigger (0x0303, replied once), large-cell icon.
2. **Core** `src/core` (done): `D200Frame` codec, `PageZip` builder (continuation-byte workaround), `D200Transport`
   interface, `HidrawTransport` (sysfs discovery, QSocketNotifier), `FakeD200` (tests), `D200Client` (session,
   keep-alive, key events, brightness, upload, replug).
3. **Daemon** `src/daemon` (done, except what is marked open): hotplug by polling (udev later), `D200Client` lifecycle, D-Bus `org.kde.kdeck`, tray
   (KStatusNotifierItem), page/profile store (JSON v1, atomic save, file watching), per-app profile switching via
   the KWin tracker ported from kspacemouse (open), re-upload of the current page after a replug (done).
   Done: DeckStore/DeckManager/DeckService, D-Bus org.kde.kdeck.Daemon, tray + notifications, install files.
   Open: enable/test the systemd user unit with systemctl, translation catalogs, tray tooltip details.
4. **Content / pages** (mostly done; verified live): deck.json v2 (`src/store`: DeckProfile, pages with generated ids, navigation
   actions next/prev/back/goto/folder, optional wrap, v1 files still load), Navigator (runtime page + folder stack), service /
   action / D-Bus wiring (Profile, CurrentPage, SetProfile, GoToPage, Navigate), blank keys on every upload (uploads merge on the
   device), icon pipeline (`IconStore`: any picture -> 196x196 PNG). Open: `.ulanziProfile` import/export (format documented
   below), a page-switch transition (several uploads per switch, slow: not planned).
5. **Actions** (done: keys, click, scroll, run, macro; open: hotkeys beyond keys, long/double-press, sound, system actions): uinput `InputSender` (port from kspacemouse), hotkeys, run command, multi-action, pages,
   long/double-press, sound, system actions. Host-side only: the device's factory keys type macOS-style chords.
6. **Plugin host** `src/plugin`: WebSocket server on 127.0.0.1:3906 (QtWebSockets), plugin launcher (system node/python,
   argv = address port language), manifest loader, property-inspector hosting, built-in plugins reimplemented natively.
   **Validating the host (use the SDK itself):** (a) run the SDK's `demo/` plugins (an HTML one and a Node one with a
   property inspector) against our host as conformance plugins; (b) drive our host with the `common-node` client library
   (the same code real plugins use) in tests; (c) diff our host's message shapes against `UlanziDeckSimulator` (it is
   "reference only", so differences are questions for a live Windows host, not bugs by definition); (d) check every manifest
   in the installer (`System/Plugins`, `Plugins/Uclock`) loads in our manifest loader. No schema or test suite ships with the SDK.
7. **KCM** `src/kcm` + `src/model` (in progress): K1 model layer (ProfileEditor, DaemonLink, IconStore) done; K2 plugin, banners,
   page selector, deck grid done; K3 editing done (key editor: label, picture, action kinds with validation; pages: add, rename,
   start, move, delete with confirmation; settings: brightness, wrap, label font/size/weight/colour/titles; Apply sends the
   profile to the daemon); K4 live run + tray "Configure..." entry done (user-confirmed 2026-12-07). Later: drag-and-drop, profiles per application,
   plugin manager, device info. Visual checks via offscreen screenshots (tst_kcmqml, KDECK_SCREENSHOT_DIR).
8. **Packaging**: udev rule, systemd user unit, OBS (openSUSE), REUSE compliance.
9. **Later**: OBS plugin, small-window rendering (stats), firmware info (read-only, never flashing), other models.

## Page model (design, 2026-12-07)
Source: the profiles bundled in the installer (`*.ulanziProfile`, zip). A profile = top `manifest.json`
`{Name, Icon, Device{Model,UUID}, Pages{Current, Pages[uuid...]}, Version 2}` plus `Profiles/<uuid>/manifest.json` per page
(`Controllers[0].Actions{"col_row": {Action, ActionID, ActionParam, Name, State, ViewParam[{Icon,IconDef,Text}], LinkedTitle}}`,
`Images/`, `Files/`). Navigation actions: `com.ulanzi.ulanzideck.page.next|prev|back` (no params) and `page.folder`
(`ActionParam.ProfileUUID` = a page uuid). Other action ids seen: system.website (Url), system.hotkey (Hotkey), system.text (Text),
system.open (Path), system.multimedia, keylogic.trigger and popkey.pop (nested Actions). Most bundled profiles target knob devices.
Decisions: (1) every content upload addresses all 13 keys, empty keys as blanks (done, below); (2) the current page / folder
stack is runtime state in the daemon, never written to deck.json (avoids a save + watcher + re-apply per press); (3) navigation
actions are handled by the daemon, not by InputSender; (4) deck.json v2 = `pages[]` with ids, v1 (`page`) still loads as one page;
(5) the manager and engine keep seeing one effective page, so navigation does not touch them.
Steps 1-3 of deck.json v2 done (model, navigator + wrap, service/actions/D-Bus wiring; verified on the device with next/prev/folder/back keys):  `DeckProfile` + `parseProfile/serializeProfile` + `NavAction` (see CLAUDE.md); not wired into the service yet.
Done: blank keys. `DeckStore::toPageKeys` always returns the 13 keys in index order, keys that show nothing are a black 196x196 PNG with
no text (a shared zip entry), `hasVisibleContent()` decides whether a page is uploaded at all (a page that never showed anything is
left alone so the factory theme survives; emptying a page that did show something uploads blanks). Verified on hardware (2026-12-07): with A and B shown, removing B from the config made that key go black while A stayed, so the black
PNG blank replaces a picture. Not tested: whether an entry with empty Text and no Icon would clear a key by itself (cheaper). One earlier run
(old daemon killed and the new one started in the same command) showed A but never B; it did not reproduce when run step by step, cause unknown
(possibly a race with the old daemon releasing the device).

## Not built yet, in the order worth doing (2026-12-07)

Studio features and USB commands that KDeck does not use. Ranked for this D200, not for a full Studio clone. Anything outbound that is not already verified stays off the device until it is tried on purpose. Digital clock modes 200–203 are already sent; they are unverified on firmware 5.3.1, not missing.

1. **Partial page update `0x000D`: verified (2026-12-07) and in use.** `DeckManager` keeps what the deck shows per key (`m_shown`): connect, replug, `applyNow`, a label-style change and any failed upload send everything with `0x0001`; every other change sends only the keys whose text or picture differ, with `0x000D`, and nothing at all when no picture differs. Checked live on the deck: page switches are correct, no flicker, slightly faster.
2. **Per-application pages: built and checked live (2026-12-07).** The unit is a page, not a separate profile: `deck.json` gets an optional `apps` list (`{"app": desktop file or window class, "title": part of the title, "page": id}`, first match wins, at most 64). `DeckService::windowChanged` (debounced 150 ms) goes to the matching rule's page; when no rule fits any more it goes back to the page the person had chosen; only a change of the matching rule acts, so titles that change inside one app do not undo a page picked by hand; empty windows and the shell, krunner and our own panel are ignored. A KWin script (`data/kdeck-tracker.js`, loaded through KWin's scripting D-Bus API as in kspacemouse) reports the focused window to `ActiveWindowChanged`; it is loaded **only while the profile has a rule**. Deleting a page drops its rules; loading a preset drops all rules. **Live:** with Dolphin and Konsole rules on a temporary profile, the script reported the real focused window at once, and Konsole, Dolphin, Konsole, a browser (no rule: back to the start page), Konsole switched the deck correctly; quitting the daemon unloaded the script. **Panel editor (built 2026-12-08, tests only, not yet looked at on the real panel):** an "Applications" tab with the list of rules (application, title contains, page, up/down, remove), "Add a rule…" and a chooser over the installed applications (`AppCatalog` reads the .desktop files; search by name or id; or use a typed id).
3. **Import a `.ulanziDeckProfile`: built and checked live (2026-12-08).** Live: the bundled Default Profile imported on a temporary config (6 pages, 70 keys), applied to the deck, pictures and labels right, folders and Back work, volume up changes the volume, a website key opens the browser. `StudioImport` (src/model) reads the export in memory with a hardened `ZipReader` (src/core) and returns pages, labels, pictures and the actions KDeck has: website keys become `xdg-open <address>` (http, https, mailto only, never a shell), hotkeys and media keys become key combinations (Windows and Chinese key names understood), page next/prev/back/folder become navigation. Text keys become a Text action (the file's "press Enter afterwards" is never imported and a text with a line break is left without an action, for safety). Everything else (open a Windows program, plugins) keeps its label and picture but has no action, and the panel says how many. The panel's "Import from Ulanzi Studio…" (Deck tab) makes it an unsaved edit like loading a preset (Reset undoes it); the user's look is kept and the per-application rules are dropped. D200-family files only (the samples all say `D200H`). Folder pages come after the normal pages, so Next/Prev will walk into them: a `folder` flag on a page that makes Next/Prev skip it is the open question. Export is not built.
4. **OBS, as a native KDeck section, talking to OBS's own WebSocket.** OBS Studio 28+ serves obs-websocket v5 on `ws://localhost:4455` (Tools → WebSocket Server Settings), including on Linux. The daemon keeps one connection (host, port, password) and keys call it: switch scene, start/stop recording, start/stop streaming, virtual camera, Studio Mode. Events from OBS repaint the key (recording on/off, which scene is live). This is the Ulanzi store plugin "OBSWeb" (1.1.2, Windows and Mac, D200/D200H/D200X) without that plugin. Do not import OBSWeb: it speaks the Ulanzi plugin protocol to Ulanzi Studio, which we do not host, and the package is not a Linux app. A later plugin host would still not be a reason to run it.
   **Ideas from Ulanzi's own quick-start video for its OBS plugin** (https://www.ulanzistudio.com/deck/quick-start/obs-plugin, 30 s, watched 2026-12-08; the page is the MP4 itself):
   - Their plugin installs into OBS (a "Ulanzi Stream Deck" entry under OBS's Tools menu, tested with OBS 30.0.2). The same Tools menu has **WebSocket Server Settings**, which is what we use instead: no plugin to install, the user only enables the server (port 4455, optional password).
   - Their action list for OBS: **Record, Stream, Virtual Camera, Replay Buffer, Save Replay Buffer, Studio Mode, Transition, Scene Transition, Screenshot, Scene Collection, Profile, Scene, Source Visibility.** A good checklist for our action kinds (all exist in obs-websocket v5).
   - The **Scene** action has a title, a scene picker filled from OBS and a "target" (program or preview output, for Studio Mode). Our pickers should also be filled from OBS (`GetSceneList`, `GetSceneItemList`) instead of typed names, with a connection test button.
   - **Feedback on the keys:** the key of the current scene is highlighted and the record key changes while recording. That is the state-dependent picture idea (#20): obs-websocket events (`CurrentProgramSceneChanged`, `RecordStateChanged`, `StreamStateChanged`, ...) repaint the key. Our measured limit (docs/protocol.md) makes this cheap.
   - Their tab bar names **"Multi-action"** (several actions on one key): we already have macros, and OBS actions should be usable as macro steps.
   - Their marketplace also lists plugins for Streamlabs Desktop, TikTok Live Studio and Twitch: later candidates once a plugin host exists.
   - A ready-made **OBS preset** to ship: Record, Stream, Virtual Camera, one key per scene (generated from OBS's scene list when connected), mute and unmute the microphone.
5. **Long press, then double press.** Host-side. Studio treats a hold of about 600 ms as a long press. No new USB command. A second action on the same key.
6. **A few more built-in actions: send text is built and checked live (2026-12-08); open a URL and open a file are not.** `Action::Text`: the text is pasted through Klipper's clipboard (`org.kde.klipper /klipper`, probed live: `setClipboardContents` becomes the Wayland clipboard that other programs paste from), because key codes cannot give emoji or survive the user's dead-key layout. Sequence in `ActionEngine`: save the clipboard, set the text, wait, press the paste shortcut (default ctrl+v, per key ctrl+shift+v for terminals or shift+insert), optionally Enter, wait, put the clipboard back only if it still holds our text. One text at a time (three may wait), every clipboard call has a timeout, answers for a step or run that is gone are ignored, an engine destroyed mid-way puts the clipboard back. The text may hold any character except control characters, broken surrogates and bidirectional overrides, up to 2000 characters. Limits to state: Klipper only round-trips text (a copied picture is lost), its history shows the text, and the paste shortcut is sent as evdev codes (a Dvorak or AZERTY layout would need shift+insert). Live check (Kate, Konsole, a browser box; a temporary config; the real deck.json untouched): every key worked, including the 629-character text, a three-line text, the emoji and Chinese sample, Enter after the text, the terminal shortcut, and the clipboard put back each time. The waits (60 ms before the paste, 300 ms after it) were enough there; a very slow target might need longer, so they are one struct (`TextTimings`). Open a URL and open a file can reuse the same pattern (xdg-open, no shell).
   **Open a web address or a file and start an application are built and checked live (2026-12-08).** `Action::Open`: a web address (http, https or mailto, the same rule the importer used) or a file or folder (an absolute path or one starting with `~/`; never a bare word, so a target cannot be taken for an option), handed to `xdg-open` as one argument, `~` expanded when the key is pressed. `Action::Launch`: an installed application by desktop id, started with `gio launch <desktop file>` and `gtk-launch <id>` as the fallback. The daemon (`DesktopApps::fileForId`, in kdeck_actions) and the panel (`AppCatalog`) share one rule for which file an id means (earlier folder wins, `kde/tool.desktop` is `kde-tool`). The Studio import now makes website keys `Open` actions and maps "open a program" keys to installed applications through a table of well-known Windows names (`chrome` -> `google-chrome`, `calc` -> `org.kde.kcalc`, ...), falling back to an exact name only when it matches exactly one application; it never creates a file-opening action and never passes arguments. The panel has "Open a web address or a file" (with a file chooser) and "Start an application" (a list of the installed ones). Live (temporary config, real deck.json untouched): a web address, a folder, a text file, `~`, KCalc and htop (an application that needs a terminal: `gio launch` opened it in Konsole) all worked; a missing application did nothing and recorded `... is not installed` as the actions error, but showed no notification because the build-tree daemon has no `kdeck.notifyrc` (KNotification drops events of a program it has no file for; a packaged install ships it). The Default Profile imported through the panel started Edge, Chrome, KCalc, Kate and System Monitor from its Apps folder; the "Ulanzi Studio" key did nothing, as designed; Firefox was slow only because Firefox is slow to start (the deck does not wait for it).
7. **Several pictures on one key.** Studio's `State` and extra `ViewParam` entries. The host would swap the picture when the key is pressed (mute on/off, and the like). OBS state icons need the same idea.
7b. **Press feedback and animations (measured, not built).** The deck redraws a key in ~35 ms at most and takes ~28 single-key updates per second without loss (see docs/protocol.md); a held key's smaller look is the physical cap, so any feedback has to be drawn by the host. Design from the numbers: (1) a press flash or highlight, drawn on key down and restored on key up (two small updates); (2) a short transition when a folder or page opens (a wipe of columns, ~120 ms steps, or a fade); (3) toggle pictures (mute, OBS recording) share the same machinery and are task #20; (4) animated pictures on keys. An animation runner in the daemon must pace its own frames, cap at about 20 per second, drop frames when behind and never block the daemon's thread in a 35 ms write (write from a worker, or coalesce). Settings: per-profile on/off and speed, because a flash on every press may not suit everyone. First step: press flash, then page transition.
8. **Plugin host** on `ws://127.0.0.1:3906` (phase 6). Launch a Node or HTML plugin, property inspector, `keydown`/`keyup`, `setImage`/`setTitle`/`setState`. Largest missing piece of Studio, and the one to build only when a real plugin is wanted. Not a shortcut for OBS. Dial messages (`dialdown`/`dialup`/`dialrotate`) are for other models; this D200 has no dial.
9. **Sleep timeout.** The disassembly's base-info reply carries a sleep time. Useful once the request and the set command are known. Do not invent the bytes.
10. **Ask for base info (`0x0003`, reply around `0x?003`).** Brightness and sleep, read back. Only as support for 9. The `0x0303` device-info text already arrives on its own sometimes; what triggers it is still unknown.
11. **Use the `0x010B` upload reply.** Zeros after a full upload. Nothing is broken without it.
12. **Lock status (`0x?00B`).** A name in the disassembly. Skip until it means something.
13. **`0x000E` and `0x000F`.** Loops of 120-byte records, meaning unknown, possibly another Ulanzi device. Do not send.
14. **Firmware check and flashing.** Out of scope. The version is already known from device info (5.3.1). Never flash.
15. **Sound, the virtual audio cable, analytics.** Windows-only or unwanted.

## Open questions
- Keep-alive timeout between 10 s and about 40 s (measure by watching the screens revert).
- Does a label style alone restyle an already uploaded page? (0x000D updates only the given keys: verified 2026-12-07.)
- What triggers the one-shot 0x0303 device-info reply (seen once; not reproduced after a 90 s idle or after time and mode changes; a longer idle was never tested)?
- How to draw on the large cell (manifest key unknown; clock mode overlays a stored logo).
- Plugin WebSocket details beyond the SDK's client side (what the host sends on `add`, `run`, params); check against
  the bundled plugins and a live exchange.
- Licence: KDE form like kspacemouse (`GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL`).
