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
    // Which way of pressing the key the form edits: 0 pressed, 1 held for a while, 2 pressed twice. Read the slot's values through
    // these functions and not through bound properties: sync() runs from the cell's change signals and must see the new values.
    readonly property int slot: slotBar.currentIndex
    // Which look of the key the label and picture controls edit: 0 its own, then the ones added with the + button.
    readonly property int look: lookBar.currentIndex
    // The role lists change a moment apart, so a look may be asked for that the list does not have yet: that is an empty one.
    function faceOfLook(c) { return c && look >= 1 && look <= c.looks.length ? c.looks[look - 1] : null }
    function labelOfLook(c) { return !c ? "" : (look === 0 ? c.label : (faceOfLook(c) ? faceOfLook(c).text : "")) }
    function iconOfLook(c) { return !c ? "" : (look === 0 ? c.iconPath : (faceOfLook(c) ? faceOfLook(c).iconPath : "")) }
    readonly property string kindLabel: slot === 1 ? i18n("When held:") : (slot === 2 ? i18n("When pressed twice:") : i18n("When pressed:"))
    function kindOfSlot(c) { return !c ? "none" : (slot === 1 ? c.longKind : (slot === 2 ? c.doubleKind : c.kind)) }
    function textOfSlot(c) { return !c ? "" : (slot === 1 ? c.longText : (slot === 2 ? c.doubleText : c.actionText)) }
    function amountOfSlot(c) { return !c ? 1 : (slot === 1 ? c.longAmount : (slot === 2 ? c.doubleAmount : c.amount)) }
    function targetOfSlot(c) { return !c ? "" : (slot === 1 ? c.longTarget : (slot === 2 ? c.doubleTarget : c.target)) }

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
        { value: "text", text: i18n("Type some text") },
        { value: "open", text: i18n("Open a web address or a file") },
        { value: "launch", text: i18n("Start an application") },
        { value: "obs-record", text: i18n("OBS: start or stop recording") },
        { value: "obs-stream", text: i18n("OBS: start or stop streaming") },
        { value: "obs-virtualcam", text: i18n("OBS: turn the virtual camera on or off") },
        { value: "obs-studiomode", text: i18n("OBS: turn Studio Mode on or off") },
        { value: "obs-scene", text: i18n("OBS: switch to a scene") },
        { value: "obs-mute", text: i18n("OBS: mute or unmute an input") },
        { value: "next", text: i18n("Next page") },
        { value: "prev", text: i18n("Previous page") },
        { value: "back", text: i18n("Back (leave a folder)") },
        { value: "goto", text: i18n("Go to a page") },
        { value: "folder", text: i18n("Open a page as a folder") }
    ]
    // The shortcuts that paste: most programs, terminals, and the old one. A shortcut from a hand-edited file that is none of
    // these is kept as an extra entry, so choosing nothing never changes it.
    readonly property var standardPastes: [
        { value: "ctrl+v", text: i18n("Ctrl+V (most programs)") },
        { value: "ctrl+shift+v", text: i18n("Ctrl+Shift+V (terminals)") },
        { value: "shift+insert", text: i18n("Shift+Insert") }
    ]
    property var pasteChoices: standardPastes
    // The installed applications, read the first time they are needed (the list is long and does not change while the panel is open),
    // with a first entry that means "none chosen yet" and, when the key has an application that is not installed, that one as well.
    property var installedApps: null
    property var launchChoices: [{ id: "", name: i18n("Choose an application…") }]
    function refreshLaunchChoices(current) {
        if (installedApps === null)
            installedApps = editor ? editor.installedApps() : []
        let list = [{ id: "", name: i18n("Choose an application…") }].concat(installedApps)
        let known = current === ""
        for (const a of installedApps)
            known = known || a.id === current
        if (!known)
            list = list.concat([{ id: current, name: i18n("%1 (not installed)", current) }])
        launchChoices = list
        launchBox.currentIndex = launchBox.indexOfValue(current)
    }
    // These need nothing typed, so choosing them applies at once; the others wait for the text.
    readonly property var immediate: ["none", "next", "prev", "back", "click", "scroll", "goto", "folder", "obs-record", "obs-stream", "obs-virtualcam", "obs-studiomode"]
    readonly property bool isObs: draftKind.indexOf("obs-") === 0
    readonly property bool obsNeedsName: draftKind === "obs-scene" || draftKind === "obs-mute"

    function sync() {
        const c = ed.cell
        const k = kindOfSlot(c)
        const text = textOfSlot(c)
        draftKind = k
        kindBox.currentIndex = kindBox.indexOfValue(draftKind)
        if (c && look >= c.lookCount)
            lookBar.currentIndex = 0 // the look that was chosen is gone
        labelField.text = labelOfLook(c)
        keysField.text = k === "keys" ? text : ""
        runField.text = k === "run" ? text : ""
        macroField.text = k === "macro" ? text : ""
        notifyField.text = k === "notify" ? text : ""
        obsNameField.text = k === "obs-scene" || k === "obs-mute" ? text : ""
        openField.text = k === "open" ? text : ""
        if (k === "launch")
            refreshLaunchChoices(text)
        else if (installedApps !== null)
            refreshLaunchChoices("") // an application that is not installed belonged to another key
        typeField.text = k === "text" ? text : ""
        typeEnterBox.checked = k === "text" ? editor.keyTypeEnter(c.cellIndex, slot) : false
        const paste = k === "text" ? editor.keyTypePaste(c.cellIndex, slot) : "ctrl+v" // c.cellIndex: keyIndex may not have caught up yet
        let known = false
        for (const s of standardPastes)
            known = known || s.value === paste
        pasteChoices = known ? standardPastes : standardPastes.concat([{ value: paste, text: paste }])
        pasteBox.currentIndex = pasteBox.indexOfValue(paste)
        buttonBox.currentIndex = buttonBox.indexOfValue(k === "click" ? text : "left")
        directionBox.currentIndex = directionBox.indexOfValue(k === "scroll" ? text : "up")
        notchesBox.value = k === "scroll" ? amountOfSlot(c) : 1
        holdBox.checked = c && slot === 0 ? c.hold : false
        const target = targetOfSlot(c)
        pageBox.currentIndex = target !== "" ? pageBox.indexOfValue(target) : 0
        error = ""
        iconProblem = ""
    }

    function apply() {
        if (keyIndex < 0)
            return
        if (draftKind === "text") { // typed text has more to it than one string
            error = editor.setKeyTypeAction(keyIndex, typeField.text, typeEnterBox.checked, pasteBox.currentValue, slot)
            return
        }
        let text = ""
        switch (draftKind) {
        case "keys": text = keysField.text.trim(); break
        case "click": text = buttonBox.currentValue; break
        case "scroll": text = directionBox.currentValue; break
        case "run": text = runField.text; break
        case "macro": text = macroField.text; break
        case "notify": text = notifyField.text; break
        case "obs-scene": case "obs-mute": text = obsNameField.text; break
        case "open": text = openField.text.trim(); break
        case "launch": text = launchBox.currentValue ? launchBox.currentValue : ""; break
        case "goto": case "folder": text = pageBox.currentValue; break
        }
        error = editor.setKeyAction(keyIndex, draftKind, text, slot === 0 && holdBox.checked, notchesBox.value, slot)
    }

    function useThemeIcon(name) {
        iconProblem = ed.cell && ed.cell.isLarge ? editor.setLargeCellThemeIcon(name) : editor.setKeyThemeIcon(keyIndex, name, look)
    }

    function useIcon(url) {
        iconProblem = ed.cell && ed.cell.isLarge ? editor.setLargeCellPictureFromFile(url) : editor.setKeyIconFromFile(keyIndex, url, look)
    }

    onCellChanged: {
        if (cell && cell.isLarge)
            slotBar.currentIndex = 0 // the large cell has only the normal press
        lookBar.currentIndex = 0     // and every key starts on its first look
        sync()
    }
    onLookChanged: sync()
    onSlotChanged: sync()
    Connections {
        target: ed.cell
        ignoreUnknownSignals: true
        function onKindChanged() { ed.sync() }
        function onActionTextChanged() { ed.sync() }
        function onLabelChanged() { ed.sync() }
        function onHoldChanged() { ed.sync() }
        function onTargetChanged() { ed.sync() }
        function onAmountChanged() { ed.sync() }
        function onLookCountChanged() { ed.sync() }
        function onLooksChanged() { ed.sync() }
        function onCycleChanged() { ed.sync() }
        function onLongKindChanged() { ed.sync() }
        function onLongTextChanged() { ed.sync() }
        function onLongAmountChanged() { ed.sync() }
        function onLongTargetChanged() { ed.sync() }
        function onDoubleKindChanged() { ed.sync() }
        function onDoubleTextChanged() { ed.sync() }
        function onDoubleAmountChanged() { ed.sync() }
        function onDoubleTargetChanged() { ed.sync() }
    }

    KIconThemes.IconDialog {
        id: iconDialog
        objectName: "iconDialog"
        onIconNameChanged: if (iconName !== "") ed.useThemeIcon(iconName)
    }
    FileDialog {
        id: openDialog
        objectName: "openDialog"
        title: i18n("Choose a file to open")
        onAccepted: {
            openField.text = decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, "")) // a path, not a percent-encoded link
            ed.apply()
        }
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
        objectName: "keyGestureSummary"
        Layout.fillWidth: true
        visible: ed.cell !== null && ed.cell.gestureSummary !== ""
        wrapMode: Text.Wrap
        text: ed.cell ? ed.cell.gestureSummary : ""
        color: Kirigami.Theme.disabledTextColor
    }
    QQC2.Label {
        objectName: "largeCellNote"
        Layout.fillWidth: true
        visible: ed.cell !== null && ed.cell.isLarge
        wrapMode: Text.Wrap
        text: i18n("The label is drawn at the bottom right. The clock or the load is drawn over the picture by the deck. The picture is the background of this cell on every page.")
        color: Kirigami.Theme.disabledTextColor
    }

    // The same form edits whichever way of pressing is chosen here. A dot says the way has something.
    QQC2.TabBar {
        id: slotBar
        objectName: "slotBar"
        Layout.fillWidth: true
        QQC2.TabButton {
            objectName: "slotTab0"
            text: i18n("Pressed")
        }
        QQC2.TabButton {
            objectName: "slotTab1"
            enabled: !(ed.cell && ed.cell.isLarge)
            text: ed.cell && ed.cell.longKind !== "none" ? i18n("Held") + " •" : i18n("Held")
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("What the key does when it is held for about a second")
        }
        QQC2.TabButton {
            objectName: "slotTab2"
            enabled: !(ed.cell && ed.cell.isLarge)
            text: ed.cell && ed.cell.doubleKind !== "none" ? i18n("Pressed twice") + " •" : i18n("Pressed twice")
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("What the key does when it is pressed twice in a row")
        }
    }
    QQC2.Label {
        objectName: "gestureWaitNote"
        Layout.fillWidth: true
        visible: ed.cell !== null && ed.cell.hasGestures
        wrapMode: Text.Wrap
        text: i18n("A key with a held or a twice-pressed action acts when it comes up, and waits a moment for a second press if it has a twice-pressed one.")
        color: Kirigami.Theme.disabledTextColor
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true
        // The looks of the key: its own and the ones added here. The label and the picture below belong to the chosen one; the deck
        // shows one at a time (the key's first until something changes it).
        RowLayout {
            Kirigami.FormData.label: i18n("Look:")
            visible: ed.cell !== null && !ed.cell.isLarge
            QQC2.TabBar {
                id: lookBar
                objectName: "lookBar"
                Repeater {
                    model: ed.cell ? ed.cell.lookCount : 1
                    QQC2.TabButton {
                        objectName: "lookTab"
                        required property int index
                        text: i18n("Look %1", index + 1)
                    }
                }
            }
            QQC2.ToolButton {
                objectName: "addLookButton"
                icon.name: "list-add"
                enabled: ed.cell !== null && ed.cell.lookCount < 8
                onClicked: {
                    const n = ed.editor.addKeyLook(ed.keyIndex)
                    if (n > 0)
                        lookBar.currentIndex = n
                }
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Add another look to this key")
            }
            QQC2.ToolButton {
                objectName: "removeLookButton"
                icon.name: "list-remove"
                visible: ed.cell !== null && ed.cell.lookCount >= 2
                onClicked: {
                    const was = lookBar.currentIndex
                    ed.error = ed.editor.removeKeyLook(ed.keyIndex, was)
                    lookBar.currentIndex = Math.max(0, Math.min(was, ed.cell.lookCount - 1))
                }
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Remove this look")
            }
        }
        QQC2.CheckBox {
            objectName: "cycleBox"
            visible: ed.cell !== null && !ed.cell.isLarge && ed.cell.lookCount >= 2
            text: i18n("Pressing the key shows its next look")
            checked: ed.cell ? ed.cell.cycle : false
            onClicked: ed.error = ed.editor.setKeyCycle(ed.keyIndex, checked)
        }
        QQC2.TextField {
            id: labelField
            objectName: "labelField"
            Kirigami.FormData.label: i18n("Label:")
            Layout.fillWidth: true
            enabled: ed.cell !== null
            placeholderText: ed.cell && ed.cell.isLarge ? i18n("Shown at the bottom right") : i18n("Shown on the key")
            onEditingFinished: ed.editor.setKeyText(ed.keyIndex, text, ed.look)
        }
        RowLayout {
            Kirigami.FormData.label: i18n("Picture:")
            QQC2.Button {
                objectName: "themeIconButton"
                text: i18n("Icon…")
                icon.name: "preferences-desktop-icons"
                enabled: ed.cell !== null
                onClicked: iconDialog.open()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Choose an icon from your desktop's icon theme")
            }
            QQC2.Button {
                objectName: "iconButton"
                text: i18n("Picture…")
                icon.name: "document-open"
                enabled: ed.cell !== null
                onClicked: picker.open()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: ed.cell && ed.cell.isLarge ? i18n("Use a picture as the large cell's background") : i18n("Use a picture from a file")
            }
            QQC2.Button {
                objectName: "removeIconButton"
                text: i18n("Remove")
                icon.name: "edit-delete"
                enabled: ed.cell !== null && (ed.cell.isLarge ? ed.editor.largeCellPicture !== "" : ed.iconOfLook(ed.cell) !== "")
                onClicked: ed.cell.isLarge ? ed.editor.setLargeCellPicture("") : ed.editor.setKeyIcon(ed.keyIndex, "", ed.look)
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
            id: largeCellBox
            objectName: "largeCellBox"
            visible: ed.cell !== null && ed.cell.isLarge
            Kirigami.FormData.label: i18n("Large cell shows:")
            Layout.fillWidth: true
            textRole: "text"
            valueRole: "value"
            model: [
                { value: "background", text: i18n("Nothing") },
                { value: "clock", text: i18n("Analog clock") },
                { value: "digital", text: i18n("Digital time") },
                { value: "digital-weekday", text: i18n("Digital time and weekday") },
                { value: "digital-date", text: i18n("Digital time and date") },
                { value: "digital-datetime", text: i18n("Digital date, time and weekday") },
                { value: "stats", text: i18n("CPU, memory and GPU load") }
            ]
            // indexOfValue() is not reactive, so the index is set when the control exists and whenever the setting changes
            function sync() { currentIndex = indexOfValue(ed.editor.largeCell) }
            Component.onCompleted: sync()
            Connections {
                target: ed.editor
                function onSettingsChanged() { largeCellBox.sync() }
            }
            onActivated: ed.editor.largeCell = currentValue
        }
        QQC2.Label {
            objectName: "largeCellModeNote"
            Layout.fillWidth: true
            visible: ed.cell !== null && ed.cell.isLarge
            wrapMode: Text.Wrap
            color: Kirigami.Theme.disabledTextColor
            text: i18n("The deck draws this over the large cell's picture. With no picture chosen, the background is black so it stays readable.")
        }
        QQC2.TextField {
            id: captionField
            objectName: "captionField"
            Kirigami.FormData.label: i18n("Caption:")
            Layout.fillWidth: true
            // Words are drawn only when the cell shows nothing else: the clock or the load covers the picture
            visible: ed.cell !== null && ed.cell.isLarge && ed.editor.largeCell === "background"
            maximumLength: 80
            placeholderText: i18n("A few words drawn on the picture")
            // text is not a binding (typing replaces a binding), so it is set when the control exists and whenever a setting changes
            function sync() { text = ed.editor.largeCellText }
            Component.onCompleted: sync()
            Connections {
                target: ed.editor
                function onSettingsChanged() { captionField.sync() }
            }
            onEditingFinished: ed.editor.largeCellText = text
        }
        QQC2.Label {
            objectName: "captionNote"
            Layout.fillWidth: true
            visible: captionField.visible
            wrapMode: Text.Wrap
            color: Kirigami.Theme.disabledTextColor
            text: i18n("Drawn near the bottom of the picture, in white with a dark outline. Choose a picture above, or leave it black.")
        }
        QQC2.CheckBox {
            objectName: "twelveHourBox"
            visible: ed.cell !== null && ed.cell.isLarge && ed.editor.largeCell.indexOf("digital") === 0
            text: i18n("12-hour clock")
            checked: ed.editor.largeCellTwelveHour
            onClicked: ed.editor.largeCellTwelveHour = checked
        }

        QQC2.ComboBox {
            id: kindBox
            objectName: "kindBox"
            Kirigami.FormData.label: ed.kindLabel
            Layout.fillWidth: true
            model: ed.kinds
            textRole: "text"
            valueRole: "value"
            onActivated: {
                ed.draftKind = currentValue
                if (ed.draftKind === "launch")
                    ed.refreshLaunchChoices("")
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
        QQC2.TextField {
            id: obsNameField
            objectName: "obsNameField"
            Kirigami.FormData.label: ed.draftKind === "obs-scene" ? i18n("Scene:") : i18n("Input:")
            Layout.fillWidth: true
            visible: ed.obsNeedsName
            placeholderText: ed.draftKind === "obs-scene" ? i18n("The scene's name, exactly as in OBS") : i18n("The audio input's name, exactly as in OBS")
            onEditingFinished: ed.apply()
        }
        QQC2.Label {
            objectName: "obsHint"
            Layout.fillWidth: true
            visible: ed.isObs
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: ed.slot !== 0
                ? i18n("KDeck reaches OBS through its WebSocket server: enable it in OBS under Tools ▸ WebSocket Server Settings, then enter its address and password on the Settings tab.")
                : i18n("KDeck reaches OBS through its WebSocket server: enable it in OBS under Tools ▸ WebSocket Server Settings, then enter its address and password on the Settings tab. To show what OBS is doing on this key, give it a second look: it is shown while recording, streaming, on, live or muted, and the first look otherwise.")
        }
        QQC2.ScrollView {
            Kirigami.FormData.label: i18n("Text:")
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            visible: ed.draftKind === "text"
            QQC2.TextArea {
                id: typeField
                objectName: "typeField"
                wrapMode: TextEdit.Wrap
                placeholderText: i18n("The text to send, for example Thanks, received! 👍")
                // applied when you leave the box: pressing Enter here adds a line break
                onActiveFocusChanged: if (!activeFocus && ed.draftKind === "text") ed.apply()
            }
        }
        QQC2.CheckBox {
            id: typeEnterBox
            objectName: "typeEnterBox"
            visible: ed.draftKind === "text"
            text: i18n("Press Enter afterwards (for example to send a chat message)")
            onClicked: ed.apply()
        }
        QQC2.ComboBox {
            id: pasteBox
            objectName: "pasteBox"
            Kirigami.FormData.label: i18n("Paste with:")
            visible: ed.draftKind === "text"
            textRole: "text"
            valueRole: "value"
            model: ed.pasteChoices
            onActivated: ed.apply()
        }
        QQC2.Label {
            objectName: "typeNote"
            Layout.fillWidth: true
            visible: ed.draftKind === "text"
            wrapMode: Text.Wrap
            color: Kirigami.Theme.disabledTextColor
            text: i18n("The text is pasted through the clipboard (Klipper), so emoji and every keyboard layout work. Your clipboard is put back afterwards, but only if it held text: a copied picture is lost. Klipper's history will show the text. Terminals paste with Ctrl+Shift+V.")
        }
        RowLayout {
            Kirigami.FormData.label: i18n("Address or file:")
            Layout.fillWidth: true
            visible: ed.draftKind === "open"
            QQC2.TextField {
                id: openField
                objectName: "openField"
                Layout.fillWidth: true
                placeholderText: i18n("https://example.com or /home/you/file.pdf")
                onEditingFinished: ed.apply()
            }
            QQC2.Button {
                objectName: "openFileButton"
                icon.name: "document-open"
                onClicked: openDialog.open()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Choose a file")
            }
        }
        QQC2.Label {
            objectName: "openNote"
            Layout.fillWidth: true
            visible: ed.draftKind === "open"
            wrapMode: Text.Wrap
            color: Kirigami.Theme.disabledTextColor
            text: i18n("Opened with your desktop's own program for it. Only http, https and mailto addresses, or a full path to a file or folder (it may start with ~/).")
        }
        QQC2.ComboBox {
            id: launchBox
            objectName: "launchBox"
            Kirigami.FormData.label: i18n("Application:")
            Layout.fillWidth: true
            visible: ed.draftKind === "launch"
            model: ed.launchChoices
            textRole: "name"
            valueRole: "id"
            onVisibleChanged: if (visible && ed.installedApps === null) ed.refreshLaunchChoices("")
            onActivated: ed.apply()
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
            // Only the normal press can be held, and not on a key that has a held or a twice-pressed action (it acts when it comes up)
            visible: ed.slot === 0 && (ed.draftKind === "keys" || ed.draftKind === "click" || ed.draftKind === "scroll")
            enabled: !(ed.cell && ed.cell.hasGestures)
            text: i18n("Keep it held while the key is held")
            onClicked: ed.apply()
        }
        QQC2.Label {
            objectName: "holdNote"
            Layout.fillWidth: true
            visible: holdBox.visible && !holdBox.enabled
            wrapMode: Text.Wrap
            text: i18n("A key with a long or double press acts when it comes up, so it cannot be held. Take those away first.")
            color: Kirigami.Theme.disabledTextColor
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
