// SPDX-FileCopyrightText: 2026 KDeck contributors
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

    PresetPicker {
        Layout.fillWidth: true
        editor: dp.editor
    }
    StudioImportBar {
        Layout.fillWidth: true
        editor: dp.editor
    }
    PageControls {
        Layout.fillWidth: true
        editor: dp.editor
        daemon: dp.daemon
    }
    DeckGrid {
        id: deck
        objectName: "deckGrid"
        Layout.fillWidth: true
        Layout.maximumWidth: Kirigami.Units.gridUnit * 28 // keys need not be huge; this keeps the editor in view
        Layout.alignment: Qt.AlignHCenter
        model: dp.editor.keys
        labelSize: dp.editor.fontSize
        largeLabelSize: dp.editor.largeCellLabelSize
        labelInset: dp.editor.labelInset
        labelColor: dp.editor.fontColor
        largeMode: dp.editor.largeCell
        largePicture: dp.editor.largeCellPicture
        twelveHour: dp.editor.largeCellTwelveHour
        selectedIndex: dp.selectedKey
        onCellClicked: index => dp.selectedKey = index
        onCellDropped: (from, to) => {
            dp.editor.moveKey(from, to)
            if (dp.selectedKey === from)
                dp.selectedKey = to
            else if (dp.selectedKey === to)
                dp.selectedKey = from
        }
    }
    QQC2.Label {
        objectName: "keyHint"
        Layout.fillWidth: true
        visible: dp.selectedKey < 0
        horizontalAlignment: Text.AlignHCenter
        text: i18n("Select a key to change what it shows and does. Drag a key onto another to swap them.")
        color: Kirigami.Theme.disabledTextColor
    }
    Kirigami.Separator { Layout.fillWidth: true; visible: editorPanel.visible }
    KeyEditor {
        id: editorPanel
        Layout.fillWidth: true
        editor: dp.editor
        daemon: dp.daemon
        cell: dp.selectedKey >= 0 ? deck.cellAt(dp.selectedKey) : null
    }
}
