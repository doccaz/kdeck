// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/// Per-application pages: when a window that fits a rule is focused, the deck shows that rule's page, and it goes back to
/// the page you had chosen when no rule fits. The first rule that fits wins.
ColumnLayout {
    id: ap
    objectName: "appsPage"
    property var editor
    property string problem: ""
    // What the chooser is for: -1 adds a rule, otherwise the row whose application is being changed.
    property int choosing: -1
    spacing: Kirigami.Units.largeSpacing

    function openChooser(row) {
        choosing = row
        chooser.query = ""
        chooser.refill()
        chooser.open()
        searchField.forceActiveFocus()
    }
    function useApp(id) {
        if (ap.choosing < 0) {
            ap.problem = ap.editor.addRule(id, "", "")
        } else {
            ap.problem = ap.editor.setRuleApp(ap.choosing, id)
        }
        if (ap.problem === "")
            chooser.close()
    }

    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: i18n("Show a page when an application is in front. The deck goes back to the page you chose when none of the rules fit. The first rule that fits wins, so put the more specific ones (with a title) above the general ones. Rules take effect when you press Apply.")
    }
    QQC2.Label {
        objectName: "noRules"
        Layout.fillWidth: true
        visible: ruleList.count === 0
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: i18n("There are no rules yet: the deck always shows the page you chose.")
    }

    Repeater {
        id: ruleList
        model: ap.editor.rules
        delegate: RowLayout {
            id: row
            required property int index
            required property string app
            required property string title
            required property string page
            required property string appName
            required property string appIcon
            objectName: "ruleRow"
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            function save() {
                ap.problem = ap.editor.setRule(row.index, appField.text, titleField.text, pageBox.currentValue)
                if (ap.problem !== "") { // refused: show what the rule really says
                    appField.text = row.app
                    titleField.text = row.title
                    row.syncPage()
                }
            }
            function syncPage() { pageBox.currentIndex = pageBox.indexOfValue(row.page) }

            Kirigami.Icon {
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                source: row.appIcon !== "" ? row.appIcon : "application-x-executable"
            }
            QQC2.TextField {
                id: appField
                objectName: "ruleApp"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                placeholderText: i18n("Application")
                text: row.app
                onEditingFinished: row.save()
                QQC2.ToolTip.visible: hovered && row.appName !== ""
                QQC2.ToolTip.text: row.appName
            }
            QQC2.Button {
                objectName: "ruleChoose"
                icon.name: "view-list-details"
                onClicked: ap.openChooser(row.index)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Choose from the installed applications")
            }
            QQC2.TextField {
                id: titleField
                objectName: "ruleTitle"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                placeholderText: i18n("Title contains (optional)")
                text: row.title
                onEditingFinished: row.save()
            }
            QQC2.ComboBox {
                id: pageBox
                objectName: "rulePage"
                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                model: ap.editor.pages
                textRole: "name"
                valueRole: "pageId"
                Component.onCompleted: row.syncPage()
                onActivated: row.save()
                Connections {
                    target: ap.editor.pages
                    function onModelReset() { row.syncPage() }
                }
            }
            QQC2.ToolButton {
                objectName: "ruleUp"
                icon.name: "go-up"
                enabled: row.index > 0
                onClicked: ap.editor.moveRule(row.index, row.index - 1)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Try this rule earlier")
            }
            QQC2.ToolButton {
                objectName: "ruleDown"
                icon.name: "go-down"
                enabled: row.index < ruleList.count - 1
                onClicked: ap.editor.moveRule(row.index, row.index + 1)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Try this rule later")
            }
            QQC2.ToolButton {
                objectName: "ruleRemove"
                icon.name: "edit-delete"
                onClicked: ap.editor.removeRule(row.index)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: i18n("Remove this rule")
            }
        }
    }

    RowLayout {
        QQC2.Button {
            objectName: "addRuleButton"
            text: i18n("Add a rule…")
            icon.name: "list-add"
            onClicked: ap.openChooser(-1)
        }
    }
    QQC2.Label {
        objectName: "ruleError"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        text: ap.problem
        color: Kirigami.Theme.negativeTextColor
    }
    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Kirigami.Theme.disabledTextColor
        text: i18n("The application is the name of its desktop file (for example org.kde.dolphin) or its window class. To tell apart pages of a web app that runs in a browser, leave the application empty or choose the browser and fill in part of the window's title. KDeck only watches which window is in front while at least one rule exists.")
    }

    QQC2.Popup {
        id: chooser
        objectName: "appChooser"
        property string query: ""
        property var shown: []
        parent: QQC2.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(Kirigami.Units.gridUnit * 28, parent ? parent.width - Kirigami.Units.gridUnit * 2 : 400)
        height: Math.min(Kirigami.Units.gridUnit * 24, parent ? parent.height - Kirigami.Units.gridUnit * 2 : 400)

        function refill() {
            const q = query.trim().toLowerCase()
            const all = ap.editor.installedApps()
            chooser.shown = q === "" ? all : all.filter(a => a.name.toLowerCase().indexOf(q) >= 0 || a.id.toLowerCase().indexOf(q) >= 0)
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: Kirigami.Units.smallSpacing
            Kirigami.SearchField {
                id: searchField
                objectName: "appSearch"
                Layout.fillWidth: true
                placeholderText: i18n("Search applications")
                text: chooser.query
                onTextChanged: { chooser.query = text; chooser.refill() }
            }
            QQC2.Button {
                objectName: "useTypedId"
                Layout.fillWidth: true
                visible: chooser.query.trim() !== ""
                text: i18n("Use “%1” as the application", chooser.query.trim())
                onClicked: ap.useApp(chooser.query.trim())
            }
            ListView {
                id: appList
                objectName: "appList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: chooser.shown
                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    objectName: "appItem"
                    width: ListView.view.width
                    text: modelData.name
                    icon.name: modelData.icon !== "" ? modelData.icon : "application-x-executable"
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: modelData.id
                    onClicked: ap.useApp(modelData.id)
                }
                QQC2.Label {
                    anchors.centerIn: parent
                    visible: appList.count === 0
                    color: Kirigami.Theme.disabledTextColor
                    text: i18n("No installed application matches.")
                }
            }
        }
    }
}
