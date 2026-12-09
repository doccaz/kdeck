// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// The pages as buttons, and what can be done with the selected one: rename, make it the first, move it, delete it.
ColumnLayout {
    id: pc
    property var editor
    property var daemon

    property int row: 0
    property int count: 1
    property bool isFolder: false
    function sync() {
        row = editor.selectedPageRow()
        count = editor.pages.rowCount()
        nameField.text = editor.pageName(editor.selectedPage)
        isFolder = editor.pageIsFolder(editor.selectedPage)
    }
    Component.onCompleted: sync()
    Connections {
        target: pc.editor
        function onSelectedPageChanged() { pc.sync() }
        function onProfileChanged() { pc.sync() }
    }

    function remove() { editor.removePage(editor.selectedPage) }

    Kirigami.PromptDialog {
        id: deleteDialog
        objectName: "deleteDialog"
        title: i18n("Delete this page?")
        subtitle: i18n("%1 key(s) on it will be lost, and %2 key(s) that open it will stop doing so.",
                       pc.editor.pageKeyCount(pc.editor.selectedPage), pc.editor.pageReferences(pc.editor.selectedPage))
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: pc.remove()
    }

    Flow {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing
        Repeater {
            model: pc.editor.pages
            delegate: PageChip {
                objectName: "pageChip"
                required property var model
                required property int index
                text: model.name !== "" ? model.name : i18n("Page %1", index + 1) // never show the internal id
                checkable: true
                checked: model.isSelected
                icon.name: pc.daemon.currentPage === model.pageId ? "media-playback-start"
                         : (model.isStart ? "bookmark-new" : (model.isFolder ? "folder" : ""))
                onClicked: pc.editor.selectPage(model.pageId)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: pc.daemon.currentPage === model.pageId ? i18n("Showing on the deck now")
                                 : (model.isStart ? i18n("Shown first") : (model.isFolder ? i18n("A folder: the page keys skip it") : ""))
            }
        }
        PageChip {
            objectName: "addPageButton"
            icon.name: "list-add"
            text: i18n("Add page")
            onClicked: pc.editor.addPage("")
        }
    }

    RowLayout {
        Layout.fillWidth: true
        QQC2.TextField {
            id: nameField
            objectName: "pageNameField"
            Layout.fillWidth: true
            placeholderText: i18n("Page name")
            onEditingFinished: pc.editor.renamePage(pc.editor.selectedPage, text)
        }
        QQC2.CheckBox {
            objectName: "startBox"
            text: i18n("Shown first")
            checked: pc.editor.startPage === pc.editor.selectedPage
            enabled: pc.editor.startPage !== pc.editor.selectedPage // not tied to `checked`: ticking it must not disable it mid-click
            onClicked: pc.editor.setStartPage(pc.editor.selectedPage)
        }
        QQC2.CheckBox {
            objectName: "folderBox"
            text: i18n("Folder")
            checked: pc.isFolder
            onClicked: pc.editor.setPageFolder(pc.editor.selectedPage, checked)
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("A folder is opened by a key and left with Back. The keys that go to the next and the previous page step over it.")
        }
        QQC2.ToolButton {
            objectName: "pageLeftButton"
            icon.name: "go-previous"
            enabled: pc.row > 0
            onClicked: pc.editor.movePage(pc.row, pc.row - 1)
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Move the page earlier")
        }
        QQC2.ToolButton {
            objectName: "pageRightButton"
            icon.name: "go-next"
            enabled: pc.row < pc.count - 1
            onClicked: pc.editor.movePage(pc.row, pc.row + 1)
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Move the page later")
        }
        QQC2.ToolButton {
            objectName: "deletePageButton"
            icon.name: "edit-delete"
            enabled: pc.count > 1
            onClicked: {
                if (pc.editor.pageKeyCount(pc.editor.selectedPage) > 0 || pc.editor.pageReferences(pc.editor.selectedPage) > 0)
                    deleteDialog.open()
                else
                    pc.remove()
            }
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Delete the page")
        }
    }
}
