// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import org.kde.kirigami as Kirigami

/// The D200 as it is laid out: three rows of five keys, except that the last row is three keys and the large
/// cell, which is two columns wide.
Item {
    id: grid

    property var model
    property int selectedIndex: -1
    signal cellClicked(int index)

    readonly property real gap: Kirigami.Units.smallSpacing * 1.5
    readonly property real cellSize: (width - 4 * gap) / 5

    implicitHeight: 3 * cellSize + 2 * gap
    height: implicitHeight

    function cellAt(i) { return repeater.itemAt(i) }

    Rectangle { // the body of the device
        anchors.fill: parent
        anchors.margins: -Kirigami.Units.smallSpacing
        radius: Kirigami.Units.smallSpacing * 2
        color: "#1b1e20"
        z: -1
    }
    Repeater {
        id: repeater
        model: grid.model
        delegate: KeyCell {
            required property var model
            cellIndex: model.keyIndex
            isLarge: model.isLarge
            label: model.text
            iconPath: model.iconPath
            kind: model.kind
            summary: model.summary
            actionText: model.actionText
            hold: model.hold
            amount: model.amount
            target: model.target
            hasContent: model.hasContent
            selected: grid.selectedIndex === model.keyIndex
            x: isLarge ? 3 * (grid.cellSize + grid.gap) : (model.keyIndex % 5) * (grid.cellSize + grid.gap)
            y: (isLarge ? 2 : Math.floor(model.keyIndex / 5)) * (grid.cellSize + grid.gap)
            width: isLarge ? 2 * grid.cellSize + grid.gap : grid.cellSize
            height: grid.cellSize
            onClicked: grid.cellClicked(model.keyIndex)
        }
    }
}
