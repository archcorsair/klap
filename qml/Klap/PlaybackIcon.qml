pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// Play triangle or pause bars, drawn as shapes so they do not depend on font glyphs.
Item {
    id: icon
    property bool playing: false
    property color color: Theme.text
    implicitWidth: 16
    implicitHeight: 16

    Shape {
        anchors.centerIn: parent
        width: 14
        height: 16
        visible: !icon.playing
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 0
            strokeColor: "transparent"
            fillColor: icon.color
            joinStyle: ShapePath.RoundJoin
            startX: 1; startY: 0
            PathLine { x: 14; y: 8 }
            PathLine { x: 1; y: 16 }
            PathLine { x: 1; y: 0 }
        }
    }
    Row {
        anchors.centerIn: parent
        spacing: 4
        visible: icon.playing
        Repeater {
            model: 2
            Rectangle {
                width: 4
                height: 14
                radius: 1
                color: icon.color
            }
        }
    }
}
