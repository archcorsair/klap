import QtQuick
import QtQuick.Controls.Basic
import Klap

KlapDialog {
    id: dialog
    required property AppController controller
    title: qsTr("Diagnostics")
    implicitWidth: 680 + 2 * shadowMargin
    implicitHeight: 440 + 2 * shadowMargin
    minimumDialogWidth: 540 + 2 * shadowMargin
    minimumDialogHeight: 340 + 2 * shadowMargin
    standardButtons: Dialog.Close
    ScrollView {
        anchors.fill: parent
        TextArea {
            text: dialog.controller.diagnostics
            readOnly: true
            selectByMouse: true
            color: Theme.text
            font.family: "monospace"
            font.pixelSize: 11
            wrapMode: TextEdit.WrapAnywhere
            background: Rectangle { color: Theme.canvas; radius: 5 }
        }
    }
    Component.onCompleted: open()
}
