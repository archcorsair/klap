pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    property bool primary: false
    // Filled red, for confirming a destructive choice.
    property bool danger: false
    property string helpText: ""
    implicitHeight: Math.max(34, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(34, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: 11
    rightPadding: 11
    topPadding: 6
    bottomPadding: 6
    font.pixelSize: 13
    hoverEnabled: true
    contentItem: Text {
        text: button.text
        font: button.font
        color: !button.enabled ? Theme.textDisabled : button.primary ? Theme.accentText : Theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 6
        color: button.danger ? (button.down ? Theme.dangerPressed : button.hovered ? Theme.dangerHover : Theme.danger)
            : button.primary ? (button.down ? Theme.accentPressed : Theme.accent)
            : button.down ? Theme.pressed : button.hovered || button.checked ? Theme.hover : "transparent"
        border.width: button.visualFocus ? 2 : 0
        border.color: Theme.accent
    }
    ToolTip.visible: hovered && helpText.length > 0
    ToolTip.text: helpText
    ToolTip.delay: 600
}
