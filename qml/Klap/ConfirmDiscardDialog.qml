import QtQuick
import QtQuick.Controls.Basic

KlapDialog {
    id: prompt
    required property string message
    required property string confirmText
    property string cancelText: qsTr("Keep editing")
    modal: true
    standardButtons: Dialog.Yes | Dialog.No
    closePolicy: Popup.NoAutoClose
    badge: "warning"
    Label {
        text: prompt.message
        color: Theme.textMuted
        width: prompt.availableWidth
        leftPadding: prompt.titleIndent
        font.pixelSize: 13
        lineHeight: 1.4
        wrapMode: Text.Wrap
    }
    Component.onCompleted: {
        const confirm = standardButton(Dialog.Yes) as EditorButton
        confirm.text = prompt.confirmText
        // Confirming discards the unexported recording.
        confirm.danger = true
        standardButton(Dialog.No).text = prompt.cancelText
        standardButton(Dialog.No).forceActiveFocus()
        open()
    }
}
