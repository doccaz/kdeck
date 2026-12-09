# Controlling OBS Studio from the deck

KDeck talks to OBS Studio through OBS's own WebSocket server (obs-websocket 5, built into OBS 28 and later; nothing to install).

## Set it up

1. In OBS: **Tools ▸ WebSocket Server Settings**, tick *Enable WebSocket server*. Note the port (4455 by default) and, if you
   turn authentication on, the password.
2. In the KDeck panel (System Settings ▸ KDeck): **Settings** tab, section **OBS Studio**: address (`127.0.0.1` for OBS on this
   computer), port and password, then *Save and connect*. The status line says *Connected to OBS*, or why it is not.
   (Or load the **OBS Studio** preset on the Deck tab, which already has keys for a fresh OBS.)
3. Give a key an OBS action: **Deck** tab, choose the key, *Action* ▸ one of the **OBS:** entries.

The connection is kept only while it is wanted: when a key controls OBS, or once you have saved a connection. Without either, KDeck
never looks for OBS. If OBS is not running yet it tries again quietly (every second, then every few seconds, up to every 30 s), and a
key pressed meanwhile says why nothing happened. A wrong password is shown as that and is not retried; saving a new one tries again.

## What a key can do

| Action | Does |
|---|---|
| start or stop recording | toggles recording |
| start or stop streaming | toggles the stream (**it goes live**: put it on a key you will not hit by mistake) |
| turn the virtual camera on or off | toggles the virtual camera |
| turn Studio Mode on or off | reads the state and sets the opposite |
| switch to a scene | makes that scene the **program** (live) scene |
| mute or unmute an input | toggles one audio input |

These work on the normal press and also on the held and pressed-twice ways of pressing a key.

A scene and an input are matched **by name**, exactly as OBS shows it (a fresh OBS has the scene `Scene` and the inputs
`Mic/Aux` and `Desktop Audio`). **Renaming a scene or an input in OBS breaks its key**: the key then reports OBS's own message
("No scene was found by the name of …").

## Showing what OBS is doing on the keys

Give a key that controls OBS a **second look** (Look tabs in the key editor: *Look 2*). The key shows look 2 while that is on and look 1
otherwise:

- record, stream, virtual camera, Studio Mode: while it is on;
- scene: while that scene is the live one;
- mute: while that input is muted.

KDeck reads OBS's state when it connects and follows OBS's events, so a key stays right when you change things in OBS itself.
While OBS is not connected, every such key shows its first look. It works on every page, not only the one on the deck. Only the
**normal** press of a key shows state. Such a key cannot also *show its next look when pressed* (the two would fight); the editor
and the file both refuse that combination.

For a script, `busctl --user call org.kde.kdeck /KDeck org.kde.kdeck.Daemon SetKeyLook sii <page> <key> <look>` still works, but an OBS
key is moved back by the next OBS event.

## Where the password lives

In `~/.config/kdeck/obs.json`, readable by you only (mode 0600), **never** in `deck.json`, which is shown over D-Bus and exported in
presets. The panel never shows it: leave the field empty to keep the saved one, or use *Remove the saved password*. Nothing on the bus
returns it (`ObsHasPassword` only says whether there is one). The connection is a plain `ws://` one: use an address on this computer.
With `--config <file>` the daemon keeps `obs.json` beside that file instead.

## The daemon's side (D-Bus, for scripts and the panel)

Properties of `org.kde.kdeck.Daemon`: `ObsStatus` (`stopped`, `connecting`, `connected`, `authfailed`, `waiting`), `ObsError`, `ObsHost`,
`ObsPort`, `ObsHasPassword`. Method `SetObsConnection(host, port, password, keepPassword)`: saves and uses the connection;
`keepPassword` keeps the saved password and ignores `password`; a host or port that cannot be used is an `InvalidArgs` error with the
reason.

## Not built yet

Replay buffer, screenshot, source visibility, transitions, scene collection and profile switching; OBS actions as macro steps; pickers
filled from OBS (the scene and input names are typed); a scene key that sets the *preview* scene in Studio Mode.

## How it was checked

`tests/tst_obsclient` runs the client against a scripted stand-in for OBS (`tests/fakeobs.h`), with the authentication string worked out
separately in Python so the client's formula is not checked against itself; `tst_obsactions` checks the actions and the key feedback
the same way. The field names of the record, stream and virtual camera answers and events came from a summary of the protocol
document; they were confirmed on 2026-12-09 against a real OBS Studio 33 (remote, with a password): the state read on connect, scenes
switched from OBS and from the keys, mute, Studio Mode and Record in both directions without any key blinking, OBS's own error messages
for an input that does not exist and for a virtual camera that is not available, and losing and regaining the connection. The check also
found that the deck loses a second update that follows the first too closely (see docs/protocol.md), now handled in `DeckManager`.
