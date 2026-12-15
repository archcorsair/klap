pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Klap

ApplicationWindow {
    id: capture
    objectName: "captureWindow"
    required property AppController controller
    property bool trayAvailable: false
    readonly property bool recording: controller.state === AppController.Recording
    readonly property bool selecting: controller.state === AppController.Selecting
    signal recordRequested()
    signal stopRequested()
    signal editorRequested()
    signal diagnosticsRequested()
    signal quitRequested()
    flags: Qt.Window | Qt.FramelessWindowHint
    width: 376
    minimumWidth: 376
    maximumWidth: 376
    readonly property int preferredHeight: Math.ceil(content.implicitHeight) + 40
    height: preferredHeight
    minimumHeight: preferredHeight
    maximumHeight: preferredHeight
    title: recording ? qsTr("Klap — recording") : qsTr("Klap")
    color: "transparent"
    palette.windowText: Theme.text
    palette.text: Theme.text
    palette.base: Theme.field
    palette.button: Theme.field
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    onClosing: function(event) {
        event.accepted = false
        if (capture.trayAvailable)
            capture.hide()
        else
            capture.quitRequested()
    }
    Shortcut { sequence: "Escape"; enabled: capture.visible; onActivated: capture.close() }

    component SurfaceButton: EditorButton {
        id: surface
        implicitHeight: 44
        background: Rectangle {
            radius: 8
            color: surface.down ? Theme.pressed : surface.hovered ? Theme.hover : Theme.card
            border.color: surface.visualFocus ? Theme.accent : Theme.border
            border.width: surface.visualFocus ? 2 : 1
        }
    }
    component CaptureMenuItem: MenuItem {
        id: item
        implicitWidth: 172
        implicitHeight: 36
        contentItem: Text {
            text: item.text
            color: item.enabled ? Theme.text : Theme.textDisabled
            font.pixelSize: 13
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 5
            color: item.highlighted ? Theme.hover : "transparent"
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: 14
        color: Theme.panel
        border.width: 1
        border.color: capture.active ? Theme.borderActive : Theme.border
    }
    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 20
        spacing: 12
        Item {
            Layout.fillWidth: true
            implicitHeight: 34
            Layout.bottomMargin: 6
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressed: capture.startSystemMove()
            }
            RowLayout {
                anchors.fill: parent
                spacing: 9
                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 8
                    color: Theme.accent
                    Rectangle {
                        anchors.centerIn: parent
                        width: 12
                        height: 12
                        radius: 6
                        color: Theme.accentText
                    }
                    Accessible.ignored: true
                }
                Label {
                    text: qsTr("klap")
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                EditorButton {
                    id: moreButton
                    text: "⋯"
                    Accessible.name: qsTr("More options")
                    helpText: qsTr("More options")
                    onClicked: options.open()
                    Menu {
                        id: options
                        objectName: "captureOverflowMenu"
                        x: moreButton.width - width
                        y: moreButton.height + 4
                        popupType: Popup.Item
                        padding: 6
                        // A Menu takes its width from its background, not its items; size it to the items.
                        background: Rectangle {
                            implicitWidth: 172 + 2 * options.padding
                            color: Theme.surface
                            border.color: Theme.borderStrong
                            radius: 8
                        }
                        CaptureMenuItem {
                            objectName: "captureMenuDiagnostics"
                            text: qsTr("Diagnostics…")
                            onTriggered: capture.diagnosticsRequested()
                        }
                        CaptureMenuItem {
                            text: qsTr("Quit Klap")
                            enabled: !capture.controller.busy
                            onTriggered: capture.quitRequested()
                        }
                    }
                }
                EditorButton {
                    objectName: "closeCapture"
                    text: "×"
                    font.pixelSize: 21
                    Accessible.name: capture.trayAvailable ? qsTr("Hide to tray") : qsTr("Close Klap")
                    helpText: Accessible.name
                    onClicked: capture.close()
                }
            }
        }
        Label {
            visible: capture.recording
            text: "●  " + Math.floor(capture.controller.elapsedMs / 60000).toString().padStart(2, "0")
                + ":" + Math.floor(capture.controller.elapsedMs / 1000 % 60).toString().padStart(2, "0")
            color: Theme.recording
            font.pixelSize: 28
            font.family: "monospace"
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
        EditorButton {
            objectName: "captureNewRecording"
            text: qsTr("New recording")
            primary: true
            visible: !capture.controller.busy
            enabled: !capture.controller.busy
            implicitHeight: 50
            font.pixelSize: 15
            font.weight: Font.DemiBold
            Layout.fillWidth: true
            onClicked: capture.recordRequested()
        }
        EditorButton {
            objectName: "stopCapture"
            text: capture.selecting ? qsTr("Cancel selection") : qsTr("Stop recording")
            primary: true
            visible: capture.selecting || capture.recording
            enabled: capture.selecting || capture.recording
            implicitHeight: 50
            font.pixelSize: 15
            Layout.fillWidth: true
            onClicked: capture.stopRequested()
        }
        SurfaceButton {
            objectName: "showEditor"
            text: qsTr("Edit recording")
            visible: !capture.controller.busy && capture.controller.source.toString().length > 0
            helpText: qsTr("Open the current recording in the editor")
            Layout.fillWidth: true
            onClicked: capture.editorRequested()
        }
        Label {
            text: capture.controller.status
            color: Theme.textMuted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            font.pixelSize: 12
            lineHeight: 1.2
        }
    }
}
