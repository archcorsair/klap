pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtMultimedia
import Klap

FocusScope {
    id: preview
    objectName: "previewPanel"
    required property AppController controller
    property string resultMessage: ""
    property bool resultProblem: false
    property bool cancelRequested: false
    property bool clipboardExport: false
    property int previousState: AppController.Idle
    property string previousSource: ""
    property bool initialFramePending: false
    // Playback loops the selection by default; only the user's own pause sticks.
    property bool userPaused: false
    // The player reports position coarsely; the playhead interpolates between reports.
    property real displayPosition: 0
    property real reportedPosition: 0
    property double reportedAt: 0
    function syncDisplayPosition(): void {
        reportedPosition = player.position
        reportedAt = Date.now()
        // Never step backwards while playing unless the player seeked or looped.
        if (!playing || Math.abs(player.position - displayPosition) > 250 || player.position > displayPosition)
            displayPosition = player.position
    }
    readonly property bool hasSource: controller.source.toString().length > 0
    // Pixel size of the recorded clip: the media's reported resolution, or the decoded frame's size.
    readonly property size sourceSize: {
        const resolution = player.metaData.value(MediaMetaData.Resolution)
        if (resolution && resolution.width > 0 && resolution.height > 0)
            return Qt.size(resolution.width, resolution.height)
        const frame = output.sourceRect
        return Qt.size(frame.width, frame.height)
    }
    readonly property string clipInfo: sourceSize.width > 0 && sourceSize.height > 0 && player.duration > 0
        ? qsTr("%1 × %2 · %3 s").arg(Math.round(sourceSize.width)).arg(Math.round(sourceSize.height))
            .arg((player.duration / 1000).toFixed(1))
        : qsTr("Recording")
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    readonly property bool exporting: controller.state === AppController.Exporting
    // Eases between ffmpeg's progress reports; snaps back to 0 between exports.
    property real shownExportProgress: 0
    Behavior on shownExportProgress {
        enabled: preview.exporting
        NumberAnimation { duration: 300; easing.type: Easing.OutCubic }
    }
    // The bar stays up for a minimum time so instant exports still read as progress:
    // a successful export eases to 100%, holds briefly, then gives way to the result.
    readonly property int minimumExportDisplayMs: 800
    // After a successful export the button shows a check and the result for a moment;
    // for a file, a Show in folder link stays up a little longer.
    property bool successShown: false
    property string successText: ""
    property bool folderLinkShown: false
    // How the last export ended when it did not succeed: "failed" or "cancelled".
    property string exportOutcome: ""
    // What the Export button shows: idle, exporting, success, failed or cancelled.
    readonly property string exportPhase: exportBarVisible ? "exporting" : successShown ? "success"
        : exportOutcome.length > 0 ? exportOutcome : "idle"
    function showSuccess(): void {
        successShown = true
        folderLinkShown = !clipboardExport
        successTimeout.restart()
        folderTimeout.restart()
    }
    function hideSuccess(): void {
        successTimeout.stop()
        folderTimeout.stop()
        successShown = false
        folderLinkShown = false
    }
    Timer {
        id: successTimeout
        interval: 2500
        onTriggered: preview.successShown = false
    }
    Timer {
        id: folderTimeout
        interval: 5000
        onTriggered: preview.folderLinkShown = false
    }
    Timer {
        id: outcomeTimeout
        onTriggered: preview.exportOutcome = ""
    }
    property bool exportBarVisible: false
    property double exportStartedAt: 0
    onExportingChanged: {
        if (!exporting)
            return
        finishExportBar.stop()
        hideSuccess()
        exportOutcome = ""
        outcomeTimeout.stop()
        shownExportProgress = 0
        exportStartedAt = Date.now()
        exportBarVisible = true
    }
    SequentialAnimation {
        id: finishExportBar
        property int remaining: 300
        NumberAnimation {
            target: preview
            property: "shownExportProgress"
            to: 1
            duration: finishExportBar.remaining
            easing.type: Easing.OutCubic
        }
        PauseAnimation { duration: 150 }
        ScriptAction {
            script: {
                preview.exportBarVisible = false
                preview.showSuccess()
            }
        }
    }
    // Matches the frameless editor window's rounded corners; square when maximized.
    readonly property real cornerRadius: Window.window !== null && Window.window.visibility === Window.Windowed ? 12 : 0
    readonly property bool canExport: hasSource && player.duration > 0
        && controller.trimStart >= 0 && controller.trimEnd > controller.trimStart
        && controller.trimEnd <= player.duration && !controller.busy
    signal newRecordingRequested()
    // A Klap dialog is open over the editor, so the keyboard shortcuts stand down.
    property bool dialogOpen: false
    // Shortcuts that would fight another control for the keys: the ••• menu, the export
    // options popover (arrows and text editing), a save dialog or a trim drag.
    readonly property bool shortcutsActive: !dialogOpen && !header.menuOpen && !exports.chooseFile
    readonly property bool navigationActive: shortcutsActive && !exports.popupOpen && !trim.editing
    readonly property real minimumTrimMs: 100
    signal shortcutsRequested()
    signal diagnosticsRequested()
    signal closeRequested()
    implicitWidth: 800
    implicitHeight: 500
    focus: true
    onVisibleChanged: if (!visible) player.pause()
    Component.onCompleted: {
        previousState = controller.state
        previousSource = controller.source.toString()
    }

    function syncTrim(): void {
        if (player.duration > 0 && preview.controller.trimEnd >= 0)
            trim.setValues(preview.controller.trimStart / player.duration, preview.controller.trimEnd / player.duration)
        else
            trim.setValues(0, 1)
    }
    function prepareInitialPlayback(): void {
        if (!initialFramePending || player.mediaStatus !== MediaPlayer.LoadedMedia || player.duration <= 0)
            return
        initialFramePending = false
        player.position = controller.trimStart
        player.pause()
        resumeLoop()
    }
    // Restarts the selection loop after loading, editing, exporting or reopening,
    // unless the user paused playback.
    function resumeLoop(): void {
        const window = preview.Window.window
        if (userPaused || playing || !canExport || trim.editing || !preview.visible
                || window === null || !window.visible)
            return
        if (player.position < controller.trimStart || player.position >= controller.trimEnd)
            player.position = controller.trimStart
        player.play()
    }
    function togglePlayback(): void {
        if (playing) {
            userPaused = true
            player.pause()
        } else if (canExport) {
            userPaused = false
            if (player.position < controller.trimStart || player.position >= controller.trimEnd)
                player.position = controller.trimStart
            player.play()
        }
    }
    // Duration of one source frame; 30 FPS when the file does not say.
    function frameDuration(): real {
        const rate = player.metaData.value(MediaMetaData.VideoFrameRate)
        return rate > 0 ? 1000 / rate : 1000 / 30
    }
    // Moves the playhead anywhere in the clip, not just the selection, and holds it there.
    function seekTo(milliseconds: real): void {
        if (!hasSource || player.duration <= 0 || controller.busy)
            return
        userPaused = true
        player.pause()
        const target = Math.max(0, Math.min(player.duration, milliseconds))
        player.position = target
        displayPosition = target
    }
    function seekBy(milliseconds: real): void {
        seekTo(displayPosition + milliseconds)
    }
    // Sets the selection's start or end to the playhead, keeping a minimum length.
    function markTrim(atStart: bool): void {
        if (!canExport)
            return
        const here = Math.round(displayPosition)
        const start = atStart ? here : controller.trimStart
        const end = atStart ? controller.trimEnd : here
        if (end - start <= minimumTrimMs)
            return
        controller.setTrim(start, end)
    }
    function requestShortcuts(): void {
        exports.closeOptions()
        shortcutsRequested()
    }
    function exportToFile(destination: url): void {
        if (!canExport || destination.toString().length === 0)
            return
        player.pause()
        clearResult()
        clipboardExport = false
        controller.exportClip(destination, controller.trimStart, controller.trimEnd, controller.exportFps, false)
    }
    function clearResult(): void {
        resultMessage = ""
        resultProblem = false
        hideSuccess()
        exportOutcome = ""
        outcomeTimeout.stop()
        cancelRequested = false
        resultTimeout.stop()
    }
    // Decimal megabytes (1 MB = 1,000,000 bytes); files under a megabyte show as kilobytes.
    function formattedBytes(bytes: real): string {
        const kilobytes = Math.round(bytes / 1000)
        return bytes < 1000000 && kilobytes < 1000 ? qsTr("%1 KB").arg(Math.max(1, kilobytes))
            : qsTr("%1 MB").arg((bytes / 1000000).toFixed(1))
    }
    function formattedTime(milliseconds: real): string {
        const tenths = Math.floor(Math.max(0, milliseconds) / 100)
        return Math.floor(tenths / 600).toString().padStart(2, "0") + ":"
            + Math.floor(tenths / 10 % 60).toString().padStart(2, "0") + "." + tenths % 10
    }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Space) {
            preview.togglePlayback()
            event.accepted = true
        }
    }
    Shortcut {
        sequence: "Left"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekBy(-preview.frameDuration())
    }
    Shortcut {
        sequence: "Right"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekBy(preview.frameDuration())
    }
    Shortcut {
        sequence: "Shift+Left"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekBy(-1000)
    }
    Shortcut {
        sequence: "Shift+Right"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekBy(1000)
    }
    Shortcut {
        sequence: "Home"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekTo(preview.controller.trimStart)
    }
    Shortcut {
        sequence: "End"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.seekTo(preview.controller.trimEnd)
    }
    Shortcut {
        sequence: "I"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.markTrim(true)
    }
    Shortcut {
        sequence: "O"
        context: Qt.WindowShortcut
        enabled: preview.navigationActive
        onActivated: preview.markTrim(false)
    }
    Shortcut {
        sequence: "Ctrl+C"
        context: Qt.WindowShortcut
        enabled: preview.shortcutsActive
        onActivated: exports.exportTo(false)
    }
    Shortcut {
        sequence: "Ctrl+S"
        context: Qt.WindowShortcut
        enabled: preview.shortcutsActive
        onActivated: exports.exportTo(true)
    }
    Shortcut {
        sequences: ["Ctrl+/", "?", "Shift+?"]
        context: Qt.WindowShortcut
        enabled: preview.shortcutsActive
        onActivated: preview.requestShortcuts()
    }
    Timer {
        id: resultTimeout
        interval: 6000
        onTriggered: preview.resultMessage = ""
    }
    MediaPlayer {
        id: player
        objectName: "previewPlayer"
        source: preview.controller.source
        videoOutput: output
        onDurationChanged: {
            preview.controller.setDuration(player.duration)
            preview.syncTrim()
            preview.prepareInitialPlayback()
        }
        onSourceChanged: {
            preview.initialFramePending = player.source.toString().length > 0
            preview.userPaused = false
            preview.clearResult()
        }
        onMediaStatusChanged: {
            // A selection ending at the clip's end reaches end-of-media, which stops
            // the player before the trim-end check can wrap; restart the loop here.
            if (player.mediaStatus === MediaPlayer.EndOfMedia && !preview.userPaused && preview.canExport) {
                player.position = preview.controller.trimStart
                player.play()
                return
            }
            preview.prepareInitialPlayback()
        }
        onPlaybackStateChanged: preview.syncDisplayPosition()
        onPositionChanged: {
            preview.syncDisplayPosition()
            if (preview.playing && player.position >= preview.controller.trimEnd)
                player.position = preview.controller.trimStart
        }
    }
    FrameAnimation {
        running: preview.playing
        onTriggered: {
            const ahead = preview.reportedPosition + (Date.now() - preview.reportedAt) * player.playbackRate
            preview.displayPosition = Math.min(preview.controller.trimEnd,
                Math.max(preview.displayPosition, ahead))
        }
    }
    PreviewFrames {
        id: thumbnails
        source: preview.controller.source
        durationMs: player.duration
        active: preview.hasSource && !preview.controller.busy
            && preview.visible && preview.Window.window !== null && preview.Window.window.visible
    }
    Connections {
        target: preview.Window.window
        function onVisibleChanged(): void {
            const window = preview.Window.window
            if (window !== null && !window.visible)
                player.pause()
            else
                Qt.callLater(preview.resumeLoop)
        }
    }
    Connections {
        target: preview.controller
        function onStateChanged(): void {
            if (preview.controller.busy)
                player.pause()
            const state = preview.controller.state
            const previousCapture = [AppController.Selecting, AppController.Recording,
                                     AppController.Finalizing].includes(preview.previousState)
            if (previousCapture && state === AppController.Ready
                    && preview.controller.source.toString() === preview.previousSource) {
                preview.resultMessage = preview.controller.status
                resultTimeout.restart()
            }
            preview.previousState = state
        }
        function onSourceChanged(): void {
            preview.previousSource = preview.controller.source.toString()
        }
        function onSelectionChanged(): void {
            preview.syncTrim()
            preview.clearResult()
        }
        function onExportProgressChanged(): void {
            if (preview.exporting)
                preview.shownExportProgress = preview.controller.exportProgress
        }
        function onExportFinished(success: bool, path: string): void {
            Qt.callLater(preview.resumeLoop)
            if (success) {
                preview.resultProblem = false
                preview.resultMessage = ""
                const verb = preview.clipboardExport ? qsTr("Copied") : qsTr("Saved")
                const bytes = preview.controller.lastExportBytes
                preview.successText = bytes > 0 ? qsTr("%1 · %2").arg(verb).arg(preview.formattedBytes(bytes)) : verb
                if (preview.exportBarVisible) {
                    finishExportBar.remaining = Math.max(300,
                        preview.minimumExportDisplayMs - (Date.now() - preview.exportStartedAt))
                    finishExportBar.restart()
                } else {
                    preview.showSuccess()
                }
                return
            }
            // The button names the outcome briefly; a failure keeps its Details link.
            preview.resultProblem = !preview.cancelRequested
            preview.exportOutcome = preview.cancelRequested ? "cancelled" : "failed"
            outcomeTimeout.interval = preview.cancelRequested ? 1500 : 2500
            outcomeTimeout.restart()
            preview.exportBarVisible = false
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: preview.cornerRadius
        color: Theme.canvas
        Accessible.ignored: true
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        EditorHeader {
            id: header
            cornerRadius: preview.cornerRadius
            subtitle: preview.clipInfo
            Layout.fillWidth: true
            busy: preview.controller.busy
            onNewRecordingRequested: preview.newRecordingRequested()
            onShortcutsRequested: preview.requestShortcuts()
            onDiagnosticsRequested: preview.diagnosticsRequested()
            onCloseRequested: preview.closeRequested()
        }
        VideoOutput {
            id: output
            objectName: "previewVideoOutput"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.minimumWidth: 0
            visible: preview.hasSource
            fillMode: VideoOutput.PreserveAspectFit
            TapHandler {
                onTapped: {
                    preview.forceActiveFocus()
                    preview.togglePlayback()
                }
            }
            // Preview problems and the post-recording hint overlay the video; they never move it.
            Rectangle {
                id: notice
                readonly property string message: player.error !== MediaPlayer.NoError
                    ? qsTr("Preview unavailable. %1").arg(player.errorString) : preview.resultMessage
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 10
                width: Math.min(parent.width - 32, noticeLabel.implicitWidth + 20)
                height: noticeLabel.implicitHeight + 10
                radius: 6
                color: Theme.scrim
                visible: message.length > 0
                Label {
                    id: noticeLabel
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    text: notice.message
                    color: player.error !== MediaPlayer.NoError ? Theme.error : Theme.text
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    Accessible.role: Accessible.StaticText
                }
            }
        }
        Rectangle {
            id: transport
            Layout.fillWidth: true
            Layout.preferredHeight: transportLayout.implicitHeight + 24
            color: Theme.surface
            bottomLeftRadius: preview.cornerRadius
            bottomRightRadius: preview.cornerRadius
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.border
                Accessible.ignored: true
            }
            ColumnLayout {
                id: transportLayout
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 12
                spacing: 7
                Item {
                    id: playRow
                    Layout.fillWidth: true
                    implicitHeight: playButton.implicitHeight
                    Label {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: preview.formattedTime(preview.displayPosition)
                        color: Theme.text
                        font.family: "monospace"
                        font.pixelSize: 12
                    }
                    EditorButton {
                        id: playButton
                        objectName: "playSelection"
                        anchors.centerIn: parent
                        implicitWidth: 40
                        implicitHeight: 40
                        enabled: preview.canExport
                        helpText: qsTr("Play or pause selection (Space)")
                        Accessible.name: preview.playing ? qsTr("Pause") : qsTr("Play")
                        background: Rectangle {
                            radius: width / 2
                            color: playButton.down ? Theme.pressed : playButton.hovered ? Theme.hover : "transparent"
                            border.width: playButton.visualFocus ? 2 : 0
                            border.color: Theme.accent
                        }
                        contentItem: PlaybackIcon {
                            playing: preview.playing
                            color: playButton.enabled ? Theme.text : Theme.textDisabled
                        }
                        onClicked: {
                            preview.forceActiveFocus()
                            preview.togglePlayback()
                        }
                    }
                    ExportControls {
                        id: exports
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        // The right half of the row, clear of the centred play icon.
                        width: Math.max(0, playRow.width / 2 - playButton.width / 2 - 12)
                        sourceSize: preview.sourceSize
                        controller: preview.controller
                        canExport: preview.canExport
                        phase: preview.exportPhase
                        progress: preview.shownExportProgress
                        resultText: preview.successText
                        folderLinkShown: preview.folderLinkShown
                        detailsShown: preview.resultProblem || player.error !== MediaPlayer.NoError
                        onChooseFileChanged: if (chooseFile) player.pause(); else Qt.callLater(preview.resumeLoop)
                        onExportToFileRequested: function(destination) { preview.exportToFile(destination) }
                        onExportToClipboardRequested: {
                            player.pause()
                            preview.clearResult()
                            preview.clipboardExport = true
                            preview.controller.exportClip("", preview.controller.trimStart, preview.controller.trimEnd,
                                preview.controller.exportFps, true)
                        }
                        onCancelRequested: {
                            preview.cancelRequested = true
                            preview.controller.cancelExport()
                        }
                        onDetailsRequested: preview.diagnosticsRequested()
                        onFolderRequested: Qt.openUrlExternally(preview.controller.exportFolder)
                    }
                }
                TrimTimeline {
                    id: trim
                    objectName: "trimRange"
                    Layout.fillWidth: true
                    duration: player.duration
                    position: preview.displayPosition
                    seekable: player.seekable
                    frames: thumbnails.frames
                    enabled: preview.canExport
                    // Trim and seek gestures pause; the loop resumes when they end.
                    onEditingChanged: if (!editing) Qt.callLater(preview.resumeLoop)
                    onEditingStarted: {
                        player.pause()
                    }
                    onTrimEdited: function(start, end, endHandle) {
                        player.pause()
                        preview.controller.setTrim(start * player.duration, end * player.duration)
                        preview.syncTrim()
                        player.position = endHandle ? preview.controller.trimEnd : preview.controller.trimStart
                    }
                    onSeekRequested: function(milliseconds) {
                        player.pause()
                        player.position = Math.max(preview.controller.trimStart, Math.min(preview.controller.trimEnd, milliseconds))
                    }
                }
                Item {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(startLabel.implicitHeight, resetButton.implicitHeight)
                    Label {
                        id: startLabel
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: preview.formattedTime(preview.controller.trimStart)
                        color: Theme.textMuted
                        font.pixelSize: 11
                    }
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("%1 s selected ·").arg((Math.max(0, preview.controller.trimEnd - preview.controller.trimStart) / 1000).toFixed(1))
                            color: Theme.textMuted
                            font.pixelSize: 11
                            font.features: { "tnum": 1 }
                        }
                        EditorButton {
                            id: resetButton
                            objectName: "resetTrim"
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Reset")
                            font.pixelSize: 11
                            implicitHeight: 24
                            leftPadding: 8
                            rightPadding: 8
                            topPadding: 2
                            bottomPadding: 2
                            enabled: preview.canExport
                            onClicked: {
                                player.pause()
                                preview.controller.setTrim(0, player.duration)
                                player.position = 0
                                preview.resumeLoop()
                            }
                        }
                    }
                    Label {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: preview.formattedTime(preview.controller.trimEnd)
                        color: Theme.textMuted
                        font.pixelSize: 11
                    }
                }
            }
        }
    }
}
