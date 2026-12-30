# Changelog

All notable changes are listed here, newest first. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

## [0.9.2] - 2026-12-30

### Fixed
- **The Settings tab fits its window again.** A long note made the form wider than the panel, so the brightness value and the font box ran off the
  edge. The brightness slider also no longer draws a tick for each of its hundred steps.

## [0.9.1] - 2026-12-30

### Fixed
- **The package builds on Fedora 44 again.** A test could miss a short disconnection and failed the build; the program itself is unchanged.

## [0.9.0] - 2026-12-30

### Added
- **The deck goes dark while the screen is locked.** It follows KDE's screen locker, and the light and page come back on unlock. The switch is
  *Turn the deck off while the screen is locked* in Settings, on by default; your saved brightness is not changed.

### Changed
- **Keys do nothing while the screen is locked**, with that switch on or off, and anything half done (a macro, a text being typed, a pending long
  press) is dropped when the screen locks.

## [0.8.0] - 2026-12-24

### Added
- **Simplified and Traditional Chinese** (zh_CN, zh_TW) for the control panel, the daemon, the menu entry and the application description,
  contributed by guoyunhe.

## [0.7.2] - 2026-12-14

### Changed
- **The Mute and Mic mute keys of the Everyday profile's Media page show their state.** They sent the plain media keys with a fixed crossed icon, so the
  picture never followed the sound. They are now the audio actions (every speaker, every microphone) with the same icons as the Meetings pages and the
  red MUTED strip while muted. An existing profile keeps its own keys: load the preset again, or change the two keys' action to *Microphone/Speakers:
  mute or unmute* and give them a second look with the *muted* badge.

## [0.7.1] - 2026-12-14

### Fixed
- **The microphone and speakers keys now act on every real microphone or speaker, not only the default one.** A call on another device (a USB
  microphone while the default is the laptop's) was not muted. A press mutes all of them when any is live and unmutes all when every one is muted, and the
  key shows muted only when all are. The devices are listed with `pactl`; without it the keys fall back to the default device through `wpctl`.
- **Leaving a window with a per-application rule no longer strands the deck on the rule's page** when that page was already showing (the person had
  pressed its key by hand): the deck now goes back to the start page. A folder open on that page still keeps its way back.

## [0.7.0] - 2026-12-12

### Added
- **Mute the system's microphone or speakers** with a key (`{"type": "audio", "op": "micmute"}` or `"speakermute"`; *Microphone: mute or unmute* in the
  key editor). It acts on the default device through PipeWire (`wpctl`), so it works for every program at once, whichever window has the focus, and the
  key shows the state (give it a second look, for instance the MUTED badge) and follows a mute made elsewhere (`pactl subscribe`). The daemon looks at the
  sound system only while a key uses it. See [docs/meetings.md](docs/meetings.md).
- A ready-made **Meetings** profile: the two mute keys, and pages for Google Meet, Microsoft Teams and Slack with their own keyboard shortcuts that come up
  by themselves when the call's window has the focus (rules by window title or application).
- Brazilian Portuguese for the files the desktop reads directly: the desktop entry, the notification names (`kdeck.notifyrc`), the panel's plugin
  description and keywords, and the AppStream summary and description (software centres). `tst_translations` fails if one of them loses its translation.
- `docs/obs.md` explains two things OBS does that can look like a fault: showing or hiding a source in Studio Mode reaches the program only after the next
  transition, and the replay buffer saves to the folder it had when it started.

- **Proper icons for the ready-made profiles.** KDeck now installs its own theme icons (named `kdeck.mic`, `kdeck.obs_studio` ...: no dash, so the desktop's icon fallback cannot replace one that is missing with KDeck's own icon): a consistent set of glyphs (microphone, speakers, camera, raised
  hand, hang-up, headset, home; Google's Material Symbols, Apache-2.0) and the marks of OBS Studio, Google Meet, Microsoft Teams and Slack (trademarks of
  their owners, public-domain artwork; see `docs/icons.md` and `LICENSES/LicenseRef-Trademark-Logo.txt`). The Meetings profile uses them; its Home has a logo
  per program that shows the program's keys and, held, opens it. A profile can name the picture of the folder key that *Add pages* makes for it
  (`"icon"`): the OBS profiles have a folder with the OBS mark on it (`kdeck.obs_folder`) and Meetings a headset, instead of the generic folder.

- An **Icon name** field in the key editor (and for the large cell), under the *Icon…* and *Picture…* buttons: type the name of a theme icon, such as `kdeck.home`
  or a chain `kdeck.home|go-home`, for an icon that the chooser does not list. It shows the name of the icon the key has and follows the key and look chosen.

### Changed
- The Home keys of the Everyday profile have KDeck's house (`kdeck.home`, with the theme's as the fallback), like the Meetings profile's, instead of the
  theme's multi-coloured one. A test keeps every Home key of the ready-made profiles the same.

