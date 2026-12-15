pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: header
    property bool busy: false
    property real cornerRadius: 0
    // Clip details shown beside the title, e.g. "1920 × 1080 · 12.4 s".
    property string subtitle: qsTr("Recording")
    signal newRecordingRequested()
    // True while the ••• menu is open, so the editor's shortcuts leave its keys alone.
    readonly property bool menuOpen: moreMenu.visible
    signal shortcutsRequested()
    signal diagnosticsRequested()
    signal closeRequested()
    implicitHeight: 46
    color: Theme.surface
    topLeftRadius: cornerRadius
    topRightRadius: cornerRadius
    component EditorMenuItem: MenuItem {
        id: item
        // Shortcut shown right-aligned in muted text.
        property string hint: ""
        implicitWidth: 180
        implicitHeight: 34
        leftPadding: 10
        rightPadding: 10
        font.pixelSize: 12
        contentItem: Item {
            implicitWidth: itemText.implicitWidth
            implicitHeight: itemText.implicitHeight
            Text {
                id: itemText
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: item.text
                font: item.font
                color: item.enabled ? Theme.text : Theme.textDisabled
            }
            Text {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: item.hint.length > 0
                text: item.hint
                font.pixelSize: 11
                color: Theme.textMuted
            }
        }
        background: Rectangle {
            radius: 5
            color: item.highlighted ? Theme.hover : "transparent"
            border.width: item.visualFocus ? 1 : 0
            border.color: Theme.accent
        }
    }
    // Empty header space moves the frameless editor; double-click maximizes.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onPressed: {
            const window = header.Window.window
            if (window)
                window.startSystemMove()
        }
        onDoubleClicked: {
            const window = header.Window.window
            if (window)
                window.visibility = window.visibility === Window.Maximized ? Window.Windowed : Window.Maximized
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 8
        spacing: 6
        Label {
            text: qsTr("klap")
            color: Theme.text
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }
        Label {
            objectName: "clipInfo"
            text: header.subtitle
            color: Theme.textMuted
            font.pixelSize: 12
            font.features: { "tnum": 1 }
            elide: Text.ElideRight
            Layout.leftMargin: 6
            Layout.fillWidth: true
        }
        EditorButton {
            objectName: "selectCapture"
            text: qsTr("New take")
            enabled: !header.busy
            helpText: qsTr("Record a screen or region")
            onClicked: header.newRecordingRequested()
        }
        EditorButton {
            id: moreButton
            text: qsTr("•••")
            Accessible.name: qsTr("More options")
            helpText: qsTr("More options")
            onClicked: moreMenu.open()
            Menu {
                id: moreMenu
                x: moreButton.width - width
                y: moreButton.height
                objectName: "editorOverflowMenu"
                popupType: Popup.Item
                padding: 6
                // A Menu takes its width from its background, not its items; size it to the items.
                background: Rectangle {
                    implicitWidth: 180 + 2 * moreMenu.padding
                    color: Theme.surface
                    border.color: Theme.borderStrong
                    radius: 7
                }
                EditorMenuItem {
                    objectName: "menuShortcuts"
                    text: qsTr("Keyboard shortcuts")
                    hint: qsTr("Ctrl+/")
                    onTriggered: header.shortcutsRequested()
                }
                EditorMenuItem {
                    objectName: "menuDiagnostics"
                    text: qsTr("Diagnostics…")
                    onTriggered: header.diagnosticsRequested()
                }
            }
        }
        EditorButton {
            text: qsTr("×")
            font.pixelSize: 21
            Accessible.name: qsTr("Close editor")
            helpText: qsTr("Close editor")
            enabled: !header.busy
            onClicked: header.closeRequested()
        }
    }
}
