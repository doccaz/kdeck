// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: root

    readonly property var editor: kcm.editor
    readonly property var daemon: kcm.daemon
    property alias selectedKey: deckPage.selectedKey

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            objectName: "daemonMissing"
            Layout.fillWidth: true
            visible: !root.daemon.running
            type: Kirigami.MessageType.Warning
            text: i18n("The KDeck daemon is not running, so the deck cannot be changed. Start it from the application menu, or run kdeck-daemon.")
        }
        Kirigami.InlineMessage {
            objectName: "noDevice"
            Layout.fillWidth: true
            visible: root.daemon.running && !root.daemon.connected
            type: Kirigami.MessageType.Information
            text: i18n("No Ulanzi D200 is connected. Your changes are kept and will be sent when it is plugged in.")
        }
        Kirigami.InlineMessage {
            objectName: "daemonError"
            Layout.fillWidth: true
            visible: root.daemon.lastError !== ""
            type: Kirigami.MessageType.Error
            text: root.daemon.lastError
        }
        Kirigami.InlineMessage {
            objectName: "actionsError"
            Layout.fillWidth: true
            visible: root.daemon.actionsError !== ""
            type: Kirigami.MessageType.Warning
            text: i18n("Key actions cannot run: %1", root.daemon.actionsError)
        }
        Kirigami.InlineMessage {
            objectName: "saveError"
            Layout.fillWidth: true
            visible: kcm.saveError !== ""
            type: Kirigami.MessageType.Error
            text: i18n("Could not apply: %1", kcm.saveError)
        }
        Kirigami.InlineMessage {
            objectName: "externalChange"
            Layout.fillWidth: true
            visible: root.editor.externalChange
            type: Kirigami.MessageType.Warning
            text: i18n("The deck was changed by something else while you had unsaved edits. Applying will replace that change.")
            actions: [
                Kirigami.Action {
                    text: i18n("Discard my changes")
                    icon.name: "edit-undo"
                    onTriggered: root.editor.revert()
                }
            ]
        }

        QQC2.Label {
            objectName: "deviceStatus"
            Layout.fillWidth: true
            visible: root.daemon.connected
            text: i18n("Connected: %1", root.daemon.devicePath)
            color: Kirigami.Theme.positiveTextColor
        }

        QQC2.TabBar {
            id: tabs
            Layout.fillWidth: true
            QQC2.TabButton { objectName: "deckTab"; text: i18n("Deck") }
            QQC2.TabButton { objectName: "appsTab"; text: i18n("Applications") }
            QQC2.TabButton { objectName: "settingsTab"; text: i18n("Settings") }
        }
        StackLayout {
            Layout.fillWidth: true
            currentIndex: tabs.currentIndex
            DeckPage {
                id: deckPage
                editor: root.editor
                daemon: root.daemon
            }
            AppsPage {
                editor: root.editor
            }
            SettingsPage {
                editor: root.editor
                daemon: root.daemon
            }
        }
    }
}
