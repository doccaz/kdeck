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
| start or stop the replay buffer | toggles the replay buffer (it must be enabled in OBS: Settings ▸ Output ▸ Replay Buffer) |
| save the replay | saves the replay buffer to a file in OBS's own recording folder |
| make the Studio Mode transition | sends the preview scene live, with the transition chosen in OBS (needs Studio Mode) |
| choose the transition | makes one transition (`Cut`, `Fade`, ...) the current one |
| put a scene in the Studio Mode preview | sets the **preview** scene (needs Studio Mode; the scene is not shown live) |
| take a screenshot of the live scene | saves a PNG of the live scene on **this** computer, in `Pictures/KDeck` (see below) |
| switch scene collection | makes another scene collection current |
| switch profile | makes another OBS profile current |
| show or hide a source | toggles one source in one scene (a source is matched by its name **and** the scene it is in) |

These work on the normal press and also on the held and pressed-twice ways of pressing a key.

A scene, an input, a source, a transition, a scene collection and a profile are matched **by name**, exactly as OBS shows it (a fresh
English OBS has the scene `Scene` and the inputs `Mic/Aux` and `Desktop Audio`). **Renaming one in OBS breaks its key**: the key then reports
OBS's own message ("No scene was found by the name of …").

**OBS in another language.** OBS translates the names of what it makes: a Portuguese OBS has the transitions *Cortar* and *Esmaecer*, and its own
names for the audio devices, and the scene it starts with is called *Cena*. Two kinds of key are therefore matched by what the thing *is*, so the
ready-made profiles work in any language:
- a transition key whose name is one of OBS's English standard names (`Cut`, `Fade`, `Swipe`, `Slide`, `Stinger`, `Fade to Color`, `Luma Wipe`, in any
  case) finds the transition of that **kind**, whatever it is called;
- a mute key named `Mic/Aux`, `Mic/Aux 2`, `Mic/Aux 3`, `Mic/Aux 4`, `Desktop Audio` or `Desktop Audio 2` finds the **global audio device** with that role
  in the current scene collection (OBS says which input that is, in every language).

An exact name always wins: a transition you named `Cut` is that one, and an input you named `Mic/Aux` is that input. When nothing matches, the name
goes to OBS as it is and OBS's own message comes back. Everything else (scenes, scene collections, profiles, sources, and any name you chose
yourself) is the person's own text, which no id stands for: choose it from the key editor's list, which shows the names OBS really has.
**Choosing instead of typing.** While KDeck is connected to OBS, the key editor lists what OBS has under the name field (*Choose from
OBS…*), in OBS's own order: its scenes, audio inputs, transitions, scene collections and profiles, and, for a source, the sources of the
scene named above it (choose or type the scene first). The ↻ button asks OBS again. A name can still be typed, and a key can be set up
while OBS is off: the list simply is not there until OBS is reachable.

**The screenshot** is taken of the live scene (the *program* scene) and saved by KDeck on the computer it runs on, as
`KDeck-OBS-<date>-<time>.png` in `Pictures/KDeck` (made if needed; it never overwrites a file) and a desktop notification says where. OBS
is asked for the picture and sends it over the connection, so this also works when OBS runs on another computer. A picture that is too
large (more than 16384 pixels a side) or not a picture is refused.

**Switching scene collection or profile** takes OBS a moment. While it does, KDeck sends OBS nothing (asking OBS things during a switch
can crash it), a key pressed meanwhile says OBS is switching, and when OBS has finished KDeck reads its state again, so the keys of the
new collection are right. A key may name a scene or input that only one collection has.

## Two things OBS does that can look like a fault

Both were seen on a real OBS Studio and are OBS's behaviour, not KDeck's.

**Showing or hiding a source in Studio Mode.** With Studio Mode on, the scene you look at in OBS's preview is a *copy* of the live scene. A source key
changes the source in that copy, so the live program (and the picture a viewer sees) follows only after the next transition: the key's state changes
at once, the program does not. Changes of colour or filters show at once; showing and hiding things waits for the transition. With Studio Mode off the
change is live immediately. A key that makes the Studio Mode transition (see above) is the way to send it.

**The replay buffer saves where it started.** OBS gives the replay buffer the recording folder it has *when the buffer starts*. If you change the
folder (Settings ▸ Output ▸ Recording) while it runs, *Save replay* keeps writing to the old one until the buffer is stopped and started again. *Save
replay* does nothing, and OBS says so, while the buffer is not running: start it first with the replay buffer key (the amber **REPLAY** strip shows
that it is).

## Showing what OBS is doing on the keys

Give a key that controls OBS a **second look** (Look tabs in the key editor: *Look 2*). The key shows look 2 while that is on and look 1
otherwise:

