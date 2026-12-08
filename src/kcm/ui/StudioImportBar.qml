// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// Brings a layout exported from Ulanzi Studio across. Like loading a ready-made profile it replaces the pages as an
/// unsaved edit (Reset takes it back, Apply sends it) and keeps the user's brightness, label style and large cell. What could
/// not be carried over is listed, so nothing is lost without being said.
ColumnLayout {
    id: bar
    objectName: "studioImportBar"
    property var editor
    property bool succeeded: false
    property string summary: ""
    property var notes: []

    spacing: Kirigami.Units.smallSpacing

    function importFile(url) {
        const r = bar.editor.importStudioProfile(url)
        bar.succeeded = r.ok
        message.visible = true
        if (!r.ok) {
            bar.summary = r.error
            bar.notes = []
            return
        }
        bar.summary = r.name !== ""
            ? i18n("Imported “%1”: %2 pages with %3 keys. Nothing is sent to the deck until you press Apply, and Reset takes it back.", r.name, r.pages, r.keys)
            : i18n("Imported %1 pages with %2 keys. Nothing is sent to the deck until you press Apply, and Reset takes it back.", r.pages, r.keys)
        bar.notes = r.notes
    }

    FileDialog {
        id: dialog
        objectName: "studioDialog"
        title: i18n("Choose a profile exported from Ulanzi Studio")
        nameFilters: [i18n("Ulanzi Studio profiles (*.ulanziDeckProfile *.ulanziProfile *.zip)"), i18n("All files (*)")]
        onAccepted: bar.importFile(selectedFile)
    }

    RowLayout {
        Layout.fillWidth: true
        QQC2.Button {
            objectName: "importStudioButton"
            text: i18n("Import from Ulanzi Studio…")
            icon.name: "document-import"
            onClicked: dialog.open()
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Replaces your pages with the layout in a profile exported from Ulanzi Studio (a .ulanziDeckProfile file). Nothing is sent to the deck until you press Apply, and Reset takes it back. Brightness, label style and the large cell stay as they are.")
        }
    }
    Kirigami.InlineMessage {
        id: message
        objectName: "importResult"
        Layout.fillWidth: true
        visible: false // shown by an import, hidden by its close button (which is why this is not a binding)
        showCloseButton: true
        type: bar.succeeded ? Kirigami.MessageType.Positive : Kirigami.MessageType.Error
        text: bar.summary + (bar.notes.length > 0 ? "\n\n• " + bar.notes.join("\n• ") : "")
    }
}
