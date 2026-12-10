# Changelog

All notable changes are listed here, newest first. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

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