- record, stream, virtual camera, Studio Mode, replay buffer: while it is on;
- scene: while that scene is the live one; preview scene: while it is the preview scene (and Studio Mode is on);
- choose the transition: while that transition is the current one;
- scene collection, profile: while it is the current one;
- source: while the source is shown in that scene;
- mute: while that input is muted.

The keys that only *do* something (save the replay, the Studio Mode transition, the screenshot) have no state and show no second look.
KDeck asks OBS only about what some key of the profile uses (a profile without a replay buffer key never asks about the replay buffer).

KDeck reads OBS's state when it connects and follows OBS's events, so a key stays right when you change things in OBS itself.
While OBS is not connected, every such key shows its first look. It works on every page, not only the one on the deck. Only the
**normal** press of a key shows state. Such a key cannot also *show its next look when pressed* (the two would fight); the editor
and the file both refuse that combination.

### Badges and flashing

The ready-made OBS profiles do not change the key's label or picture when it is on: they put a **badge** over it, a coloured strip with a word across the
top of the key, as the tally lights of broadcast and recording equipment do:

| Badge | Strip | Used for |
|---|---|---|
| `rec` | red, **REC**, flashing | recording |
| `live` | red, **LIVE**, flashing for streaming, steady for the live scene | streaming; the scene on air |
| `buffer` | amber, **REPLAY**, flashing | the replay buffer is running (it is not on air) |
| `preview` | green, **PVW** | the preview scene |
| `muted` | red, **MUTED** | a muted input |
| `on` | blue, **ON** | a mode that is on (virtual camera, Studio Mode, a shown source) |
| `inuse` | blue, **IN USE** | the one of several that is chosen: the transition, scene collection or profile OBS is using |

Red means on air or muted, green the preview, amber something running that is not on air, blue a mode that is on or the one in use; the words never change with the
language, and no two badges differ by colour alone. Only what is *running* flashes (record, stream, replay buffer), once a second. In the key editor
choose a badge under *Badge:* on a look other than the first, and tick *Flash* for it to flash. A look that has a badge and no label and no picture
of its own shows the key's first look with the badge on it. In `deck.json` that is `"looks": [{"badge": "rec", "blink": true}]`.

The flashing is drawn by the daemon only while a deck is connected and a key that flashes is on the page shown. It is not saved or sent to anyone: a
look that flashes is still just that look. The deck loses its pictures when it loses power, so flashing does not wear its memory.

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
reason. Method `ObsList(kind, scene) → as`: the names OBS has, for choosers: `kind` is `scenes`, `inputs`, `transitions`, `collections`,
`profiles` or `sources` (of `scene`, which only `sources` takes). The reply comes when OBS has answered (the bus is not held up
meanwhile); a kind that does not exist or `sources` without a scene is `InvalidArgs`, and OBS not being connected, or OBS refusing, is
`Failed` with the reason. Names that could never be used by a key (blank, with a control character, over the length limit) and repeats
are left out, and at most 1000 are returned.

## Ready-made profiles

The preset chooser on the Deck tab has four for OBS (*Load* replaces your pages with one of them; *Add pages* puts its pages after your own, to have OBS next to your everyday pages) (the ones named *OBS …*): **OBS Studio** (record, stream, virtual camera, Studio Mode,
a scene, the microphone and the desktop sound), **OBS Studio Mode**, **OBS Replay and clips** and **OBS Collections and sources**. They use the
names of a fresh English OBS (`Scene`, `Untitled`, `Video Capture Device`, and the audio devices and the `Cut` and `Fade` transitions, which are found in
any language: see above): in an OBS in another language the scene, scene collection, profile and source keys need their names changed to yours, which
the editor's lists make a matter of a few clicks. They hold no address and no password.

## Not built yet

OBS actions as macro steps; a *target* (program or preview) for the scene key; keys generated from OBS's scene list.

## How it was checked

`tests/tst_obsclient` runs the client against a scripted stand-in for OBS (`tests/fakeobs.h`), with the authentication string worked out
separately in Python so the client's formula is not checked against itself; `tst_obsactions` checks the actions and the key feedback
the same way. The field names of the record, stream and virtual camera answers and events came from a summary of the protocol
document; they were confirmed on 2026-12-09 against a real OBS Studio 33 (remote, with a password): the state read on connect, scenes
switched from OBS and from the keys, mute, Studio Mode and Record in both directions without any key blinking, OBS's own error messages
for an input that does not exist and for a virtual camera that is not available, and losing and regaining the connection. The check also
found that the deck loses a second update that follows the first too closely (see docs/protocol.md), now handled in `DeckManager`.
