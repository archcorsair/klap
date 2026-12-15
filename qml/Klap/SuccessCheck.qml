pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// A filled circle that pops in, then a checkmark that draws itself.
Item {
    id: check
    property color color: Theme.success
    property color markColor: Theme.canvas
    // 0–1 progress of the stroke along the two checkmark segments.
    property real stroke: 0
    implicitWidth: 18
    implicitHeight: 18

    function play(): void {
        intro.restart()
    }

    // Checkmark corners in an 18 px box; the short leg is ~34% of the length.
    readonly property point start: Qt.point(5, 9.5)
    readonly property point corner: Qt.point(8, 12.5)
    readonly property point end: Qt.point(13.5, 6.5)
    readonly property real split: 0.343
    readonly property point tip: stroke <= split
        ? Qt.point(start.x + (corner.x - start.x) * stroke / split,
                   start.y + (corner.y - start.y) * stroke / split)
        : Qt.point(corner.x + (end.x - corner.x) * (stroke - split) / (1 - split),
                   corner.y + (end.y - corner.y) * (stroke - split) / (1 - split))

    Rectangle {
        id: disc
        anchors.centerIn: parent
        width: check.width
        height: check.height
        radius: width / 2
        color: check.color
        scale: 0
    }
    Shape {
        anchors.fill: parent
        visible: check.stroke > 0
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 2
            strokeColor: check.markColor
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            startX: check.start.x
            startY: check.start.y
            PathLine {
                x: check.stroke <= check.split ? check.tip.x : check.corner.x
                y: check.stroke <= check.split ? check.tip.y : check.corner.y
            }
            PathLine { x: check.tip.x; y: check.tip.y }
        }
    }
    SequentialAnimation {
        id: intro
        ScriptAction { script: { disc.scale = 0; check.stroke = 0 } }
        NumberAnimation { target: disc; property: "scale"; to: 1; duration: 260; easing.type: Easing.OutBack }
        NumberAnimation { target: check; property: "stroke"; to: 1; duration: 240; easing.type: Easing.OutCubic }
    }
}
