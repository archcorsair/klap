pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// A keyboard key drawn as a small outlined cap, e.g. "Esc" or "Ctrl".
// Arrow keys ("←", "→", "↑", "↓") are drawn as shapes: font arrow glyphs sit off-centre.
Rectangle {
    id: keyCap
    property string text
    property int pixelSize: 11
    readonly property int arrowDirection: ["→", "↓", "←", "↑"].indexOf(text)
    readonly property bool isArrow: arrowDirection >= 0
    readonly property real arrowSize: Math.round(pixelSize * 0.85)
    implicitWidth: (isArrow ? arrowSize : keyLabel.implicitWidth) + Math.round(pixelSize * 0.75)
    implicitHeight: pixelSize + Math.round(pixelSize * 0.6)
    radius: 4
    color: "transparent"
    border.width: 1
    border.color: Theme.borderStrong
    Accessible.name: text
    Text {
        id: keyLabel
        anchors.centerIn: parent
        visible: !keyCap.isArrow
        text: keyCap.text
        font.family: "monospace"
        font.pixelSize: keyCap.pixelSize
        color: Theme.text
    }
    // A right-pointing arrow rotated to the key's direction, centred in the cap.
    Shape {
        anchors.centerIn: parent
        visible: keyCap.isArrow
        width: keyCap.arrowSize
        height: keyCap.arrowSize
        rotation: keyCap.arrowDirection * 90
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Theme.text
            strokeWidth: 1.5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            startX: 1
            startY: keyCap.arrowSize / 2
            PathLine { x: keyCap.arrowSize - 1; y: keyCap.arrowSize / 2 }
            PathMove { x: keyCap.arrowSize * 0.55; y: keyCap.arrowSize * 0.18 }
            PathLine { x: keyCap.arrowSize - 1; y: keyCap.arrowSize / 2 }
            PathLine { x: keyCap.arrowSize * 0.55; y: keyCap.arrowSize * 0.82 }
        }
    }
}
