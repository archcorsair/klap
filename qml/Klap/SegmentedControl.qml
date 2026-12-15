pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// A row of mutually exclusive labelled choices. Emits activated(index) whenever the
// selection changes; currentIndex may be -1 to show no choice selected.
TabBar {
    id: control
    property var model: []
    // Width of every segment.
    property real segmentWidth: 72
    // Detached pills instead of one joined field.
    property bool chips: false
    signal activated(int index)
    onCurrentIndexChanged: activated(currentIndex)
    implicitWidth: model.length * segmentWidth + (model.length - 1) * spacing + leftPadding + rightPadding
    implicitHeight: 28
    padding: chips ? 0 : 2
    spacing: 2
    background: Rectangle {
        color: control.chips ? "transparent" : Theme.field
        radius: 5
    }
    Repeater {
        model: control.model
        TabButton {
            id: choice
            required property string modelData
            required property int index
            width: control.segmentWidth
            // TabBar leaves the old button checked when currentIndex becomes -1; follow it explicitly.
            checked: control.currentIndex === choice.index
            implicitHeight: control.chips ? 26 : 24
            padding: 5
            font.pixelSize: 12
            contentItem: Text {
                text: choice.modelData
                font: choice.font
                color: !choice.enabled ? Theme.textDisabled : choice.checked ? Theme.accent : Theme.textMuted
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            background: Rectangle {
                radius: 4
                color: choice.checked ? Theme.accentTint : choice.hovered ? Theme.hover : "transparent"
                border.width: choice.visualFocus || (control.chips && !choice.checked) ? 1 : 0
                border.color: choice.visualFocus || choice.checked ? Theme.accent : Theme.border
            }
        }
    }
}