### Fixed
- The Meetings profile's pages now come up for what a real desktop reports: the installed Google Meet web app (a window titled just `Google Meet`; a tab is
  `Meet - <code>`) and Slack in a browser (titles ending in `- Slack`), besides the Slack application. A profile you added earlier needs these rules on the
  Applications tab (window title contains `Google Meet`, page Google Meet; window title contains `- Slack`, page Slack). A test runs the rules against window
  forms recorded on a real desktop.
- Loading a ready-made profile, and *Add pages*, dropped the profile's own per-application rules. They are kept now (Load keeps those that name its pages;
  Add pages puts them after yours, naming the pages under their new ids, and refuses when there is no room for them).
- The daemon could send two updates to the deck closer together than the deck can take (it loses a key update that follows another by about 5 to 40 ms:
  measured). Now the gap of 100 ms is kept between all of them: a key coming back from its highlight, an edit that was already waiting, the rest of a
  page when a key is pressed during its wipe, and the columns of a wipe (a transition time under 100 ms is now 100 ms). Found with a test that models such a
  deck. It is not known whether this was the cause of a key seen once stuck on its old text until Apply: that did not come back on the deck.

## [0.6.1] - 2026-12-11

### Changed
- A scene collection, profile or transition key that is the one OBS is using now shows a blue **IN USE** badge instead of ON: these are not switches,
  and ON said little. ON stays for virtual camera, Studio Mode and a shown source. (New badge name `inuse` in `deck.json`.)

## [0.6.0] - 2026-12-11

### Changed
- Keys that name OBS's standard transitions (`Cut`, `Fade`, `Swipe`, ...) and its global audio devices (`Mic/Aux`, `Desktop Audio`, ...) now work in an OBS
  in any language: they are matched by the transition's kind and the device's role, which OBS reports in every language, unless a name matches exactly
  (a Portuguese OBS calls them Cortar, Esmaecer and its own names). The ready-made OBS profiles use them. Scenes, scene collections, profiles and sources
  have no such id and stay matched by name.

### Added
- **Badges and flashing.** A look can carry a badge, a coloured strip with a word across the top of the key (REC, LIVE, PVW, ON, MUTED, REPLAY),
  and may flash it once a second. The ready-made OBS profiles use them instead of changing the label and picture: Record, Stream and the replay buffer
  flash (red, red, amber), the live scene is steady red, the preview scene steady green, a muted input red, and any other mode that is on blue. A look
  with a badge and nothing else keeps the key's own label and picture. The key editor has a *Badge* chooser, a *Flash* box and a preview. The flashing
  is drawn by the daemon only while a deck is connected and a flashing key is on the page; it is never saved or sent over D-Bus. In `deck.json`:
  `"looks": [{"badge": "rec", "blink": true}]`. The badge words are not translated.
- **Add pages** next to *Load* in the ready-made profile list: the pages of a profile are put after the person's own instead of replacing
  them. Their settings, the page shown first and their rules stay; a page whose id is taken gets another one and the links between the
  new pages follow it. A checkbox puts a key for them on the page shown first (on its first free key): it opens the new pages as a folder,
  and the folder gets Back keys unless it has a way back of its own. If there is no room for the keys nothing changes and the panel says so.

## [0.5.0] - 2026-12-10

The first public release.

### Added
- A System Settings module, **Streamdeck**, and a tray daemon, `kdeck-daemon`, for the Ulanzi D200: the deck drawn as it is, pages as
  tabs, drag and drop to swap keys, and *Apply* to send the changes.
- Pages, page keys (next, previous, back, go to, open as a folder), a page shown first, and **pages that follow the focused
  application** (rules edited on the Applications tab, on KDE Plasma through KWin).
- Labels and pictures for every key: a picture file or an icon from the desktop's theme; up to eight looks per key; the large cell as
  a clock, the machine's stats, or a picture.
- Key actions: key combinations, mouse clicks and scrolling, commands, macros, typed text, web addresses and files, applications and
  notifications, each on a press, a long press or a double press.
- **OBS Studio control** through its own WebSocket server: record, stream, virtual camera, replay buffer, save the replay, Studio Mode and
  its transition, scenes, the preview scene, transitions, scene collections, profiles, source visibility, mute and a screenshot of the live
  scene, with the state shown on the keys. The key editor lists the scenes, inputs, transitions, collections, profiles and sources that OBS
  has.
- Ready-made profiles: **Everyday** (starts on a Home page with a key for each group and the notification test as a folder), a
  notification test, and four for OBS. Import of profiles made with Ulanzi's own software.
- Press feedback and a page-change wipe on the keys, a tray icon that says what the deck is doing, and desktop notifications that say
  why an action failed.
- Brazilian Portuguese; a test fails when a language falls behind the program's texts.
- Packages for openSUSE (Tumbleweed, Slowroll, Leap 16.0 and 16.1), Fedora 43 and 44, Debian 13, Ubuntu 25.10 and 26.04 and Arch,
  built on the openSUSE Build Service.

### Notes
- Developed and tested on one D200 with firmware 5.3.1. The protocol is documented in `docs/protocol.md`; other firmware versions and
  models are untested.
- The profile that a new installation starts with does not control OBS, so KDeck does not look for OBS where it is not used.
