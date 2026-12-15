pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: timeline
    property real duration: 0
    property real position: 0
    property bool seekable: false
    property var frames: []
    property alias first: trim.first
    property alias second: trim.second
    property alias from: trim.from
    property alias to: trim.to
    readonly property real leftPadding: trim.leftPadding
    readonly property real availableWidth: trim.availableWidth
    readonly property bool editing: trim.first.pressed || trim.second.pressed || playhead.pressed
    signal trimEdited(real start, real end, bool endHandle)
    signal seekRequested(real milliseconds)
    signal editingStarted()
    implicitHeight: 48
    function setValues(start: real, end: real): void { trim.setValues(start, end) }

    RangeSlider {
        id: trim
        anchors.fill: parent
        from: 0
        to: 1
        first.value: 0
        second.value: 1
        stepSize: timeline.duration > 0 ? Math.min(1, 100 / timeline.duration) : 0.01
        leftPadding: 8
        rightPadding: 8
        topPadding: 6
        bottomPadding: 6
        Accessible.name: qsTr("Trim start and end")
        first.onMoved: timeline.trimEdited(first.value, second.value, false)
        second.onMoved: timeline.trimEdited(first.value, second.value, true)
        first.onPressedChanged: if (first.pressed) timeline.editingStarted()
        second.onPressedChanged: if (second.pressed) timeline.editingStarted()

        background: Rectangle {
            id: rail
            x: trim.leftPadding + 7
            y: trim.topPadding
            width: Math.max(0, trim.availableWidth - 14)
            height: trim.availableHeight
            radius: 3
            color: Theme.rail
            Row {
                width: rail.width
                height: rail.height
                Repeater {
                    model: timeline.frames
                    Image {
                        required property url modelData
                        source: modelData
                        width: rail.width / Math.max(1, timeline.frames.length)
                        height: rail.height
                        sourceSize.width: 160
                        sourceSize.height: 90
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                        opacity: status === Image.Ready ? 0.75 : 0
                        Accessible.ignored: true
                    }
                }
            }
            Repeater {
                model: timeline.frames.length === 0 ? 21 : 0
                Rectangle {
                    required property int index
                    x: index * rail.width / 20
                    y: index % 5 === 0 ? 8 : 13
                    width: 1
                    height: index % 5 === 0 ? 20 : 10
                    color: Theme.textDisabled
                    Accessible.ignored: true
                }
            }
            Rectangle {
                width: trim.first.position * rail.width
                height: rail.height
                color: Theme.trimMask
                Accessible.ignored: true
            }
            Rectangle {
                x: trim.second.position * rail.width
                width: rail.width - x
                height: rail.height
                color: Theme.trimMask
                Accessible.ignored: true
            }
            Rectangle {
                x: trim.first.position * rail.width
                width: (trim.second.position - trim.first.position) * rail.width
                height: rail.height
                color: "transparent"
                border.width: 2
                border.color: Theme.accent
                Accessible.ignored: true
            }
        }
        first.handle: Rectangle {
            x: trim.leftPadding + trim.first.visualPosition * (trim.availableWidth - width)
            y: trim.topPadding - 2
            width: 14
            height: trim.availableHeight + 4
            radius: 3
            color: Theme.accent
            border.width: trim.first.handle.activeFocus ? 2 : 0
            border.color: Theme.text
            Text {
                anchors.centerIn: parent
                text: "Ⅱ"
                color: Theme.accentText
                font.pixelSize: 12
                Accessible.ignored: true
            }
            Accessible.name: qsTr("Trim start")
        }
        second.handle: Rectangle {
            x: trim.leftPadding + trim.second.visualPosition * (trim.availableWidth - width)
            y: trim.topPadding - 2
            width: 14
            height: trim.availableHeight + 4
            radius: 3
            color: Theme.accent
            border.width: trim.second.handle.activeFocus ? 2 : 0
            border.color: Theme.text
            Text {
                anchors.centerIn: parent
                text: "Ⅱ"
                color: Theme.accentText
                font.pixelSize: 12
                Accessible.ignored: true
            }
            Accessible.name: qsTr("Trim end")
        }
    }
    Slider {
        id: playhead
        objectName: "previewPosition"
        x: rail.x
        y: rail.y
        width: rail.width
        height: rail.height
        from: 0
        to: Math.max(1, timeline.duration)
        value: timeline.position
        stepSize: 100
        enabled: timeline.enabled && timeline.seekable
        leftPadding: 0
        rightPadding: 0
        topPadding: 0
        bottomPadding: 0
        containmentMask: QtObject {
            function contains(point: point): bool {
                if (point.x < 0 || point.x > playhead.width || point.y < 0 || point.y > playhead.height)
                    return false
                const x = point.x + playhead.x
                const start = trim.first.handle
                const end = trim.second.handle
                return (x < start.x - 4 || x > start.x + start.width + 4)
                    && (x < end.x - 4 || x > end.x + end.width + 4)
            }
        }
        Accessible.name: qsTr("Playback position")
        onMoved: timeline.seekRequested(value)
        onPressedChanged: if (pressed) timeline.editingStarted()
        background: Item {}
        handle: Rectangle {
            x: playhead.visualPosition * (playhead.availableWidth - width)
            y: -6
            width: 2
            height: rail.height + 12
            color: Theme.text
            border.color: playhead.visualFocus ? Theme.accent : Theme.text
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 8
                height: 6
                radius: 1
                color: parent.color
            }
        }
    }
}
