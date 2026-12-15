pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Cheat sheet for the editor's keyboard shortcuts. Keep in step with PreviewPanel.qml.
KlapDialog {
    id: dialog
    objectName: "shortcutsDialog"
    title: qsTr("Keyboard shortcuts")
    implicitWidth: 600 + 2 * shadowMargin
    standardButtons: Dialog.Close
    // Takes the keyboard focus on opening, so Esc dismisses it.
    focus: true
    // Each row lists alternative key combinations; a combination is its keys, pressed together.
    readonly property var sections: [
        { title: qsTr("Playback"), rows: [
            { keys: [["Space"]], text: qsTr("Play or pause") },
            { keys: [["←"], ["→"]], text: qsTr("Step one frame back or forward") },
            { keys: [["Shift", "←"], ["→"]], text: qsTr("Step one second back or forward") },
            { keys: [["Home"], ["End"]], text: qsTr("Jump to the start or end of the selection") }
        ] },
        { title: qsTr("Trim"), rows: [
            { keys: [["I"]], text: qsTr("Set the selection start to the playhead") },
            { keys: [["O"]], text: qsTr("Set the selection end to the playhead") }
        ] },
        { title: qsTr("Export"), rows: [
            { keys: [["Ctrl", "C"]], text: qsTr("Copy to the clipboard") },
            { keys: [["Ctrl", "S"]], text: qsTr("Save to a file") }
        ] },
        { title: qsTr("Help"), rows: [
            { keys: [["Ctrl", "/"], ["?"]], text: qsTr("Show this list") }
        ] }
    ]
    readonly property int keyColumnWidth: 200
    ColumnLayout {
        width: dialog.availableWidth
        spacing: 14
        Repeater {
            model: dialog.sections
            ColumnLayout {
                id: section
                required property var modelData
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: section.modelData.title
                    color: Theme.textMuted
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 0.6
                    Layout.bottomMargin: 2
                }
                Repeater {
                    model: section.modelData.rows
                    RowLayout {
                        id: shortcutRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 12
                        Row {
                            Layout.preferredWidth: dialog.keyColumnWidth
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 6
                            Repeater {
                                model: shortcutRow.modelData.keys
                                Row {
                                    id: alternative
                                    required property var modelData
                                    required property int index
                                    spacing: 4
                                    Label {
                                        visible: alternative.index > 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        // "or", not "/": the slash is itself a key here.
                                        text: qsTr("or")
                                        color: Theme.textMuted
                                        font.pixelSize: 13
                                    }
                                    Repeater {
                                        model: alternative.modelData
                                        Row {
                                            id: combination
                                            required property string modelData
                                            required property int index
                                            spacing: 4
                                            Label {
                                                visible: combination.index > 0
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: qsTr("+")
                                                color: Theme.textMuted
                                                font.pixelSize: 13
                                            }
                                            KeyCap {
                                                anchors.verticalCenter: parent.verticalCenter
                                                pixelSize: 13
                                                text: combination.modelData
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Label {
                            text: shortcutRow.modelData.text
                            color: Theme.text
                            font.pixelSize: 15
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }
    }
    Component.onCompleted: open()
}
