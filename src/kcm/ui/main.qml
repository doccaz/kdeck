// SPDX-FileCopyrightText: 2026 Kulanzi contributors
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
    property int selectedKey: -1

    // Another page has other keys: forget which one was selected.
    Connections {
        target: root.editor
        function onSelectedPageChanged() { root.selectedKey = -1 }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            objectName: "daemonMissing"
            Layout.fillWidth: true
            visible: !root.daemon.running
            type: Kirigami.MessageType.Warning
            text: i18n("The Kulanzi daemon is not running, so the deck cannot be changed. Start it from the application menu, or run kulanzi-daemon.")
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

        // The pages
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: root.editor.pages
                delegate: QQC2.ToolButton {
                    objectName: "pageChip"
                    required property var model
                    text: model.name !== "" ? model.name : model.pageId
                    checkable: true
                    checked: model.isSelected
                    icon.name: root.daemon.currentPage === model.pageId ? "media-playback-start" : (model.isStart ? "bookmark-new" : "")
                    onClicked: root.editor.selectPage(model.pageId)
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: root.daemon.currentPage === model.pageId ? i18n("Showing on the deck now") : (model.isStart ? i18n("Shown first") : "")
                }
            }
        }

        DeckGrid {
            id: deck
            Layout.fillWidth: true
            model: root.editor.keys
            selectedIndex: root.selectedKey
            onCellClicked: index => root.selectedKey = index
        }

        QQC2.Label {
            objectName: "keySummary"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            readonly property var cell: root.selectedKey >= 0 ? deck.cellAt(root.selectedKey) : null
            text: !cell ? i18n("Select a key to see what it does.")
                  : (cell.isLarge ? i18n("Large cell") : i18n("Key %1", cell.cellIndex + 1))
                    + (cell.label !== "" ? " · " + cell.label : "")
                    + "\n" + (cell.summary !== "" ? cell.summary : i18n("Does nothing"))
        }
    }
}
