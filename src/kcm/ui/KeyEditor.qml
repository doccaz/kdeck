// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.iconthemes as KIconThemes
import org.kde.kirigami as Kirigami

/// What the selected key shows and does. Edits go straight into the working copy; the KCM's Apply sends them on.
ColumnLayout {
    id: ed
    objectName: "keyEditor"

    property var editor
    property var cell: null // the selected KeyCell, or null
    readonly property int keyIndex: cell ? cell.cellIndex : -1
    property string draftKind: "none"
    property string error: ""
    property string iconProblem: ""

    visible: cell !== null
    spacing: Kirigami.Units.smallSpacing

    readonly property var kinds: [
        { value: "none", text: i18n("Does nothing") },
        { value: "keys", text: i18n("Press keys") },
        { value: "click", text: i18n("Mouse click") },
        { value: "scroll", text: i18n("Scroll") },
        { value: "run", text: i18n("Run a command") },
        { value: "macro", text: i18n("Macro") },
        { value: "notify", text: i18n("Show a notification") },
        { value: "next", text: i18n("Next page") },
        { value: "prev", text: i18n("Previous page") },
        { value: "back", text: i18n("Back (leave a folder)") },
        { value: "goto", text: i18n("Go to a page") },
        { value: "folder", text: i18n("Open a page as a folder") }
    ]
    // These need nothing typed, so choosing them applies at once; the others wait for the text.
    readonly property var immediate: ["none", "next", "prev", "back", "click", "scroll", "goto", "folder"]

    function sync() {
        const c = ed.cell
        draftKind = c ? c.kind : "none"
        kindBox.currentIndex = kindBox.indexOfValue(draftKind)
        labelField.text = c ? c.label : ""
        keysField.text = c && c.kind === "keys" ? c.actionText : ""
        runField.text = c && c.kind === "run" ? c.actionText : ""
        macroField.text = c && c.kind === "macro" ? c.actionText : ""
        notifyField.text = c && c.kind === "notify" ? c.actionText : ""
        buttonBox.currentIndex = buttonBox.indexOfValue(c && c.kind === "click" ? c.actionText : "left")
        directionBox.currentIndex = directionBox.indexOfValue(c && c.kind === "scroll" ? c.actionText : "up")
        notchesBox.value = c && c.kind === "scroll" ? c.amount : 1
        holdBox.checked = c ? c.hold : false
        pageBox.currentIndex = c && c.target !== "" ? pageBox.indexOfValue(c.target) : 0
        error = ""
        iconProblem = ""
    }

    function apply() {
        if (keyIndex < 0)
            return
        let text = ""
        switch (draftKind) {
        case "keys": text = keysField.text.trim(); break
        case "click": text = buttonBox.currentValue; break
        case "scroll": text = directionBox.currentValue; break
        case "run": text = runField.text; break
        case "macro": text = macroField.text; break
        case "notify": text = notifyField.text; break
        case "goto": case "folder": text = pageBox.currentValue; break
        }
        error = editor.setKeyAction(keyIndex, draftKind, text, holdBox.checked, notchesBox.value)
    }

    function useThemeIcon(name) {
        iconProblem = editor.setKeyThemeIcon(keyIndex, name)
    }

    function useIcon(url) {
        iconProblem = editor.setKeyIconFromFile(keyIndex, url)
    }

    onCellChanged: sync()
    Connections {
        target: ed.cell
        ignoreUnknownSignals: true
        function onKindChanged() { ed.sync() }
        function onActionTextChanged() { ed.sync() }
        function onLabelChanged() { ed.sync() }
        function onHoldChanged() { ed.sync() }
        function onTargetChanged() { ed.sync() }
        function onAmountChanged() { ed.sync() }
    }

    KIconThemes.IconDialog {
        id: iconDialog
        objectName: "iconDialog"
        onIconNameChanged: if (iconName !== "") ed.useThemeIcon(iconName)
    }
    FileDialog {
        id: picker
        title: i18n("Choose a picture for the key")
        nameFilters: [i18n("Pictures (*.png *.jpg *.jpeg *.svg *.bmp *.gif *.webp)"), i18n("All files (*)")]
        onAccepted: ed.useIcon(selectedFile)
    }

    RowLayout {
        Layout.fillWidth: true
        Kirigami.Heading {
            objectName: "keyEditorTitle"
            level: 3
            Layout.fillWidth: true
            text: !ed.cell ? "" : (ed.cell.isLarge ? i18n("Large cell") : i18n("Key %1", ed.cell.cellIndex + 1))
        }
        QQC2.Button {
            objectName: "clearKeyButton"
            text: i18n("Clear")
            icon.name: "edit-clear"
            onClicked: ed.editor.clearKey(ed.keyIndex)
        }
    }
    QQC2.Label {
        objectName: "keySummary"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: !ed.cell ? "" : (ed.cell.summary !== "" ? ed.cell.summary : i18n("Does nothing"))
        color: Kirigami.Theme.disabledTextColor
    }
    QQC2.Label {
        objectName: "largeCellNote"
        Layout.fillWidth: true
        visible: ed.cell !== null && ed.cell.isLarge
        wrapMode: Text.Wrap
        text: i18n("The large cell can be pressed, but it cannot show a label or a picture yet.")
        color: Kirigami.Theme.disabledTextColor
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true
        QQC2.TextField {
            id: labelField
            objectName: "labelField"
            Kirigami.FormData.label: i18n("Label:")
            Layout.fillWidth: true
            enabled: ed.cell !== null && !ed.cell.isLarge
            placeholderText: i18n("Shown on the key")
            onEditingFinished: ed.editor.setKeyText(ed.keyIndex, text)
        }
        RowLayout {
            Kirigami.FormData.label: i18n("Picture:")
            QQC2.Button {
                objectName: "themeIconButton"
                text: i18n("Icon…")
                icon.name: "preferences-desktop-icons"
                enabled: ed.cell !== null && !ed.cell.isLarge
                onClicked: iconDialog.open()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Choose an icon from your desktop's icon theme")
            }
            QQC2.Button {
                objectName: "iconButton"
                text: i18n("Picture…")
                icon.name: "document-open"
                enabled: ed.cell !== null && !ed.cell.isLarge
                onClicked: picker.open()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Use a picture from a file")
            }
            QQC2.Button {
                objectName: "removeIconButton"
                text: i18n("Remove")
                icon.name: "edit-delete"
                enabled: ed.cell !== null && !ed.cell.isLarge && ed.cell.iconPath !== ""
                onClicked: ed.editor.setKeyIcon(ed.keyIndex, "")
            }
        }
        QQC2.Label {
            objectName: "iconError"
            Layout.fillWidth: true
            visible: text !== ""
            text: ed.iconProblem
            color: Kirigami.Theme.negativeTextColor
            wrapMode: Text.Wrap
        }

        QQC2.ComboBox {
            id: kindBox
            objectName: "kindBox"
            Kirigami.FormData.label: i18n("When pressed:")
            Layout.fillWidth: true
            model: ed.kinds
            textRole: "text"
            valueRole: "value"
            onActivated: {
                ed.draftKind = currentValue
                if (ed.immediate.indexOf(ed.draftKind) >= 0)
                    ed.apply()
                else
                    ed.error = ""
            }
        }
        QQC2.TextField {
            id: keysField
            objectName: "keysField"
            Kirigami.FormData.label: i18n("Keys:")
            Layout.fillWidth: true
            visible: ed.draftKind === "keys"
            placeholderText: i18n("for example ctrl+shift+z")
            onEditingFinished: ed.apply()
        }
        QQC2.ComboBox {
            id: buttonBox
            objectName: "buttonBox"
            Kirigami.FormData.label: i18n("Button:")
            visible: ed.draftKind === "click"
            textRole: "text"
            valueRole: "value"
            model: [{ value: "left", text: i18n("Left") }, { value: "middle", text: i18n("Middle") }, { value: "right", text: i18n("Right") }]
            onActivated: ed.apply()
        }
        QQC2.ComboBox {
            id: directionBox
            objectName: "directionBox"
            Kirigami.FormData.label: i18n("Direction:")
            visible: ed.draftKind === "scroll"
            textRole: "text"
            valueRole: "value"
            model: [{ value: "up", text: i18n("Up") }, { value: "down", text: i18n("Down") }, { value: "left", text: i18n("Left") }, { value: "right", text: i18n("Right") }]
            onActivated: ed.apply()
        }
        QQC2.SpinBox {
            id: notchesBox
            objectName: "notchesBox"
            Kirigami.FormData.label: i18n("Notches:")
            visible: ed.draftKind === "scroll"
            from: 1
            to: 20
            onValueModified: ed.apply()
        }
        QQC2.TextField {
            id: runField
            objectName: "runField"
            Kirigami.FormData.label: i18n("Command:")
            Layout.fillWidth: true
            visible: ed.draftKind === "run"
            placeholderText: i18n("for example firefox --new-window")
            onEditingFinished: ed.apply()
        }
        QQC2.TextField {
            id: macroField
            objectName: "macroField"
            Kirigami.FormData.label: i18n("Steps:")
            Layout.fillWidth: true
            visible: ed.draftKind === "macro"
            placeholderText: i18n("ctrl+a; wait 100; click left; scroll down 2")
            onEditingFinished: ed.apply()
        }
        QQC2.TextField {
            id: notifyField
            objectName: "notifyField"
            Kirigami.FormData.label: i18n("Notification:")
            Layout.fillWidth: true
            visible: ed.draftKind === "notify"
            placeholderText: i18n("Title | text (the text is optional)")
            onEditingFinished: ed.apply()
        }
        QQC2.ComboBox {
            id: pageBox
            objectName: "pageBox"
            Kirigami.FormData.label: i18n("Page:")
            Layout.fillWidth: true
            visible: ed.draftKind === "goto" || ed.draftKind === "folder"
            model: ed.editor ? ed.editor.pages : null
            textRole: "name"
            valueRole: "pageId"
            onActivated: ed.apply()
        }
        QQC2.CheckBox {
            id: holdBox
            objectName: "holdBox"
            visible: ed.draftKind === "keys" || ed.draftKind === "click" || ed.draftKind === "scroll"
            text: i18n("Keep it held while the key is held")
            onClicked: ed.apply()
        }
        QQC2.Label {
            objectName: "actionError"
            Layout.fillWidth: true
            visible: text !== ""
            text: ed.error
            color: Kirigami.Theme.negativeTextColor
            wrapMode: Text.Wrap
        }
    }
}
