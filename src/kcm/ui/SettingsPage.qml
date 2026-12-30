// SPDX-FileCopyrightText: 2026 KDeck contributors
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
    property var daemon // DaemonLink: how the daemon stands with OBS Studio

    // A wrapping note asks for the width of its whole text on one line unless told otherwise, and the form (with the slider
    // and everything else that stretches) then reaches past the window.
    readonly property int noteWidth: Kirigami.Units.gridUnit * 18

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
            Kirigami.StyleHints.tickMarkStepSize: -1 // one tick for each of the hundred steps is a smear
            value: sp.editor.brightness
            onMoved: sp.editor.brightness = value
        }
        QQC2.Label { objectName: "brightnessValue"; text: sp.editor.brightness + "%"; Layout.minimumWidth: Kirigami.Units.gridUnit * 2 }
    }
    QQC2.CheckBox {
        objectName: "wrapBox"
        Kirigami.FormData.label: i18n("Page keys:")
        text: i18n("Go round from the last page to the first")
        checked: sp.editor.wrap
        onClicked: sp.editor.wrap = checked
    }

    Item { Kirigami.FormData.isSection: true; Kirigami.FormData.label: i18n("Feedback") }

    QQC2.CheckBox {
        objectName: "pressHighlightBox"
        Kirigami.FormData.label: i18n("Key press:")
        text: i18n("Light up a key while it is held")
        checked: sp.editor.pressHighlight
        onClicked: sp.editor.pressHighlight = checked
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("The deck's keys move under your finger, but the screen under the key does not change. This draws a lighter picture with a bright border while the key is down.")
    }
    QQC2.CheckBox {
        objectName: "pageWipeBox"
        Kirigami.FormData.label: i18n("Page change:")
        text: i18n("Bring the new page in column by column")
        checked: sp.editor.pageWipe
        onClicked: sp.editor.pageWipe = checked
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Applies to page keys and to the page an application switches to. Saving a change in this panel always shows at once.")
    }
    QQC2.SpinBox {
        objectName: "transitionMsBox"
        Kirigami.FormData.label: i18n("Step time:")
        enabled: sp.editor.pageWipe
        from: 30
        to: 400
        stepSize: 10
        value: sp.editor.transitionMs
        textFromValue: function(value) { return i18n("%1 ms", value) }
        valueFromText: function(text) { return parseInt(text) }
        onValueModified: sp.editor.transitionMs = value
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Time between one column and the next. The deck draws about 30 pictures a second, so a column with three pictures never arrives faster than about a tenth of a second, whatever is set here.")
    }

    QQC2.CheckBox {
        objectName: "blankOnLockBox"
        Kirigami.FormData.label: i18n("Screen lock:")
        text: i18n("Turn the deck off while the screen is locked")
        checked: sp.editor.blankOnLock
        onClicked: sp.editor.blankOnLock = checked
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Unlocking brings the light back. Keys never do anything while the screen is locked, whether this is on or not.")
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
        textRole: "text"
        valueRole: "value"
        // docs/fonts.md — the faces Ulanzi Studio 3.4.16 sends to the deck
        property var deckFonts: [
            "Source Han Sans SC",
            "FZShuSong-Z01",
            "DejaVu Sans",
            "Bareona",
            "Crimson Text",
            "Magiera",
            "Syke"
        ]
        // indexOfValue() is not reactive, so the index is set when the control exists and whenever the setting changes.
        // A name already saved that is not one of these stays selectable, so opening the page does not change it.
        function sync() {
            const name = sp.editor.fontName
            const names = deckFonts.slice()
            if (name !== "" && names.indexOf(name) < 0)
                names.push(name)
            const rows = []
            for (let i = 0; i < names.length; ++i)
                rows.push({ value: names[i], text: names[i] })
            model = rows
            currentIndex = indexOfValue(name)
        }
        Component.onCompleted: sync()
        Connections {
            target: sp.editor
            function onSettingsChanged() { fontBox.sync() }
        }
        onActivated: sp.editor.fontName = currentValue
    }
    QQC2.Label {
        objectName: "fontNote"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        Layout.preferredWidth: sp.noteWidth
        color: Kirigami.Theme.disabledTextColor
        text: i18n("Size, color and spacing are drawn into the key pictures, so the words sit above the edge. The font name and the weight are still sent, but this deck draws one face at one weight.")
    }
    QQC2.SpinBox {
        objectName: "fontSizeBox"
        Kirigami.FormData.label: i18n("Key size:")
        from: 1
        to: 200
        value: sp.editor.fontSize
        onValueModified: sp.editor.fontSize = value
    }
    QQC2.SpinBox {
        objectName: "labelInsetBox"
        Kirigami.FormData.label: i18n("Spacing:")
        from: 0
        to: 80
        value: sp.editor.labelInset
        onValueModified: sp.editor.labelInset = value
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Pixels between the label and the bottom edge. 16 is the gap the large cell already uses, so the words stay off the curved edge.")
    }
    QQC2.SpinBox {
        objectName: "largeCellSizeBox"
        Kirigami.FormData.label: i18n("Large cell size:")
        from: 1
        to: 200
        value: sp.editor.largeCellLabelSize
        onValueModified: sp.editor.largeCellLabelSize = value
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("Pixel size of the label drawn on the large cell. Key size is the deck's own scale, which is much smaller.")
    }
    QQC2.SpinBox {
        objectName: "fontWeightBox"
        Kirigami.FormData.label: i18n("Weight:")
        from: 1
        to: 1000
        value: sp.editor.fontWeight
        onValueModified: sp.editor.fontWeight = value
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: i18n("80 is what the Windows app sends. This deck draws one weight anyway.")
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

    // --- OBS Studio ---------------------------------------------------------------------------------------------------
    // Where the daemon finds OBS's WebSocket server (OBS: Tools > WebSocket Server Settings). The password is kept by the daemon in a
    // file only the user can read; it is never shown here, so an empty field keeps the one that is saved.
    Item { Kirigami.FormData.isSection: true; Kirigami.FormData.label: i18n("OBS Studio") }

    function obsStatusText() {
        const s = sp.daemon ? sp.daemon.obsStatus : "stopped"
        if (s === "connected")
            return i18n("Connected to OBS")
        if (s === "connecting")
            return i18n("Connecting to OBS…")
        if (s === "authfailed")
            return sp.daemon.obsError !== "" ? sp.daemon.obsError : i18n("OBS did not accept the password")
        if (s === "waiting")
            return sp.daemon.obsError !== "" ? sp.daemon.obsError : i18n("OBS is not reachable")
        return i18n("Not connected. It connects when a key controls OBS, or once you save a connection here.")
    }
    // What the fields were last filled from. The status changes on every retry while OBS cannot be reached (and a window that lost the
    // focus has no field with it), so the fields are filled again only when the connection itself is not the one they were filled from.
    property string shownHost: ""
    property int shownPort: 0
    property bool shownHasPassword: false
    function loadObs() {
        if (!sp.daemon)
            return
        obsHostField.text = sp.daemon.obsHost
        obsPortBox.value = sp.daemon.obsPort
        obsPasswordField.text = ""
        shownHost = sp.daemon.obsHost
        shownPort = sp.daemon.obsPort
        shownHasPassword = sp.daemon.obsHasPassword
    }
    Component.onCompleted: loadObs()
    Connections {
        target: sp.daemon
        ignoreUnknownSignals: true
        function onObsChanged() {
            if (sp.daemon.obsHost === sp.shownHost && sp.daemon.obsPort === sp.shownPort && sp.daemon.obsHasPassword === sp.shownHasPassword)
                return // only the status or its reason changed: what is being typed is none of its business
            // another program changed the connection: show it, unless the person is typing right now
            if (!obsHostField.activeFocus && !obsPortBox.activeFocus && !obsPasswordField.activeFocus)
                sp.loadObs()
        }
    }

    QQC2.Label {
        objectName: "obsStatus"
        Kirigami.FormData.label: i18n("Status:")
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        Layout.preferredWidth: sp.noteWidth
        text: sp.obsStatusText()
        color: sp.daemon && sp.daemon.obsStatus === "connected" ? Kirigami.Theme.positiveTextColor
             : sp.daemon && (sp.daemon.obsStatus === "authfailed" || sp.daemon.obsStatus === "waiting") ? Kirigami.Theme.negativeTextColor
             : Kirigami.Theme.textColor
    }
    QQC2.TextField {
        id: obsHostField
        objectName: "obsHostField"
        Kirigami.FormData.label: i18n("Address:")
        Layout.fillWidth: true
        placeholderText: "127.0.0.1"
    }
    QQC2.SpinBox {
        id: obsPortBox
        objectName: "obsPortBox"
        Kirigami.FormData.label: i18n("Port:")
        from: 1
        to: 65535
        value: 4455
        editable: true
        textFromValue: function(value) { return value.toString() } // no thousands separator in a port
        valueFromText: function(text) { return parseInt(text) }
    }
    QQC2.TextField {
        id: obsPasswordField
        objectName: "obsPasswordField"
        Kirigami.FormData.label: i18n("Password:")
        Layout.fillWidth: true
        echoMode: TextInput.Password
        placeholderText: sp.daemon && sp.daemon.obsHasPassword ? i18n("(saved: leave empty to keep it)") : i18n("(none)")
    }
    RowLayout {
        QQC2.Button {
            objectName: "obsSaveButton"
            text: i18n("Save and connect")
            icon.name: "network-connect"
            enabled: sp.daemon && sp.daemon.running
            onClicked: {
                obsResult.text = ""
                // an empty password field keeps the saved password: this panel never knows it
                sp.daemon.setObsConnection(obsHostField.text.trim(), obsPortBox.value, obsPasswordField.text, obsPasswordField.text === "")
            }
        }
        QQC2.Button {
            objectName: "obsForgetPasswordButton"
            text: i18n("Remove the saved password")
            icon.name: "edit-delete"
            visible: sp.daemon && sp.daemon.obsHasPassword
            onClicked: {
                obsResult.text = ""
                sp.daemon.setObsConnection(sp.daemon.obsHost, sp.daemon.obsPort, "", false)
            }
        }
    }
    QQC2.Label {
        id: obsResult
        objectName: "obsResult"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        Layout.preferredWidth: sp.noteWidth
        color: Kirigami.Theme.negativeTextColor
    }
    Connections {
        target: sp.daemon
        ignoreUnknownSignals: true
        function onObsConnectionSet(ok, error) { obsResult.text = ok ? "" : error }
    }
    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        Layout.preferredWidth: sp.noteWidth
        font: Kirigami.Theme.smallFont
        opacity: 0.8
        text: i18n("In OBS, enable the server under Tools ▸ WebSocket Server Settings. The password is sent to OBS as it asks and kept in a file only you can read, never in the deck's profile. Use an address on this computer: the connection is not encrypted.")
    }
}
