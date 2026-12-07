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

    function loadPreset() {
        presetProblem = editor.loadPreset(presetBox.currentValue)
    }
    property string presetProblem: ""
    readonly property var presetList: editor.presets()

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

    QQC2.ComboBox {
        id: largeCellBox
        objectName: "largeCellBox"
        Kirigami.FormData.label: i18n("Large cell shows:")
        Layout.fillWidth: true
        textRole: "text"
        valueRole: "value"
        model: [
            { value: "background", text: i18n("Just the logo") },
            { value: "clock", text: i18n("The time") },
            { value: "stats", text: i18n("CPU, memory and GPU load") }
        ]
        // indexOfValue() is not reactive, so the index is set when the control exists and whenever the setting changes
        function sync() { currentIndex = indexOfValue(sp.editor.largeCell) }
        Component.onCompleted: sync()
        Connections {
            target: sp.editor
            function onSettingsChanged() { largeCellBox.sync() }
        }
        onActivated: sp.editor.largeCell = currentValue
    }
    QQC2.Label {
        objectName: "largeCellModeNote"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: i18n("The time and the load are drawn over the deck's own logo, which can make them hard to read; \"Just the logo\" is the cleanest.")
    }

    Item { Kirigami.FormData.isSection: true; Kirigami.FormData.label: i18n("Labels") }

    QQC2.CheckBox {
        objectName: "showTitleBox"
        Kirigami.FormData.label: i18n("Titles:")
        text: i18n("Show the label on each key")
        checked: sp.editor.showTitle
        onClicked: sp.editor.showTitle = checked
    }
    QQC2.TextField {
        id: fontField
        objectName: "fontField"
        Kirigami.FormData.label: i18n("Font:")
        Layout.fillWidth: true
        text: sp.editor.fontName
        onEditingFinished: {
            if (text.trim() === "")
                text = Qt.binding(() => sp.editor.fontName) // not a font: keep what is set
            else
                sp.editor.fontName = text.trim()
        }
    }
    QQC2.Label {
        objectName: "fontNote"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: i18n("The deck draws its own labels, so this is the name of a font the deck has, not one installed on this computer. The Windows app uses Source Han Sans SC.")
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

    Item { Kirigami.FormData.isSection: true; Kirigami.FormData.label: i18n("Presets") }

    QQC2.Label {
        objectName: "noPresets"
        visible: sp.presetList.length === 0
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: i18n("No ready-made presets are installed.")
        color: Kirigami.Theme.disabledTextColor
    }
    QQC2.ComboBox {
        id: presetBox
        objectName: "presetBox"
        Kirigami.FormData.label: i18n("Ready-made:")
        Layout.fillWidth: true
        visible: sp.presetList.length > 0
        model: sp.presetList
        textRole: "name"
        valueRole: "id"
    }
    QQC2.Label {
        objectName: "presetDescription"
        Layout.fillWidth: true
        visible: sp.presetList.length > 0
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: presetBox.currentIndex >= 0 && presetBox.currentIndex < sp.presetList.length ? sp.presetList[presetBox.currentIndex].description : ""
    }
    QQC2.Button {
        objectName: "loadPresetButton"
        text: i18n("Replace my pages with this preset")
        icon.name: "document-import"
        enabled: sp.presetList.length > 0 && presetBox.currentIndex >= 0
        onClicked: sp.loadPreset()
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Your pages are replaced when you press Apply; Reset takes the change back. Brightness and label style stay as they are.")
    }
    QQC2.Label {
        objectName: "presetError"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        text: sp.presetProblem
        color: Kirigami.Theme.negativeTextColor
    }
}
