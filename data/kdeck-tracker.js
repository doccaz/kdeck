// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// KWin script loaded by kdeck-daemon: reports the focused window (and its title, which
// matters for web apps such as Onshape in a browser) to the daemon over D-Bus.
// Read-only: it never changes windows, only observes them.

var SERVICE = "org.kde.kdeck";
var PATH = "/KDeck";
var IFACE = "org.kde.kdeck.Daemon";

var current = null;

function report(w) {
    callDBus(SERVICE, PATH, IFACE, "ActiveWindowChanged",
             (w && w.desktopFileName) || "",
             (w && w.resourceClass) || "",
             (w && w.caption) || "");
}

function onCaptionChanged() {
    report(current);
}

function onActivated(w) {
    if (current && current.captionChanged) {
        current.captionChanged.disconnect(onCaptionChanged);
    }
    current = w || null;
    if (current && current.captionChanged) {
        current.captionChanged.connect(onCaptionChanged);
    }
    report(current);
}

workspace.windowActivated.connect(onActivated);
onActivated(workspace.activeWindow);
