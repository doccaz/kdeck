// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// What applies to the whole deck: brightness, what the page buttons do at the ends, and how the labels look.
Kirigami.FormLayout {
    id: sp
    objectName: "settingsPage"
    property var editor

    function useColor(c) {
        editor.fontColor = Math.round(c.r * 255) * 65536 + Math.round(c.g * 255) * 256 + Math.round(c.b * 255)
    }

    ColorDialog {
        id: colorDialog
        title: i18n("Label colour")
        onAccepted: sp.useColor(selectedColor)
    }

    RowLayout {
        Kirigami.FormData.label: i18n("Brightness:")
        QQC2.Slider {
            objectName: "brightnessSlider"
            Layout.fillWidth: true
            from: 0
            to: 100
            stepSize: 1
            value: sp.editor.brightness
            onMoved: sp.editor.brightness = value
        }
        QQC2.Label { text: sp.editor.brightness + "%"; Layout.minimumWidth: Kirigami.Units.gridUnit * 2 }
    }
    QQC2.CheckBox {
        objectName: "wrapBox"
        Kirigami.FormData.label: i18n("Page keys:")
        text: i18n("Go round from the last page to the first")
        checked: sp.editor.wrap
        onClicked: sp.editor.wrap = checked
    }

    Item { Kirigami.FormData.isSection: true; Kirigami.FormData.label: i18n("Labels") }

    QQC2.CheckBox {
        objectName: "showTitleBox"
        Kirigami.FormData.label: i18n("Titles:")
        text: i18n("Show the label on each key")
        checked: sp.editor.showTitle
        onClicked: sp.editor.showTitle = checked
    }
    QQC2.ComboBox {
        id: fontBox
        objectName: "fontBox"
        Kirigami.FormData.label: i18n("Font:")
        Layout.fillWidth: true
        model: Qt.fontFamilies()
        valueRole: "modelData"
        currentIndex: find(sp.editor.fontName)
        onActivated: sp.editor.fontName = currentText
    }
    QQC2.SpinBox {
        objectName: "fontSizeBox"
        Kirigami.FormData.label: i18n("Size:")
        from: 1
        to: 200
        value: sp.editor.fontSize
        onValueModified: sp.editor.fontSize = value
    }
    QQC2.SpinBox {
        objectName: "fontWeightBox"
        Kirigami.FormData.label: i18n("Weight:")
        from: 1
        to: 1000
        value: sp.editor.fontWeight
        onValueModified: sp.editor.fontWeight = value
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("80 is what the Windows app uses")
    }
    RowLayout {
        Kirigami.FormData.label: i18n("Colour:")
        QQC2.Button {
            objectName: "fontColorButton"
            text: i18n("Choose…")
            icon.name: "color-management"
            onClicked: colorDialog.open()
        }
        Rectangle {
            objectName: "fontColorSwatch"
            implicitWidth: Kirigami.Units.iconSizes.smallMedium
            implicitHeight: implicitWidth
            radius: 2
            color: "#" + ("000000" + sp.editor.fontColor.toString(16)).slice(-6)
            border.color: Kirigami.Theme.disabledTextColor
        }
    }
}
