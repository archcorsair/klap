pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Dialog {
    id: dialog
    parent: Overlay.overlay
    anchors.centerIn: parent
    popupType: Popup.Window
    property int minimumDialogWidth: 440 + 2 * shadowMargin
    property int minimumDialogHeight: Math.ceil(implicitHeight)
    readonly property var nativeWindow: contentItem.Window.window
    // Corner radius of the window behind the dialog; the modal dim follows it so the
    // window's transparent rounded corners are not painted dark.
    property real hostRadius: 0
    // Transparent margin inside the dialog window that holds the drawn shadow.
    readonly property int shadowMargin: 18
    // "warning" shows an amber badge beside the title; empty shows none.
    property string badge: ""
    readonly property int badgeSize: 32
    readonly property int badgeSpacing: 12
    // Content indent that lines body text up with the title when a badge is shown.
    readonly property int titleIndent: badge.length > 0 ? badgeSize + badgeSpacing : 0
    // Popup windows get no Qt flag property; drop the system frame on the native window
    // and let the rounded card below show through.
    function makeFrameless(): void {
        const window = nativeWindow
        if (!window || popupType !== Popup.Window)
            return
        if (!(window.flags & Qt.FramelessWindowHint))
            window.flags = window.flags | Qt.FramelessWindowHint
        window.color = "transparent"
    }
    onAboutToShow: makeFrameless()
    onOpened: makeFrameless()
    // Native Popup.Window creation negotiates its size from these implicit dimensions.
    implicitWidth: 520 + 2 * shadowMargin
    width: implicitWidth
    height: implicitHeight
    leftPadding: 24 + shadowMargin
    rightPadding: 24 + shadowMargin
    topPadding: 6
    bottomPadding: 8
    modal: true
    palette.window: Theme.surface
    palette.windowText: Theme.text
    palette.text: Theme.text
    palette.base: Theme.field
    palette.button: Theme.field
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    Binding {
        target: dialog.nativeWindow
        property: "minimumWidth"
        value: dialog.minimumDialogWidth
        when: dialog.opened && dialog.popupType === Popup.Window
    }
    Binding {
        target: dialog.nativeWindow
        property: "minimumHeight"
        value: dialog.minimumDialogHeight
        when: dialog.opened && dialog.popupType === Popup.Window
    }
    Overlay.modal: Rectangle {
        color: Theme.dialogDim
        radius: dialog.hostRadius
    }
    // The card sits inside a transparent margin; layered rounded rectangles below it form a
    // soft shadow (KWin draws none for frameless windows, and this renders on any backend).
    background: Item {
        Repeater {
            model: 7
            Rectangle {
                required property int index
                readonly property int spread: 2 + index * 2
                x: card.x - spread
                y: card.y - spread + 5
                width: card.width + 2 * spread
                height: card.height + 2 * spread
                radius: card.radius + spread
                color: Theme.shadow
                opacity: 0.045 * (1 - index / 7)
            }
        }
        Rectangle {
            id: card
            anchors.fill: parent
            anchors.margins: dialog.shadowMargin
            color: Theme.surface
            border.color: Theme.borderStrong
            radius: 14
        }
    }
    // Title row doubles as the drag handle, since the window has no title bar.
    header: Item {
        implicitHeight: titleRow.implicitHeight + 32 + dialog.shadowMargin
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            onPressed: if (dialog.nativeWindow) dialog.nativeWindow.startSystemMove()
        }
        RowLayout {
            id: titleRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 24 + dialog.shadowMargin
            anchors.rightMargin: 24 + dialog.shadowMargin
            anchors.bottomMargin: 6
            spacing: dialog.badgeSpacing
            Rectangle {
                visible: dialog.badge === "warning"
                Layout.preferredWidth: dialog.badgeSize
                Layout.preferredHeight: dialog.badgeSize
                Layout.alignment: Qt.AlignTop
                radius: width / 2
                color: Theme.accentTint
                Text {
                    anchors.centerIn: parent
                    text: "!"
                    color: Theme.accent
                    font.pixelSize: 17
                    font.weight: Font.Bold
                }
                Accessible.ignored: true
            }
            Label {
                text: dialog.title
                color: Theme.text
                font.pixelSize: 17
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.badge.length > 0 ? dialog.badgeSize : 0
            }
        }
    }
    footer: DialogButtonBox {
        alignment: Qt.AlignRight
        leftPadding: 24 + dialog.shadowMargin
        rightPadding: 18 + dialog.shadowMargin
        topPadding: 14
        bottomPadding: 18 + dialog.shadowMargin
        spacing: 8
        standardButtons: dialog.standardButtons
        delegate: EditorButton {
            leftPadding: 16
            rightPadding: 16
            implicitHeight: 34
        }
        onAccepted: dialog.accept()
        onRejected: dialog.reject()
        background: Rectangle { color: "transparent" }
    }
}
