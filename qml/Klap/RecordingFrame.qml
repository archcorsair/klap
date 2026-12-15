pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Klap

// Keeps the recorded area visible during capture. Everything is drawn outside
// the region, so none of it is recorded. The ring surfaces are click-through;
// the badge is a separate small surface so its Stop button can take clicks.
Item {
    id: frame
    required property rect region
    required property bool recording
    required property real elapsedMs
    required property RegionSelection selectionModel
    signal stopRequested()
    // Logical pixels between the recorded area and the ring; absorbs scale rounding.
    readonly property int gap: 3
    readonly property int thickness: 3
    readonly property int outset: gap + thickness
    readonly property bool active: region.width > 0 && region.height > 0
    readonly property string elapsedText: Math.floor(elapsedMs / 60000).toString().padStart(2, "0")
        + ":" + Math.floor(elapsedMs / 1000 % 60).toString().padStart(2, "0")
    readonly property size badgeSize: Qt.size(96, 30)
    // Badge sits outside the region, right-aligned with it: above, else below.
    // Null when neither fits on a screen, as for a full-screen recording.
    readonly property var badgePlacement: {
        if (!active)
            return null
        const right = region.x + region.width + outset
        const candidates = [region.y - outset - 6 - badgeSize.height,
                            region.y + region.height + outset + 6]
        for (const top of candidates) {
            for (const screen of Application.screens) {
                const left = Math.max(screen.virtualX,
                    Math.min(screen.virtualX + screen.width - badgeSize.width, right - badgeSize.width))
                const centerX = right - badgeSize.width / 2
                if (centerX >= screen.virtualX && centerX < screen.virtualX + screen.width
                        && top >= screen.virtualY && top + badgeSize.height <= screen.virtualY + screen.height)
                    return { screen: screen, x: left - screen.virtualX, y: top - screen.virtualY }
            }
        }
        return null
    }

    Instantiator {
        active: frame.active
        model: Application.screens
        delegate: Window {
            id: overlay
            required property var modelData
            property bool ready: false
            readonly property real regionX: frame.region.x - overlay.Screen.virtualX
            readonly property real regionY: frame.region.y - overlay.Screen.virtualY
            screen: modelData
            x: Screen.virtualX
            y: Screen.virtualY
            width: Screen.width
            height: Screen.height
            objectName: "recordingFrameWindow"
            flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowTransparentForInput
            color: "transparent"
            title: qsTr("Klap — recording area")
            visible: ready && frame.active
            Component.onCompleted: {
                frame.selectionModel.prepareIndicatorWindow(overlay)
                ready = true
            }
            // Dark outline keeps the ring legible on light content.
            Rectangle {
                x: overlay.regionX - frame.outset - 1
                y: overlay.regionY - frame.outset - 1
                width: frame.region.width + 2 * (frame.outset + 1)
                height: frame.region.height + 2 * (frame.outset + 1)
                color: "transparent"
                border.width: frame.thickness + 2
                border.color: Theme.scrim
                radius: 4
            }
            Rectangle {
                x: overlay.regionX - frame.outset
                y: overlay.regionY - frame.outset
                width: frame.region.width + 2 * frame.outset
                height: frame.region.height + 2 * frame.outset
                color: "transparent"
                border.width: frame.thickness
                border.color: frame.recording ? Theme.recording : Theme.accent
                radius: 3
            }
        }
    }
    Loader {
        active: frame.recording && frame.badgePlacement !== null
        sourceComponent: Window {
            id: badge
            readonly property var placement: frame.badgePlacement
            property bool ready: false
            // Transparent padding keeps the pill's border off the surface edge, where
            // fractional scaling would round its last pixel row away.
            readonly property int pad: 2
            readonly property point origin: Qt.point(Math.max(0, placement.x - pad), Math.max(0, placement.y - pad))
            screen: placement.screen
            x: placement.screen.virtualX + origin.x
            y: placement.screen.virtualY + origin.y
            width: frame.badgeSize.width + 2 * pad
            height: frame.badgeSize.height + 2 * pad
            objectName: "recordingBadgeWindow"
            // A Loader would make the hidden editor its transient parent, and Qt
            // defers showing a window until its transient parent is visible.
            transientParent: null
            flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
            color: "transparent"
            title: qsTr("Klap — recording")
            visible: ready
            Component.onCompleted: {
                frame.selectionModel.prepareBadgeWindow(badge, origin)
                ready = true
            }
            // A followed window moves the badge's anchor margins with it.
            onPlacementChanged: if (ready)
                frame.selectionModel.moveBadgeWindow(badge, origin)
            // The whole badge stops the recording; hovering turns the dot into a stop square.
            AbstractButton {
                id: stopBadge
                objectName: "badgeStopRecording"
                x: badge.placement.x - badge.origin.x
                y: badge.placement.y - badge.origin.y
                width: frame.badgeSize.width
                height: frame.badgeSize.height
                hoverEnabled: true
                Accessible.name: qsTr("Stop recording, %1 elapsed").arg(frame.elapsedText)
                onClicked: frame.stopRequested()
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle {
                    radius: height / 2
                    color: stopBadge.down ? Theme.pressed : stopBadge.hovered ? Theme.hover : Theme.surfaceTranslucent
                    border.color: stopBadge.hovered ? Theme.recording : Theme.borderStrong
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 10
                            height: 10
                            radius: stopBadge.hovered ? 2 : 5
                            color: Theme.recording
                            Behavior on radius { NumberAnimation { duration: 120 } }
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: frame.elapsedText
                            color: Theme.text
                            font.family: "monospace"
                            font.pixelSize: 12
                        }
                    }
                }
            }
        }
    }
}
