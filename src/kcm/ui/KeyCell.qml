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
    property string iconPath: ""
    property string kind: "none"
    property string summary: ""
    property string actionText: ""
    property bool hold: false
    property int amount: 1
    property string target: ""
    property bool hasContent: false
    property bool selected: false
    signal clicked()

    color: "black"
    radius: Kirigami.Units.smallSpacing
    border.width: selected ? 3 : 1
    border.color: selected ? Kirigami.Theme.highlightColor : (hover.hovered ? Kirigami.Theme.hoverColor : "#3a3f44")

    function badgeIcon(k) {
        switch (k) {
        case "keys": return "input-keyboard"
        case "click": case "scroll": return "input-mouse"
        case "run": return "system-run"
        case "notify": return "preferences-desktop-notification"
        case "macro": return "media-playlist-repeat"
        case "next": return "go-next"
        case "prev": return "go-previous"
        case "back": return "go-up"
        case "goto": return "go-jump"
        case "folder": return "folder"
        }
        return ""
    }

    // An icon from the desktop's theme ("theme:name", optionally "theme:name|fallback"), or a picture file.
    readonly property bool hasThemeIcon: iconPath.indexOf("theme:") === 0
    readonly property var themeNames: hasThemeIcon ? iconPath.substring(6).split("|").filter(n => n.trim() !== "") : []
    readonly property string themeIconName: themeNames.length > 0 ? themeNames[0].trim() : ""
    readonly property string themeIconFallback: themeNames.length > 1 ? themeNames[1].trim() : ""

    Kirigami.Icon { // like on the deck: with a label the icon sits higher and smaller, leaving room for the text
        objectName: "themeIcon"
        visible: cell.hasThemeIcon && cell.themeIconName !== ""
        source: cell.themeIconName
        fallback: cell.themeIconFallback
        width: cell.height * (cell.label !== "" ? 0.55 : 0.72)
        height: width
        x: (cell.width - width) / 2
        y: cell.label !== "" ? cell.height * 0.07 : (cell.height - height) / 2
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
    QQC2.Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.smallSpacing
        visible: cell.label !== ""
        text: cell.label
        color: "white"
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        font.pixelSize: Math.max(9, cell.height / 7)
        font.bold: true
    }
    QQC2.Label { // an empty cell: say so, faintly (the large cell cannot be drawn on yet)
        anchors.centerIn: parent
        visible: cell.isLarge || !cell.hasContent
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
    HoverHandler { id: hover }
    TapHandler { onTapped: cell.clicked() }
    QQC2.ToolTip.visible: hover.hovered && cell.summary !== ""
    QQC2.ToolTip.text: cell.summary
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
}
