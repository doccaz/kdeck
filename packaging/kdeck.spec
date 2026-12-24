#
# spec file for package kdeck
#
# Copyright (c) 2026 Erico Mendonca
#
# All modifications and additions to the file contributed by third parties
# remain the property of their copyright owners, unless otherwise agreed
# upon. The license for this file, and modifications and additions to the
# file, is the same license as for the pristine package itself (unless the
# license for the pristine package is not an Open Source License, in which
# case the license is the MIT License). An "Open Source License" is a
# license that conforms to the Open Source Definition (Version 1.9)
# published by the Open Source Initiative.

# Please submit bugfixes or comments via https://bugs.opensuse.org/
#

# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# One spec for openSUSE (Tumbleweed, Leap, Slowroll) and Fedora; OBS picks the distribution.

Name:           kdeck
Version:        0.8.0
Release:        0
Summary:        Pages, key actions and OBS Studio control for the Ulanzi Stream Deck D200
License:        GPL-2.0-only OR GPL-3.0-only
URL:            https://github.com/doccaz/kdeck
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  cmake >= 3.20
BuildRequires:  gcc-c++
BuildRequires:  pkgconfig
BuildRequires:  extra-cmake-modules
BuildRequires:  cmake(Qt6Core) >= 6.6
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Qml)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  cmake(Qt6WebSockets)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6DBusAddons)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6KCMUtils)
BuildRequires:  cmake(KF6Kirigami)
BuildRequires:  cmake(KF6Notifications)
BuildRequires:  cmake(KF6StatusNotifierItem)
BuildRequires:  pkgconfig(zlib)
BuildRequires:  systemd-rpm-macros
%if 0%{?suse_version}
# the translation tests extract a message template and compile a catalogue
BuildRequires:  gettext-tools
# the tests draw key labels: with no font installed every label is blank and a change of page changes nothing to upload
BuildRequires:  dejavu-fonts
BuildRequires:  udev
BuildRequires:  AppStream
BuildRequires:  fdupes
# for %%check: a session bus for the D-Bus tests
BuildRequires:  dbus-1-daemon
Requires:       qt6-declarative-imports
Requires:       kf6-kirigami-imports
Requires:       kf6-kcmutils-imports
# pictures in WebP, in profiles imported from Ulanzi's software
Recommends:     qt6-imageformats
# typed text goes through Klipper; per-application pages need KWin's scripting
Recommends:     plasma6-workspace
Recommends:     kwin6
%else
# (on Fedora the gettext tools are in the package called gettext)
BuildRequires:  gettext
BuildRequires:  dejavu-sans-fonts
BuildRequires:  systemd-udev
BuildRequires:  appstream
BuildRequires:  dbus-daemon
Requires:       qt6-qtdeclarative
Requires:       kf6-kirigami
Recommends:     qt6-qtimageformats
Recommends:     plasma-workspace
Recommends:     kwin
%endif
# the microphone and speaker mute keys run wpctl (WirePlumber's tool); pactl (pulseaudio-utils, which PipeWire's pulse server answers) tells KDeck at once
# when something else changes the mute
Recommends:     wireplumber
Recommends:     pulseaudio-utils

%description
KDeck adds a "Streamdeck" page to System Settings and a tray daemon that drives
the Ulanzi D200 stream controller: pages of keys with your own labels and
pictures, page keys and folders, pages that follow the focused application,
actions on a press, a long press and a double press (key combinations, clicks,
scrolling, commands, macros, typed text, addresses, applications,
notifications), several pictures on one key, ready-made profiles, import of
profiles made with Ulanzi's own software, and control of OBS Studio through its
WebSocket server with the state of OBS shown on the keys.

KDeck is an independent project, not affiliated with Ulanzi.

%prep
%autosetup

%build
%cmake -DBUILD_TESTING=ON
%cmake_build

%install
%cmake_install
%find_lang %{name} --all-name
%if 0%{?suse_version}
# the panel's QML reads the same catalogue under the name kcm_kdeck (see docs/translating.md): one file, linked
%fdupes %{buildroot}%{_datadir}/locale
%endif

%check
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/org.kde.kdeck.metainfo.xml
# The unit tests, with a session bus for the D-Bus ones and no display. Left out: the QML tests and the ones that load the
# real panel (tst_kcmqml, tst_kcmdomain_*: they need the QML modules at build time), the install-layout and packaging checks (they look at the source tree) and the daemon
# start check (it starts the built daemon).
export QT_QPA_PLATFORM=offscreen
# the translation tests need a real locale: gettext ignores the language list in the C locale (they skip themselves without one)
export LC_ALL=en_US.UTF-8
# %%ctest is a multi-line shell snippet (openSUSE: `cd build && ctest ...`), so it goes in a script that runs under the bus.
cat > %{_builddir}/run-tests.sh <<'EOT'
%ctest --exclude-regex '^(tst_kcmqml|tst_kcmdomain_program|tst_kcmdomain_plugin|daemon_smoke|install_layout|packaging_consistency)$'
EOT
dbus-run-session -- bash -e %{_builddir}/run-tests.sh

%post
%udev_rules_update
%systemd_user_post kdeck-daemon.service

%postun
%udev_rules_update
%systemd_user_postun_with_restart kdeck-daemon.service

%files -f %{name}.lang
%license LICENSES/*
%doc README.md docs/obs.md docs/meetings.md docs/icons.md docs/translating.md
%{_bindir}/kdeck-daemon
%{_userunitdir}/kdeck-daemon.service
# lets whoever sits at the active seat open the deck's hidraw node (uaccess)
%{_prefix}/lib/udev/rules.d/70-ulanzi-d200.rules
# and /dev/uinput, which the key actions need for their virtual keyboard and mouse
%{_prefix}/lib/udev/rules.d/70-kdeck-uinput.rules
%{_datadir}/applications/org.kde.kdeck.desktop
%{_datadir}/applications/kcm_kdeck.desktop
%{_datadir}/icons/hicolor/scalable/apps/kdeck.svg
# the icons of the ready-made profiles: glyphs, and the logos of OBS Studio, Google Meet, Microsoft Teams and Slack (trademarks of their owners)
%{_datadir}/icons/hicolor/scalable/actions/kdeck.*.svg
%{_datadir}/icons/hicolor/scalable/apps/kdeck.*.svg
%{_datadir}/icons/hicolor/symbolic/apps/kdeck-symbolic.svg
%{_datadir}/knotifications6/kdeck.notifyrc
%{_datadir}/kdeck/
%{_datadir}/metainfo/org.kde.kdeck.metainfo.xml
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_kdeck.so

