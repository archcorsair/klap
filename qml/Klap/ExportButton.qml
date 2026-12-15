pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// The Export button doubles as the export's progress and result display, at one fixed width:
// idle is the accent button, exporting a dark track that an accent fill crosses, success the
// completed fill with a check and the result, failure and cancellation a dark button with a note.
Button {
    id: button
    // idle | exporting | success | failed | cancelled
    property string phase: "idle"
    property string idleText: qsTr("Export")
    // Tooltip shown on hover; empty shows none.
    property string helpText: ""
    // Eased 0–1 export progress.
    property real progress: 0
    // Result shown beside the check on success, e.g. "Saved · 3.4 MB".
    property string resultText: ""
    readonly property bool exporting: phase === "exporting"
    readonly property bool dark: phase === "exporting" || phase === "failed" || phase === "cancelled"
    readonly property real fillFraction: exporting ? Math.max(0, Math.min(1, progress)) : phase === "success" ? 1 : 0
    readonly property string progressText: qsTr("Exporting %1%").arg(Math.round(fillFraction * 100))
    // What the button currently reads; the visible layers crossfade between these.
    readonly property string shownLabel: {
        switch (phase) {
        case "exporting": return progressText
        case "success": return resultText
        case "failed": return qsTr("Export failed")
        case "cancelled": return qsTr("Cancelled")
        default: return idleText
        }
    }
    // The result text lags the check by a moment, then slides in beside it.
    property bool resultTextShown: false
    readonly property real labelWidth: Math.ceil(Math.max(
        metrics.advanceWidth(qsTr("Export again")), metrics.advanceWidth(qsTr("Exporting 100%")),
        metrics.advanceWidth(qsTr("Export failed")), metrics.advanceWidth(qsTr("Cancelled")),
        metrics.advanceWidth(qsTr("Copied · 99.9 MB")) + check.width + 8)) + 4
    onPhaseChanged: {
        revealResult.stop()
        resultTextShown = false
        if (phase === "success") {
            check.play()
            revealResult.restart()
        }
    }
    Timer {
        id: revealResult
        interval: 260
        onTriggered: button.resultTextShown = true
    }
    FontMetrics {
        id: metrics
        font: button.font
    }
    implicitWidth: labelWidth + leftPadding + rightPadding
    implicitHeight: 32
    ToolTip.visible: hovered && helpText.length > 0
    ToolTip.text: helpText
    ToolTip.delay: 600
    leftPadding: 12
    rightPadding: 12
    topPadding: 0
    bottomPadding: 0
    font.pixelSize: 13
    hoverEnabled: true
    Accessible.name: shownLabel

    background: Rectangle {
        id: track
        radius: 6
        color: button.dark ? Theme.field
            : button.down && button.phase === "idle" ? Theme.accentPressed : Theme.accent
        border.width: button.dark || button.visualFocus ? 1 : 0
        border.color: button.visualFocus ? Theme.accent : Theme.borderStrong
        Behavior on color { ColorAnimation { duration: 180 } }
        Rectangle {
            id: fill
            width: track.width * button.fillFraction
            height: track.height
            radius: track.radius
            color: Theme.accent
            opacity: button.exporting || button.phase === "success" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 180 } }
        }
    }
    contentItem: Item {
        id: content
        component Layer: Text {
            font: button.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            Behavior on opacity { NumberAnimation { duration: 180 } }
            Accessible.ignored: true
        }
        Layer {
            anchors.fill: parent
            text: button.idleText
            color: button.enabled ? Theme.accentText : Theme.textDisabled
            opacity: button.phase === "idle" ? 1 : 0
        }
        // The progress label sits twice: light over the dark track, dark over the accent fill.
        Layer {
            anchors.fill: parent
            text: button.progressText
            font.features: { "tnum": 1 }
            color: Theme.text
            opacity: button.exporting ? 1 : 0
        }
        Item {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            // The fill spans the whole button, content is inset by the button's padding.
            x: -button.leftPadding
            width: track.width * button.fillFraction
            clip: true
            opacity: button.exporting ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 180 } }
            Layer {
                x: button.leftPadding
                width: content.width
                height: parent.height
                text: button.progressText
                font.features: { "tnum": 1 }
                color: Theme.accentText
            }
        }
        Layer {
            anchors.fill: parent
            text: qsTr("Export failed")
            color: Theme.error
            opacity: button.phase === "failed" ? 1 : 0
        }
        Layer {
            anchors.fill: parent
            text: qsTr("Cancelled")
            color: Theme.textMuted
            opacity: button.phase === "cancelled" ? 1 : 0
        }
        Row {
            id: success
            objectName: "exportSuccess"
            readonly property string text: button.resultText
            anchors.centerIn: parent
            spacing: 8
            visible: opacity > 0
            opacity: button.phase === "success" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 180 } }
            SuccessCheck {
                id: check
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.accentText
                markColor: Theme.accent
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: button.resultText
                font: button.font
                color: Theme.accentText
                opacity: button.resultTextShown ? 1 : 0
                transform: Translate {
                    x: button.resultTextShown ? 0 : 6
                    Behavior on x { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                }
                Behavior on opacity { NumberAnimation { duration: 260 } }
                Accessible.ignored: true
            }
        }
    }
}
