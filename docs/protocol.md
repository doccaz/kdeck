# Ulanzi D200: what we know

Source: static analysis of `Win_Ulanzi_Studio_V3.4.16.20261117.exe` (`tools/extract_installer.py`) and the
real device. Confidence: **[V]** verified on hardware, **[D]** read in the disassembly, **[S]** inferred from
strings or names only, **[?]** unknown.

## Packaging of the Windows app
- Modified NSIS installer (64-bit length fields, per-file LZMA), 2669 files. 7-Zip cannot open it.
- `UlanziDeck.exe`: Qt 6 C++ (Widgets + QML + QtWebEngine), MSVC, hidapi statically linked. [D]
- `Ulanzi_Studio.dll`: generic "Kehwin" multi-device SDK (mice, mics, dials, LEDs). Probably not the D200 path. [S]
- `UlanziTCBle.dll` BLE, `countly.dll` analytics, `vac*`/`wdmdrvmgr.exe` virtual audio cable (Windows-only driver).
- Plugin runtimes shipped: Node (`nodejs/node.exe`), Python 3.14 + `websockets`. [S]
- `ustudio-cli` (+ `hooks/`, `installers/`): installs hooks for AI coding agents and drives the indicator light by state. [S]
- Cloud: `api.ulanzistudio.com` (`/deck/firmware?pid=d200&ver=`, `/deck/software?os=`), `countly.ulanzistudio.com`.

## Device and transport
- USB `2207:0019`, product "ulanzi" (Zkswe / Rockchip VID). [V]
- Interface 0 (`hidraw`): vendor channel, 1024-byte Input and Output reports, **no report ID**. [V]
- Interface 1: standard boot keyboard (the device can type by itself). [V]
- Needs a udev rule (`TAG+="uaccess"`); see `data/70-ulanzi-d200.rules`.
- Idle device sends nothing unprompted (6 s passive read). [V]
- **Standalone mode [V]:** with no host software, pressing the keys produces *no* traffic on interface 0 (120 s
  capture, every key pressed). The keys instead type their stored shortcuts through interface 1 (the boot
  keyboard); one of them sent ESC. So key events on the control channel (cmd 0x0101) are probably only emitted
  after the host configures the device (button manifest / "report to host" mode). Needs the outbound command table.
- Factory standalone profile [V, capture on interface 1, boot-keyboard reports `[mod, 0, key, 0...]`]: macOS-style
  chords (Meta = Cmd): Cmd+Z, C, V, X, A, F, R, Shift+Cmd+Z, Shift+Cmd+3, Shift+Cmd+4, and one key that types
  `www.ulanzistudio.com<Enter>`. Interface 0 stayed silent through all of it (0 packets). On Linux, Meta is the Super
  key, so the factory keys do the wrong thing until a profile is uploaded.
- Both interfaces are also bound by the kernel as input devices (`event256`, `event257`). Our daemon must not grab
  the keyboard interface blindly: while a profile is not uploaded, key presses reach the desktop as real keystrokes.

## Frame (both directions) [D]
```
off 0   2  magic 0x7C 0x7C
off 2   2  command (hi, lo)   -- byte order of the pair as the app stores them; see below
off 4   4  payload length (little-endian) -- [?] endianness not yet confirmed on the wire
off 8   .. payload
```
Writer (`0x14057ec20`) pads the whole message to a multiple of 0x400 and sends it in 1024-byte HID writes.
Receiver (`UlanziDeck::OnDeckFrameReceived(DeckFrame, QString serial)`, `0x1401a8640`) reads `[2]`, `[3]`, `[4..]`.

