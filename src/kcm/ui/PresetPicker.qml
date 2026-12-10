// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// Ready-made profiles, at the top of the first tab: pick one and load it, or add its pages to the ones that are there. Either is an
/// unsaved edit (Reset takes it back, Apply sends it); the user's brightness, label style and large-cell setting stay.
ColumnLayout {
    id: picker
    objectName: "presetPicker"
    property var editor
    property string problem: ""
    readonly property var presetList: editor ? editor.presets() : []

    visible: presetList.length > 0 // nothing installed, nothing to offer
    spacing: Kirigami.Units.smallSpacing

    function load() {
        problem = editor.loadPreset(presetBox.currentValue)
    }
    function addPages() {
        problem = editor.addPreset(presetBox.currentValue, keyOnFirstBox.checked)
    }

    RowLayout {
        Layout.fillWidth: true
        QQC2.Label { text: i18n("Ready-made profile:") }
        QQC2.ComboBox {
            id: presetBox
            objectName: "presetBox"
            Layout.fillWidth: true
            model: picker.presetList
            textRole: "name"
            valueRole: "id"
        }
        QQC2.Button {
            objectName: "loadPresetButton"
            text: i18n("Load")
            icon.name: "document-import"
            enabled: picker.presetList.length > 0 && presetBox.currentIndex >= 0
            onClicked: picker.load()
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Replaces your pages with this profile. Nothing is sent to the deck until you press Apply, and Reset takes it back. Brightness, label style and the large cell stay as they are.")
        }
        QQC2.Button {
            objectName: "addPresetButton"
            text: i18n("Add pages")
            icon.name: "list-add"
            enabled: picker.presetList.length > 0 && presetBox.currentIndex >= 0
            onClicked: picker.addPages()
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Adds the pages of this profile after your own. Your pages, the page shown first, your rules and your settings stay as they are. Nothing is sent to the deck until you press Apply, and Reset takes it back.")
        }
    }
    QQC2.CheckBox {
        id: keyOnFirstBox
        objectName: "addPresetKeyBox"
        text: i18n("When adding, put a key for it on the page shown first")
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("The key opens the new pages as a folder, with a Back key to return. It goes on the first free key of the page that the deck shows first.")
    }
    QQC2.Label {
        objectName: "presetDescription"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: presetBox.currentIndex >= 0 && presetBox.currentIndex < picker.presetList.length ? picker.presetList[presetBox.currentIndex].description : ""
    }
    QQC2.Label {
        objectName: "presetError"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        text: picker.problem
        color: Kirigami.Theme.negativeTextColor
    }
}
