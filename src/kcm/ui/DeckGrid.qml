// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import org.kde.kirigami as Kirigami

/// The D200 as it is laid out: three rows of five keys, except that the last row is three keys and the large
/// cell, which is two columns wide.
Item {
    id: grid

    property var model
    property int labelSize: 10
    property int largeLabelSize: 32
    property int labelInset: 16
    property int labelColor: 0xFFFFFF
    property string largeMode: "clock"
    property string largePicture: ""
    property bool twelveHour: false
    property int selectedIndex: -1
    property int dropIndex: -1
    signal cellClicked(int index)
    signal cellDropped(int from, int to)

    readonly property real gap: Kirigami.Units.smallSpacing * 1.5
    readonly property real cellSize: (width - 4 * gap) / 5

    implicitHeight: 3 * cellSize + 2 * gap
    height: implicitHeight

    function cellAt(i) { return repeater.itemAt(i) }

    function homeRect(index) {
        const s = cellSize
        const g = gap
        if (index === 13)
            return Qt.rect(3 * (s + g), 2 * (s + g), 2 * s + g, s)
        return Qt.rect((index % 5) * (s + g), Math.floor(index / 5) * (s + g), s, s)
    }
    // Which key box contains the point, ignoring the one being dragged and the large cell.
    function indexAt(px, py, ignore) {
        for (let i = 0; i < 13; ++i) {
            if (i === ignore)
                continue
            const r = homeRect(i)
            if (px >= r.x && py >= r.y && px < r.x + r.width && py < r.y + r.height)
                return i
        }
        return -1
    }
    function finishDrag(from, px, py) {
        dropIndex = -1
        const to = indexAt(px, py, from)
        if (to >= 0)
            cellDropped(from, to)
    }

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
            labelSize: model.isLarge ? grid.largeLabelSize : grid.labelSize
            labelInset: grid.labelInset
            labelColor: grid.labelColor
            iconPath: model.isLarge ? grid.largePicture : model.iconPath
            largeMode: model.isLarge ? grid.largeMode : ""
            twelveHour: grid.twelveHour
            kind: model.kind
            summary: model.summary
            actionText: model.actionText
            hold: model.hold
            amount: model.amount
            target: model.target
            longKind: model.longKind
            longText: model.longText
            longAmount: model.longAmount
            longTarget: model.longTarget
            doubleKind: model.doubleKind
            doubleText: model.doubleText
            doubleAmount: model.doubleAmount
            doubleTarget: model.doubleTarget
            hasGestures: model.hasGestures
            lookCount: model.lookCount
            looks: model.looks
            cycle: model.cycle
            gestureSummary: model.gestureSummary
            hasContent: model.hasContent
            selected: grid.selectedIndex === model.keyIndex
            dropTarget: grid.dropIndex === model.keyIndex
            width: isLarge ? 2 * grid.cellSize + grid.gap : grid.cellSize
            height: grid.cellSize
            readonly property real slotX: isLarge ? 3 * (grid.cellSize + grid.gap) : (model.keyIndex % 5) * (grid.cellSize + grid.gap)
            readonly property real slotY: (isLarge ? 2 : Math.floor(model.keyIndex / 5)) * (grid.cellSize + grid.gap)
            // Scene positions, so moving the box does not change where the pointer is reported.
            // mapFromItem(null) is the scene. mapFromScene is not callable from QML.
            readonly property point pointerInGrid: grid.mapFromItem(null, pointerSceneX, pointerSceneY)
            readonly property point pressInGrid: grid.mapFromItem(null, pressSceneX, pressSceneY)
            x: dragging ? slotX + pointerInGrid.x - pressInGrid.x : slotX
            y: dragging ? slotY + pointerInGrid.y - pressInGrid.y : slotY
            z: dragging ? 2 : 0
            opacity: dragging ? 0.92 : 1
            onClicked: grid.cellClicked(model.keyIndex)
            onDragHover: (x, y) => {
                const p = grid.mapFromItem(null, x, y)
                grid.dropIndex = grid.indexAt(p.x, p.y, model.keyIndex)
            }
            onDropped: (x, y) => {
                const p = grid.mapFromItem(null, x, y)
                grid.finishDrag(model.keyIndex, p.x, p.y)
            }
        }
    }
}
