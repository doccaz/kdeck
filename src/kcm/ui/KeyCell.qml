// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

/// One cell of the deck as the device shows it: black, the picture, the label at the bottom. A small badge says
/// what pressing it does.
Rectangle {
    id: cell
    objectName: "keyCell"

    property int cellIndex: 0
    property bool isLarge: false
    property string label: ""
    property int labelSize: 10
    property int labelInset: 16
    property int labelColor: 0xFFFFFF
    property string iconPath: ""
    property string largeMode: ""
    property bool twelveHour: false
    property string kind: "none"
    property string summary: ""
    property string actionText: ""
    property bool hold: false
    property int amount: 1
    property string target: ""
    // the long press and the double press, described like the normal one
    property string longKind: "none"
    property string longText: ""
    property int longAmount: 1
    property string longTarget: ""
    property string doubleKind: "none"
    property string doubleText: ""
    property int doubleAmount: 1
    property string doubleTarget: ""
    property bool hasGestures: false
    // the key's looks: how many in all, the extra ones ({text, iconPath}) and whether pressing the key moves on to the next. The cell
    // itself always shows look 1.
    property int lookCount: 1
    property var looks: []
    property bool cycle: false
    property string gestureSummary: ""
    property bool hasContent: false
    property bool selected: false
    property bool dropTarget: false
    readonly property bool dragging: drag.active
    readonly property real pointerSceneX: drag.centroid.scenePosition.x
    readonly property real pointerSceneY: drag.centroid.scenePosition.y
    readonly property real pressSceneX: drag.centroid.scenePressPosition.x
    readonly property real pressSceneY: drag.centroid.scenePressPosition.y
    signal clicked()
    signal dragHover(real x, real y)
    signal dropped(real x, real y)

    color: "black"
    radius: Kirigami.Units.smallSpacing
    border.width: (selected || dropTarget) ? 3 : 1
    border.color: dropTarget ? Kirigami.Theme.positiveTextColor
                  : (selected ? Kirigami.Theme.highlightColor : (hover.hovered ? Kirigami.Theme.hoverColor : "#3a3f44"))

    function badgeIcon(k) {
        switch (k) {
        case "keys": return "input-keyboard"
        case "click": case "scroll": return "input-mouse"
        case "run": return "system-run"
        case "notify": return "preferences-desktop-notification"
        case "text": return "insert-text"
        case "open": return "document-open"
        case "launch": return "applications-other"
        case "macro": return "media-playlist-repeat"
        case "next": return "go-next"
        case "prev": return "go-previous"
        case "back": return "go-up"
        case "goto": return "go-jump"
        case "folder": return "folder"
        }
        if (k.indexOf("obs-") === 0)
            return "camera-video"
        return ""
    }

    // An icon from the desktop's theme ("theme:name", optionally "theme:name|fallback"), or a picture file.
    readonly property bool hasThemeIcon: iconPath.indexOf("theme:") === 0
    readonly property var themeNames: hasThemeIcon ? iconPath.substring(6).split("|").filter(n => n.trim() !== "") : []
    readonly property string themeIconName: themeNames.length > 0 ? themeNames[0].trim() : ""
    readonly property string themeIconFallback: themeNames.length > 1 ? themeNames[1].trim() : ""
    // The large cell's label size is pixels on its 196-tall picture. The preview cell is that picture, scaled.
    readonly property int pictureHeight: 196
    function picturePx(px) { return Math.max(1, Math.round(px * height / pictureHeight)) }
    readonly property int labelBottomMargin: picturePx(labelInset)
    readonly property int shownLabelSize: isLarge
        ? Math.min(Math.round(height * 0.85), picturePx(labelSize))
        : Math.max(8, Math.min(Math.round(height / 2), labelSize))
    readonly property bool showsDigital: isLarge && largeMode.indexOf("digital") === 0
    readonly property bool showsClockFace: isLarge && largeMode === "clock"
    readonly property bool showsStats: isLarge && largeMode === "stats"
    readonly property string clockText: {
        if (!showsDigital)
            return ""
        const t = twelveHour ? Qt.formatTime(clock.now, "h:mm AP") : Qt.formatTime(clock.now, "HH:mm")
        const date = Qt.formatDate(clock.now, "yyyy/MM/dd")
        const day = Qt.formatDate(clock.now, "ddd")
        if (largeMode === "digital-datetime")
            return date + "\n" + t + "\n" + day
        if (largeMode === "digital-date")
            return t + "\n" + date
        if (largeMode === "digital-weekday")
            return t + "\n" + day
        return t
    }

    QtObject {
        id: clock
        property date now: new Date()
    }
    Timer {
        interval: 1000
        repeat: true
        running: cell.showsClockFace || cell.showsDigital
        onTriggered: clock.now = new Date()
        onRunningChanged: if (running) clock.now = new Date()
    }

    Kirigami.Icon { // like on the deck: with a label the icon sits higher and smaller, leaving room for the text
        objectName: "themeIcon"
        visible: cell.hasThemeIcon && cell.themeIconName !== ""
        source: cell.themeIconName
        fallback: cell.themeIconFallback
        width: cell.isLarge ? cell.height * 0.62 : cell.height * (cell.label !== "" ? 0.55 : 0.72)
        height: width
        x: (cell.width - width) / 2
        y: cell.isLarge || cell.label === "" ? (cell.height - height) / 2 : cell.height * 0.07
    }
    Image {
        objectName: "fileIcon"
        anchors.fill: parent
        anchors.margins: 2
        visible: cell.iconPath !== "" && !cell.hasThemeIcon
        source: visible ? "file://" + cell.iconPath : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
    Item { // the analog dial the deck draws over the picture
        id: face
        visible: cell.showsClockFace
        anchors.centerIn: parent
        anchors.verticalCenterOffset: cell.label !== "" ? -cell.height * 0.06 : 0
        width: Math.min(cell.width * 0.42, cell.height * 0.72)
        height: width
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.color: "#e8eef2"
            border.width: Math.max(1, width / 28)
        }
        Rectangle {
            id: hourHand
            width: Math.max(2, face.width / 16)
            height: face.height * 0.26
            radius: width / 2
            color: "#e8eef2"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.verticalCenter
            transform: Rotation {
                origin.x: hourHand.width / 2
                origin.y: hourHand.height
                angle: (clock.now.getHours() % 12) * 30 + clock.now.getMinutes() * 0.5
            }
        }
        Rectangle {
            id: minuteHand
            width: Math.max(1, face.width / 22)
            height: face.height * 0.36
            radius: width / 2
            color: "#e8eef2"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.verticalCenter
            transform: Rotation {
                origin.x: minuteHand.width / 2
                origin.y: minuteHand.height
                angle: clock.now.getMinutes() * 6 + clock.now.getSeconds() * 0.1
            }
        }
    }
    Column {
        id: digital
        visible: cell.showsDigital
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: cell.label !== "" ? -cell.height * 0.08 : 0
        anchors.leftMargin: Kirigami.Units.smallSpacing
        anchors.rightMargin: Kirigami.Units.smallSpacing
        spacing: 0
        QQC2.Label {
            visible: cell.largeMode === "digital-datetime"
            width: digital.width
            horizontalAlignment: Text.AlignHCenter
            text: Qt.formatDate(clock.now, "yyyy/MM/dd")
            color: "#e8eef2"
            font.pixelSize: cell.picturePx(16)
        }
        QQC2.Label {
            objectName: "largeCellClock"
            width: digital.width
            horizontalAlignment: Text.AlignHCenter
            text: cell.twelveHour ? Qt.formatTime(clock.now, "h:mm AP") : Qt.formatTime(clock.now, "HH:mm")
            color: "#e8eef2"
            font.bold: true
            font.pixelSize: cell.picturePx(cell.largeMode === "digital" ? 28 : 22)
        }
        QQC2.Label {
            visible: cell.largeMode === "digital-date" || cell.largeMode === "digital-datetime"
            width: digital.width
            horizontalAlignment: Text.AlignHCenter
            text: cell.largeMode === "digital-datetime" ? Qt.formatDate(clock.now, "ddd") : Qt.formatDate(clock.now, "yyyy/MM/dd")
            color: "#e8eef2"
            font.pixelSize: cell.picturePx(16)
        }
        QQC2.Label {
            visible: cell.largeMode === "digital-weekday"
            width: digital.width
            horizontalAlignment: Text.AlignHCenter
            text: Qt.formatDate(clock.now, "ddd")
            color: "#e8eef2"
            font.pixelSize: cell.picturePx(16)
        }
    }
    Column {
        visible: cell.showsStats
        anchors.centerIn: parent
        spacing: 0
        QQC2.Label { text: "CPU"; color: "#e8eef2"; font.pixelSize: cell.picturePx(16); font.bold: true }
        QQC2.Label { text: "MEM"; color: "#e8eef2"; font.pixelSize: cell.picturePx(16); font.bold: true }
        QQC2.Label { text: "GPU"; color: "#e8eef2"; font.pixelSize: cell.picturePx(16); font.bold: true }
    }
    QQC2.Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Kirigami.Units.smallSpacing
        anchors.rightMargin: Kirigami.Units.smallSpacing
        anchors.bottomMargin: cell.labelBottomMargin
        visible: cell.label !== ""
        text: cell.label
        color: "#" + ("000000" + cell.labelColor.toString(16)).slice(-6)
        horizontalAlignment: cell.isLarge ? Text.AlignRight : Text.AlignHCenter
        elide: Text.ElideRight
        font.pixelSize: cell.shownLabelSize
        font.bold: true
    }
    QQC2.Label { // an empty cell: say so, faintly (the large cell cannot be drawn on yet)
        anchors.centerIn: parent
        visible: cell.isLarge ? (cell.label === "" && cell.iconPath === "" && !cell.showsClockFace && !cell.showsDigital && !cell.showsStats) : !cell.hasContent
        text: cell.isLarge ? i18n("Large cell") : String(cell.cellIndex + 1)
        color: "#555b61"
        font.pixelSize: Math.max(9, cell.height / 6)
    }
    Kirigami.Icon {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.smallSpacing
        width: Kirigami.Units.iconSizes.small
        height: width
        visible: cell.kind !== "none"
        source: cell.badgeIcon(cell.kind)
        color: Kirigami.Theme.highlightColor
        isMask: true
    }
    Kirigami.Icon { // a long or a double press as well
        objectName: "gestureBadge"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: Kirigami.Units.smallSpacing
        width: Kirigami.Units.iconSizes.small
        height: width
        visible: cell.hasGestures
        source: "chronometer"
        color: Kirigami.Theme.highlightColor
        isMask: true
    }
    HoverHandler { id: hover }
    TapHandler {
        gesturePolicy: TapHandler.DragThreshold
        onTapped: cell.clicked()
    }
    // The cell follows the pointer. The grid decides which slot it landed on.
    DragHandler {
        id: drag
        enabled: !cell.isLarge
        target: null
        cursorShape: Qt.OpenHandCursor
        property bool moved: false
        onCentroidChanged: if (active)
            cell.dragHover(centroid.scenePosition.x, centroid.scenePosition.y)
        onActiveChanged: {
            if (active) {
                moved = true
                return
            }
            if (!moved)
                return
            moved = false
            cell.dropped(centroid.scenePosition.x, centroid.scenePosition.y)
        }
    }
    QQC2.ToolTip.visible: hover.hovered && (cell.summary !== "" || cell.gestureSummary !== "")
    QQC2.ToolTip.text: cell.gestureSummary !== "" ? (cell.summary !== "" ? cell.summary + "\n" : "") + cell.gestureSummary : cell.summary
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
}
