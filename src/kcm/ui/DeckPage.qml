// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// The pages, the deck as it is laid out, and the editor for the selected key.
ColumnLayout {
    id: dp
    objectName: "deckPage"
    property var editor
    property var daemon
    property int selectedKey: -1

    spacing: Kirigami.Units.largeSpacing

    // Another page has other keys: forget which one was selected.
    Connections {
        target: dp.editor
        function onSelectedPageChanged() { dp.selectedKey = -1 }
    }

    PageControls {
        Layout.fillWidth: true
        editor: dp.editor
        daemon: dp.daemon
    }
    DeckGrid {
        id: deck
        Layout.fillWidth: true
        model: dp.editor.keys
        selectedIndex: dp.selectedKey
        onCellClicked: index => dp.selectedKey = index
    }
    QQC2.Label {
        objectName: "keySummary"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        readonly property var cell: dp.selectedKey >= 0 ? deck.cellAt(dp.selectedKey) : null
        text: !cell ? i18n("Select a key to change what it shows and does.")
              : (cell.isLarge ? i18n("Large cell") : i18n("Key %1", cell.cellIndex + 1))
                + (cell.label !== "" ? " · " + cell.label : "")
                + "\n" + (cell.summary !== "" ? cell.summary : i18n("Does nothing"))
    }
    Kirigami.Separator { Layout.fillWidth: true; visible: editorPanel.visible }
    KeyEditor {
        id: editorPanel
        Layout.fillWidth: true
        editor: dp.editor
        cell: dp.selectedKey >= 0 ? deck.cellAt(dp.selectedKey) : null
    }
}