## Third-party reference ([R] = reported, then cross-checked with our disassembly where noted)
Public prior art, read as claims, not copied: redphx/strmdck (MIT, source only, empty README) and the official
UlanziTechnology/UlanziDeckPlugin-SDK (Apache-2.0). Our implementation is written from scratch.
- Framing [R, matches D]: 1024-byte packets, `7C 7C`, command big-endian u16, length little-endian u32, payload zero-padded.
- Commands [R]:
  - out 0x0001 SET_BUTTONS (zip), 0x000D PARTIAL_UPDATE (same zip format), 0x0006 SET_SMALL_WINDOW_DATA,
    0x000A SET_BRIGHTNESS (ASCII decimal), 0x000B SET_LABEL_STYLE (JSON: Align, Color(int), FontName, ShowTitle, Size, Weight)
  - in 0x0101 BUTTON (payload `[state, index 0..12, 0x01, pressed]`) [matches D], 0x0303 DEVICE_INFO (NUL-terminated ASCII) [0x03 matches D]
  - small window payload: ASCII `mode|cpu|mem|HH:MM:SS|gpu`, mode 0 stats, 1 analog clock, 2 background. Studio also sends digital layouts 203 (time), 201 (time and weekday), 202 (time and date) and 200 (date, time and weekday), appending `|12H|` or `|24H|` and a suffix when the layout needs one (`YYYY/MM/DD`, `Mon`…`Sun`, or both). The time field stays 24-hour. Those four are reported from Studio captures, not yet checked on this unit. The app sends it
    periodically (strmdck's `keep_alive` is a 0x0006 packet), so the device likely reverts without it. Interval unknown.
- Button zip [R]: folder `page/` with `manifest.json` (keys `"<col>_<row>"` -> `{"State":0,"ViewParam":[{"Text","Icon":"icons/x.png"}]}`),
  `icons/*` (196x196). First packet: header + first 1016 zip bytes; each continuation packet is a raw 1024 bytes of zip with
  no header. **Device bug [R]:** a continuation packet whose first byte is 0x00 or 0x7C breaks the transfer; strmdck rebuilds
  the zip with a random `dummy.txt` until no such byte lands at offsets 1016 + 1024*n. Must be handled and tested.
- Not documented anywhere we found: which HID interface (ours: interface 0), whether anything must be sent before key events
  are reported (probably the first SET_BUTTONS), knob/dial events (D200 has none; D200X/Dial do).
- The 0x0E / 0x0F sends seen in the disassembly are not in strmdck; see "Sleep, lock and exit" (0x78 bytes is the stride of Studio's device list).

### Official plugin WebSocket protocol [R, Apache-2.0 SDK; host = server]
- Host listens on `ws://127.0.0.1:3906`; plugin is launched with `argv[2]=address, argv[3]=port, argv[4]=language`
  (`.js` via Node 20, `.html` in a QWebEngineView). First plugin message: `{"code":0,"cmd":"connected","uuid":"<plugin uuid>"}`.
- Messages are JSON `{cmd, uuid, key, actionid, ...}`. UUID with 4 segments = main service, more = action.
- Host to plugin: add, run, keydown, keyup, setactive, clear, paramfromapp, paramfromplugin, dialdown, dialup, dialrotate,
  didReceiveSettings, didReceiveGlobalSettings, sendToPlugin, sendToPropertyInspector, selectdialog.
- Plugin to host: paramfromplugin, toast, openurl, openview, selectdialog, logMessage, hotkey, showAlert, sendToPlugin,
  sendToPropertyInspector, get/setSettings, get/setGlobalSettings, state (statelist, icon types 0..4), setState, setImage,
  setTitle, setFeedbackLayout, setFeedback.
- Manifest: Author, Name, Icon, Version, CodePath, Type "JavaScript", UUID (4 segments), Actions[] (Name, Icon, UUID,
  PropertyInspectorPath, States[], Controllers Keypad|Encoder, Devices, SupportedInMultiActions), OS, Software.
- **Host side, from the SDK's own simulator** (`UlanziDeckSimulator`, Node + express + ws, Apache-2.0, "for reference only",
  listens on 39069, the real host uses 3906): plugins identify with `{"cmd":"connected","uuid",...}`; the host sends
  `{cmd, uuid, key, actionid, param}` for `add`/`paramfromapp`; a key press is `keydown`, `run`, `keyup` to the main service
  (`keyup` immediately, or after `longPressTime` (default 600 ms) for a long press); `setactive` carries `active: true|false`;
  `clear` carries `param: [{uuid,key,actionid}]`; replies to plugin messages echo the object with `cmdType` "NOTIFY" or
  "REQUEST" and `code: 0`; `setSettings` answers with `didReceiveSettings`, same for global settings (kept in memory).
  `.js` plugins are started as `node <CodePath> 127.0.0.1 <port> <language>`; `.html` ones are loaded with
  `?address=&port=&language=&uuid=`. It does not spawn processes, switch pages or send `setactive` by itself.
- The written protocol document (V2.1.2 / V3.1.0) was not found; verify message details against the bundled
  plugins and a live host before relying on them.

## Hardware tests
- 2026-12-07: wrote one 1024-byte frame `7C 7C 00 0A | 02 00 00 00 | "50"` + zero padding to `hidraw15` (no report ID):
  accepted, no reply packet; the buttons went off and came back on. The identical frame again: no visible effect.
  Consistent with SET_BRIGHTNESS applying (50 already current) or with a one-time wake. Not yet distinguished.
- Same day: `"20"` dimmed the screens, 6 s later `"90"` brightened them; no replies. **0x000A SET_BRIGHTNESS [V]**: ASCII decimal
  payload, no reply, no handshake needed. Device left at 90 (Windows default is 86).
  First entry for the daemon's outbound whitelist.
- Small window `0x0006` payload `1|0|0|12:34:56|0` [V]: the large bottom-right cell showed the clock, drawn over the stored
  ulanzistudio.com background image (clock mode overlays the cell's background; mode 2 "background" is presumably the image
  alone). First send got one reply: `7C 7C 03 03`, length 0x3F6, JSON text starting `"SerialNumber"`
  (contains the device serial: never commit captured replies). An identical resend got no reply, so DEVICE_INFO is
  probably sent once on first host contact; trigger condition not yet known.

- **0x0001 SET_BUTTONS [V]** (zip, 504 bytes, one packet): files at the zip root (`manifest.json`, `icons/test.png`), deflate
  level 1, no directory entries. Keys "0_0" (Text + 196x196 PNG icon) and "1_0" (Text only) appeared as sent; **the other
  keys kept their previous contents** (upload merges). The device replied with one frame, cmd 0x010B, length field 1014,
  all-zero payload (looks like an ack; unconfirmed).
- **Host session / keep-alive [V]:** with no host packets for roughly 40 to 60 s after the upload, every key reverted to the
  factory abstract theme. While a 0x0006 clock packet was sent every 2 s, key events flowed on interface 0. The exact timeout is
  not measured and does not need to be (see the decision under "Keep-alive interval" below).
- **0x0101 key events [V]:** payload `[01, index, 01, pressed]`, index 0..12 = row*5+col, pressed 1/0; reported only while the
  host session is alive (keep-alive running). The length field of incoming frames is always 1014 (padding), not the payload size.
- **Index 13 = the large cell [V]:** payload `[state, 0d, 01, pressed]`. The device cycles the cell's small-window state locally:
  each press reports `state` = 0xC8, 0xC9, 0xCA, 0xCB, ... (a counter, 4 presses seen, no wrap yet), and the next 0x0006 packet
  resets it (a release after the reset came back as `01`). So treat any index-13 event as "large cell pressed" and ignore
  the first byte; do not rely on it as a mode. Whether the display itself changes per press was not checked.
- **Large cell modes [V, 2026-12-07, user watching the device]:** `0x0006` with mode 2 ("background") removed the clock and left only the
  stored logo, cleanly. Mode 0 ("stats", sent as `0|42|63|HH:MM:SS|17`) drew CPU/memory/GPU text over the same logo: the user found it
  unreadable. Mode 1 (clock) draws the time over the logo and looked jumbled to the user, both on its own and after switching back from
  stats. So the cell is a logo background with an overlay; "background" is the only clean state. What an overlay needs to be legible (a
  different background image, other number formats) is unknown.
- **The large cell has a replaceable picture [V, 2026-12-07, user watching]:** a SetButtons (0x0001) zip with an entry for the slot `3_2`
  (index 13: `{"State":0,"ViewParam":[{"Icon":"icons/<hash>.png"}]}`, a plain black 392x196 PNG, nothing else in the zip) was accepted
  and **replaced the stored logo** behind the large cell. In clock mode (1) the time is then readable on the black background. (Found by
  reading the Windows app: it has a small-window editor with an image picker and treats `3_2` as an ordinary 2x1 slot.) Not verified: the
  real pixel size and placement of the cell (392x196 only proved a black picture works), whether stats mode is readable on black, and
  how to get the logo back without reconnecting (an upload merges, so omitting the entry does not restore it).
- **Large cell picture experiment 2 [V, 2026-12-07, user watching]:** a 392x196 test pattern sent as the `3_2` picture was shown **whole**: no
  cropping and no black margin, so the picture fills the cell. The circle in it looked "a bit oval", so the real aspect ratio is not exactly
  2:1 (size still to be measured). A `Text` in the `3_2` ViewParam (background mode) was **not drawn**: the cell shows only the picture, so a
  label has to be drawn into the picture by the host. In clock mode the time is drawn over the picture at its normal size with no backing, so
  it is unreadable on anything but a plain dark picture (the stats overlay behaves the same way, per the earlier test).
- **Large cell size [V, 2026-12-07, user watching]:** the `3_2` picture is **458x196** pixels: a big circle in a 458-wide picture looked perfectly
  round, while 392, 412 and 432 wide were stretched to fit (ovals). A **480-wide picture showed a question mark** (the deck's placeholder for a
  picture it cannot use), so a picture wider than the cell is rejected: always send exactly 458x196. Narrower ones are accepted and stretched.
- **Digital clock layouts [V, 2026-12-09, user watching, one layout at a time]:** the same `0x0006` packet with mode 203, 201, 202 or 200,
  plus a `|12H|` or `|24H|` field and an optional date/weekday suffix. Taken from Studio captures, **then tried on firmware 5.3.1**: the
  time alone, the time with the weekday, the time with the date, and (earlier, over a picture) the date, time and weekday were each
  shown, correct, readable and uncut, on plain black and over a picture; the 12-hour setting showed the AM marker. Not seen: the PM
  marker (the test was made in the morning). Changing the layout redrew only the large cell.
- **0x000D PARTIAL_UPDATE [V, 2026-12-07, user watching, step by step]:** the same zip as 0x0001 (entries only for the keys to change)
  sent in a live session on top of a full numbered page. One key, two keys at once, and putting a key back to its earlier picture all worked:
  the listed keys changed **instantly**, no other key blinked, blanked or changed, no side effects, no reply problems. The **normal 0x0001 with a
  single key behaved identically** (instant, nothing else redrawn): an upload already only touches the keys it lists. So 0x000D shows no visible
  advantage over sending only the changed keys with 0x0001; the saving is the data, not the device's behaviour. Sizes with painted labels: a
  full page is about 11.5 KB (12 reports), one key about 1.1 KB (2 reports). Not tested: a partial upload with no page on the deck yet (use
  a full 0x0001 after connect), and the differences when many keys change at once.
- **A picture file shared by two keys goes black in a partial update [V, 2026-12-08, user watching; mechanism is a hypothesis]:** page one showed picture P on key 10; page two showed P on key 0 and another picture on key 10. The update that moved from one to the other (0x000D with keys 0, 5 and 10 in it, every key's picture sent in `icons/<name>.png`, P under ONE name used by key 0, the key that had P on key 10 being replaced in the same update) left **key 0 black**. The same update going back (key 10 gets P, key 0 gets another picture) was fine, and so was the first one when key 0's picture was different (a different label) and so shared nothing. A highlight picture drawn on the black key (a different file) showed fine and its restore (P again) went black again. The pattern fits a deck that, for each key in manifest order, removes the key's OLD picture file when it replaces the picture, without checking whether another key still points at it: key 0 (first) was set to P, then key 10 (later) removed P's file; in the other direction the file is written after it was removed. Not tested: whether the same happens with two keys that show one picture from a full upload when only one of them is changed later (the same mechanism predicts it; blank keys, which all share one picture, would never show it). **Defence in the host:** every key has a picture file of its own, named `<sha1 of the picture, 16 hex>_<key number>.png` (the large cell is 13), so no file is ever shared and none can be removed from under another key. Costs a few KB more in a full upload (thirteen blank files).
- **Keep-alive interval [V, decided 2026-12-09]:** a 0x0006 packet every 10 s was enough to keep key events flowing (2 s also worked);
  with none for ~40 s the deck reverts, so the real timeout is somewhere between 10 s and ~40 s. **Decision: keep 5 s and do not
  measure further.** It is half the longest interval seen to work, a fraction of the time the deck waits before reverting, and it has
  carried every live session of this project (many hours, across page changes, uploads and replugs). A longer interval would save
  almost nothing (one 100-byte packet per 5 s) and would only reduce the margin.

- **0x000B SET_LABEL_STYLE [V]:** text labels from a SET_BUTTONS upload were invisible (both Python-built and our own zip)
  until the host sent `{"Align":"bottom","Color":16777215,"FontName":"Source Han Sans SC","ShowTitle":true,"Size":10,"Weight":80}`
  (the Windows app's own `Font` setting). Sent right before the page upload; afterwards both labels appeared.
  A style packet on its own does not repaint labels already on the keys: with `FontName` changed to `DejaVu Sans` in
  `deck.json` and only `0x000B` sent, the drawn labels stayed as they were. Size does follow a later `0x000B`.
  The typeface does not: on firmware 5.3.1 the same face was drawn for `Source Han Sans SC`, `Crimson Text`, `Syke`
  and `Bareona`, including when the style object was also written into every key as `ViewParam[0].Font` (what Studio
  does) and the page was uploaded again. `Weight` is in that same object and does not change the strokes either.
  Size and color do. See `docs/fonts.md`. This second upload got no 0x010B reply.
  There is no spacing field. Align bottom draws the words on the edge of the key. KDeck therefore paints key labels
  into the 196x196 picture and leaves `Text` out of the zip when that paint succeeds, so the firmware does not draw
  a second line. `labelInset` (default 16, the gap already used under the large-cell label) is the clear pixels
  under the words. It is a host setting, not part of this JSON. Firmware size 10 is painted at 32 pixels.
- **Our own page builder [V]:** `buildPageZip` output (482 bytes, compact JSON) was accepted and showed the same blue and black
  keys as the Python-built zip, with labels once the style was set.

- **Keep-alive 5 s [V]:** `D200Client` held a session for 30 s with a 0x0006 packet every 5 s; all 13 keys and the large cell
  reported press/release in order throughout.

## Commands seen
| cmd | dir | meaning | confidence |
|---|---|---|---|
| 0x0101 (hi=lo=1) | in | key event; payload 4 bytes logged as key/position/type/status; row = pos / columns, col = pos % columns | [D], not yet seen on wire |
| 0x001A | out | sleep time, ASCII decimal (see "Sleep, lock and exit") | [D]; sent to the device, no visible effect |
| 0x0303 | in | device info; Studio answers it by pushing brightness (0x000A) and sleep time (0x001A) | [D] |
| 0x?00B | in | lock status | [S] |
| 0x000E, 0x000F | out | one empty message per connected device: 0x000F before suspend (and on two other paths), 0x000E when Studio quits | [D]; never sent by us |
| others | out | button images via `SendZip/TempFiles.zip`, small-window data, brightness | [?] |

The dispatcher special-cases position 13 (col 3, row 2): the large 2x1 cell from `device_type_source.json`.

## Sleep, lock and exit (Ulanzi Studio 3.4.16)
From the disassembly of `UlanziDeck.exe` unless marked otherwise. Addresses use image base 0x140000000.

**Sleep time [D].** The settings dialog has a button group with the values **5, 15, 30, 60, 120 and 0** (ids set at `0x140150fc6`..`0x140151055`;
`OnSetDeviceDeckSleepTime` `0x140152060`). The unit is most likely minutes (the app's texts say "5 / 15 / 30 minutes" and "never" for 0),
but that is an inference. The value is sent as **0x001A**, ASCII decimal (`0x1401ac800`). `OnDeckFrameReceived` (`0x1401a8640`), on a
**0x0303** device-info frame, sends the stored brightness (0x000A) and then the stored `SleepTime` (0x001A), skipping either when it is not stored.
So the "base info" the app talks about is its own settings, pushed to the deck; no reply carrying a sleep time was found. The shipped
`setting.json` has no `SleepTime`. Not established: whether the dialog shows these buttons for a D200 (it shows and hides widgets by device type at `0x140152940`).

**Live test on the D200, firmware 5.3.1 [V, 2026-12-28, user watching].** `0x001A` = `"5"`, one report, no reply.
1. With the daemon running (keep-alive every 5 s, no key presses, no page changes for about 7 minutes) the deck stayed lit.
2. With the daemon stopped right after sending it again (19:05:16 to 19:12:22, nothing talking to the deck, the factory theme showing)
   the deck stayed lit until the daemon came back (confirmed by the user).
`0x001A` = `"0"` was sent afterwards; the value the deck had before is unknown. So no effect was seen. Not known: whether the firmware ignores
the command, whether it never sleeps while the computer powers it, or whether it must follow the 0x0303 exchange as Studio's does (ours did not).

**Screen lock, suspend and exit [D].** This looks like what Studio relies on when the computer is away.
- **Windows lock** (`handleNativeEvent`, `0x1401be190`, `WM_WTSSESSION_CHANGE`, wParam 7): sets a "locked" flag (`+0x918`) and calls
  `SendScreenData(true)` (`0x1401adbe0`), which passes command value **4** per device to the generic sender (`false` gives 5). 4 and 5 are let through
  while locked. It was not traced to the wire. The app's text says its screensaver shows when the computer locks, so this is probably that.
- **Windows unlock** (wParam 8): clears the flag and re-sends the page (`SendUnlockedData`, `0x1401aedb0`).
- **Before suspend** (`handlePowerBroadcast`, `0x1401be410`): sends **0x000F** with no payload to each connected device (`0x1401adda0`), sets a second
  flag (`+0x919`, cleared on resume), then `SendScreenData`, then `LockWorkStation`.
- Also sending 0x000F: `handleScreenLocked(int)` (`0x1401be900`) when its argument is 1 (meaning of the argument and source of the call unknown) and
  `0x1401adeb0` (caller `0x14051ae20`, not identified).
- **Studio quitting** (destructor, `0x14019ad30`): sends **0x000E** with no payload to each device.

What the deck does on 0x0004, 0x0005, 0x000E or 0x000F is unknown (that 0x000F turns the screen off would be a guess). None of them has been sent from KDeck.

**Brightness 0 blanks the deck [V, 2026-12-30, user watching, firmware 5.3.1].** `0x000A` = `"0"` left the deck fully dark for 30 s, and
`0x000A` = `"86"` brought it back. Key presses were still reported while it was dark (large cell and key 10).
Replugged while the screen was locked, the deck lights up on its own (boot logo, then its default buttons)
until the daemon reconnects and darkens it again.

## Plugin system [S]
- Folder `*.ulanziPlugin/`: `manifest.json` (Name, Icon, Author, Version, UUID, CodePath, PrivateAPI, Actions[]),
  locale JSON files, `Images/`, optional property-inspector page.
- Action: UUID, Name, Tooltip, Icon, States[] (Image, MultiActionImage), SupportedInMultiActions,
  `Devices` filters (`"~AU05"`), `Controllers: ["Encoder"]` for knobs.
- The app hosts a `QWebSocketServer` (`core/plugin/websocketserver.cpp`); plugins connect to it. JSON keys seen:
  `uuid`, `actionid`, `pluginUuid`, `sendToPropertyInspector`, `protocolID`. Handshake and port: [?].
- Profiles: `*.ulanziDeckProfile` = zip of `Profiles/<uuid>/{Images,Files}` plus JSON, `Version` 1.0 / 2.0.
- Config: `device_type_source.json` (D200: 5x3, LargeItem 3_2 = [2,1]), `setting.json` (brightness, font).

## Ulanzi Studio profile files (`.ulanziDeckProfile`), from the samples the installer carries (2026-12-08)
- **The file is not a plain zip**: it starts with a text line `#Version: 2` and a newline, then the zip data, so every offset inside the zip is
  shifted by 12 bytes. A reader has to work out the prefix from where the central directory really is (Python's `zipfile` does; a strict reader says
  "damaged"). Everything sits in one top folder `<uuid>.ulanziProfile/`.
- Top `manifest.json`: `Device{Model, UUID}` (all D200 files say `D200H`, even those in the `D200`, `D200H` and `D200X` folders), `Icon`, `Name`,
  `Pages{Current, Pages[uuid...]}` (only the top-level pages: folder pages are not listed), `Version` 2.
- `Profiles/<uuid>/manifest.json` per page: `Controllers[]` with `Type` `Keypad` (the keys) and `Encoder` (empty on the D200), `Name` and `Icon` (empty in the samples).
  Keypad `Actions` is keyed `"col_row"`, col 0..4, row 0..2; **col 3 and 4 only exist on rows 0 and 1** (row 2 holds three keys and the wide cell, and `3_2`/`4_2` are not used
  in the samples). Index = row * 5 + col, as in the upload. A stray non-object `"Icon"` entry can sit among the keys.
- A key: `Action` (`com.ulanzi.ulanzideck.` + `page.next|prev|back|folder`, `system.website|hotkey|multimedia|text|open`, also `keylogic.trigger`,
  `com.ulanzi.deck.popkey.pop`, `com.ulanzi.dial.system.hotkey`), `ActionID` (a per-key uuid), `ActionParam`, `Name` (a generic title in the system language),
  `State`, `LinkedTitle`, `ViewParam[{Icon, IconDef, IconEx, Text}]`. `Icon` is the picture in the page's `Images/` folder, `IconDef` Studio's stock glyph, **`IconEx` is a
  Windows path on the author's machine and must be ignored**.
- Parameters seen: website `{Url}`, hotkey `{Hotkey}` (`Ctrl+Shift+D`, `Win+Alt+R`, and on a Chinese system `回车`, `空格`, `NumPad 回车`, `R-Alt`),
  multimedia `{Hotkey}` (`Volumn_Up`, `Volumn_Down`, `Volumn_Mute` (sic), `Play_Pause`, `Next_Track`, `Prev_Track`), text `{Text, Enter?}`, open `{Path}` (a Windows
  program name or path), folder `{ProfileUUID}`, back/next/prev `{}` (or `{Icon}`).
- Counts in the two D200 samples, used as a check of the importer: Default Profile has 6 pages (1 listed + 5 folders), 33 website, 12 text, 7 open, 2 hotkey, 6 multimedia, 5 folder
  and 5 back keys; AI Solutions has 3 pages with 33 website keys and 2 next and 2 prev keys.
- **Pressed-key look [V, 2026-12-08, user's photos]:** while a key is held, its picture looks smaller inside a thicker bevel. It is the same picture, not another one: the keys are real caps with the screen under a dome, and the picture is seen through more glass as the cap travels down. We send one picture per key and the firmware does nothing else, so this says nothing for or against swapping pictures on press (multi-state keys are a host job).

## How fast the deck redraws keys (measured 2026-12-08, one step at a time with the user watching)
Single-key updates (0x000D, one 196x196 PNG, 2 reports) on key 8 of a numbered page, written with a precise timer; "write" is how long the host's HID write took.
| rate asked | updates | write, median / max | what the user saw |
|---|---|---|---|
| flash: 300 ms white, 300 ms back, x3 | 6 | 1.5 / 1.6 ms | three clear flashes, nothing else disturbed |
| 5 per s | 15 | 2.0 / 3.7 ms | even, no flicker |
| 10 per s | 30 | 3.0 / 4.3 ms | smooth |
| 20 per s | 60 | 3.1 / 23 ms | smoother, on the beat |
| 30 per s | 90 | **36 / 71 ms** | smoothest, no skipped frames, finished at about the same time |
| wipe: 5 column updates of 2-3 keys, 120 ms apart | 5 | 8.7 / 11 ms | five clean steps, large cell clock undisturbed |
| 2 keys per update at 10 per s (20 pictures per s) | 30 | 4.7 / 6.1 ms | both smooth and in step |
- **The deck's limit is about 28 single-key updates per second (roughly 35 ms each).** Up to 20 per second the write returns in ~3 ms; at 30 per second the write
  blocks, the host falls behind the beat by 150-320 ms and 90 frames take 3.3 s instead of 3.0 s. **Nothing is lost or corrupted**: the HID write simply waits for the deck,
  so a sender that does not pace itself blocks for ~35 ms per frame.
- No replies at all came back from the deck for 0x0001 or 0x000D during the run (0 acknowledgements seen on the transport), so the host cannot see when a frame was drawn,
  only when the write returned.
- The large cell's clock kept running through every step. Other keys were never disturbed by a partial update.
- A press-and-release flash is therefore cheap (two updates), and a 20 per second animation of one or two keys has room to spare.


## Key timing measured on the deck (2026-12-09, user pressing naturally, 214 events recorded over D-Bus with the daemon's KeyEvent signal)
- **Press length (down to up), as the daemon saw it:** a quick tap 25-60 ms (median 33 ms, a few as short as 8-14 ms); a deliberate press 100-260 ms; deliberate holds 1.0-2.1 s.
- **Gap between the two taps of a quick double press:** 90-180 ms, median 158 ms. Slower repeated taps were 250-1000 ms apart.
- **The deck can send a spurious press:** once, DOWN, UP 1 ms later, DOWN 16 ms after that (the real press). Seen once in about 60 presses.
- **Timestamps are the daemon's, not the key's:** presses of a page key made every ~250 ms showed DOWN and UP in the same millisecond, i.e. the event loop was busy for about that long after each page switch and both reports were read together. Page rendering alone is cheap (5-25 ms per page, measured); the stall is the synchronous HID write (see the next paragraph). Until reports are timestamped when they are read, no timing rule shorter than the stall can tell a real quick tap from a bounce.
- **What keeps the daemon busy, measured 2026-12-09 (a temporary trace of every upload and of how late the event loop ran, the user switching pages):** an upload is a blocking write on the main thread and the deck takes about 25-35 ms to draw a picture. A full 14-picture upload blocked for 322 ms. In a page switch with the wipe the press highlight took 1-13 ms, the first column (3 pictures) 0-80 ms (0 when the deck was idle, 60-80 ms in the direction whose pictures are bigger) and each later column 4-23 ms: a switch every 2 s or slower costs the daemon at most ~90 ms. **Hammering is the problem:** at about 4 presses a second each press cost ~330 ms (a press during a wipe sends all the remaining columns at once, 10 pictures, 145-195 ms; the highlight up to 55 ms; the first column of the new page 117-171 ms), which is more than the deck can draw, so the writes block, key events queue and are handled in bursts (a DOWN and its UP in the same millisecond), and nothing is lost. Not a bug: it is the deck's drawing speed (~28 pictures/s) showing through synchronous writes. Only matters for things that depend on the time between key events. A writer thread with a queue that drops pictures nobody will see anymore would remove it; not needed at normal speeds.

## A second partial update too soon after the first is lost (measured 2026-12-09)

Found by the live check of OBS control (two keys changed 37 ms apart: only the first was drawn). A trace of the daemon's writes
(`strace -f -tt -e trace=write` on the hidraw descriptor, the daemon started under it) showed that **both** updates were sent, as 0x000D
partial updates of one picture each (5 to 8 HID packets), 34 ms apart (end of the first one's last packet to the start of the second's
first), and the deck drew only the first. With controlled gaps between two single-picture updates, measured at the wire (the order of
the pair did not matter): **34 ms lost the second; 68, 111 and 181 ms drew both**. The threshold is somewhere between 34 and 68 ms and was
not narrowed down, and it may depend on the size of the first update (only one-picture updates were tried). The earlier note that the
deck "draws about 28 pictures a second" holds for the pictures of one update and for the paced wipe columns (at least 30 ms per picture),
not for separate updates one after the other.

What the daemon does about it: `DeckManager` keeps at least `Hooks::uploadGapMs` (100 ms, one and a half times the longest gap that
worked) between the end of one partial update and the start of the next. An edit that would start sooner waits, and when the gap is
over everything that has changed by then goes out as ONE update carrying the latest picture of every key (a key edited three times
while waiting is drawn once, with its last picture). The press highlight counts as an update for this. Not covered: the first column of a
page-switch wipe, which is sent at once. Verified on the deck: three keys dropped by one event went out as one update, then a second one
133 ms later with the other two, and all three were drawn. Tests: the "gap" tests of `tst_deckmanager`; the other tests run with no gap
(`World::hooks()` sets it to 0).

**More measurements (2026-12-12), and a loss band rather than a threshold.** With a throwaway tool (12 keys, the first key of a pair turned blue by a
partial update, the second turned green by another after a chosen pause; a person reads which keys stayed red, since the deck never answers): the second
update was **lost at 5 and 10 ms** after the first ended and **drawn at 0, 2, 15, 20, 30, 40, 50, 60, 80 and 100 ms**. One sample for each offset, so this
is a band, about 5 to 40 ms together with the 34 ms above, where the second is sometimes lost, and not a clean threshold; sends that follow each other
at once (0 to 2 ms, which is what a key's highlight and the page change it causes do) were drawn. A keep-alive (0x0006, the small-window command, the
same one the stats timer sends) next to a partial update did not lose it: 13 trials with the keep-alive from 0 to 150 ms before or after, none lost.

What the daemon now also does (found by a test with a model of such a deck, `lossyDeckShows`): the gap is kept between **all** the updates the manager
sends, not only the edits. A key coming back from its highlight waits for it (and is drawn with the edits that wait), an edit that was waiting checks the gap
again when its timer ends (something may have been drawn since), the rest of a page that was still wiping in when a key was pressed waits for it, and the
columns of a wipe are never closer than it (a `transitionMs` of 30 used to send columns 30 ms apart). Still not covered, on purpose: the press highlight itself
and the first column of a wipe, which go out at once. They follow an earlier update within the band only when something else was drawn a few ms before, and
making them wait would delay every page key. **Not reproduced on the deck:** a key seen once stuck on its old text until Apply (2026-12-10) did not come
back in 26 quick taps that changed each key's look 30 ms after the press (the situation that, by the model, loses the update), in about 10 presses during a page
wipe, or in the checks above, so whether these paths were its cause is not known.

