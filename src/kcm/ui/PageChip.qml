// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami

/// A page button. The desktop style draws ordinary tool buttons natively, and on some setups that drawing is a few
/// pixels narrower than Qt Quick measures, which clips the last letter. Here the text is a Qt Quick label, measured
/// and drawn by the same engine, so it cannot be clipped.
T.AbstractButton {
    id: chip

    padding: Kirigami.Units.smallSpacing * 1.5
    leftPadding: Kirigami.Units.largeSpacing
    rightPadding: Kirigami.Units.largeSpacing
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Math.max(implicitContentHeight + topPadding + bottomPadding, Kirigami.Units.gridUnit * 2)
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        Kirigami.Icon {
            visible: chip.icon.name !== ""
            source: chip.icon.name
            implicitWidth: Kirigami.Units.iconSizes.small
            implicitHeight: Kirigami.Units.iconSizes.small
        }
        QQC2.Label {
            text: chip.text
            elide: Text.ElideNone
            font.bold: chip.checked
        }
    }
    background: Rectangle {
        radius: Kirigami.Units.smallSpacing
        color: chip.checked ? Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
                            : (chip.hovered || chip.visualFocus ? Qt.alpha(Kirigami.Theme.highlightColor, 0.1) : "transparent")
        border.width: 1
        border.color: chip.checked || chip.visualFocus ? Kirigami.Theme.highlightColor : "transparent"
    }
}
