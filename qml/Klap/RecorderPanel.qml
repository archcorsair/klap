pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Klap

Item {
    id: panel
    required property ApplicationWindow editorWindow
    required property url initialSource
    property bool trayAvailable: false
    property alias controller: appController
    property string pendingAction: ""
    property bool diagnosticsOpen: false
    property bool shortcutsOpen: false
    readonly property Item dialogHost: editorWindow.visible ? editorWindow.contentItem : capture.contentItem
    // Corner radius of the window hosting dialogs, so its modal dim keeps the rounded corners.
    readonly property real dialogHostRadius: editorWindow.visible
        ? (editorWindow.visibility === Window.Windowed ? 12 : 0) : 14
    signal quitRequested()
    function showEditor(): void {
        if (controller.source.toString().length === 0)
            return
        capture.hide()
        editorWindow.show()
        editorWindow.raise()
        editorWindow.requestActivate()
    }
    function showCapture(): void {
        if (controller.state === AppController.Exporting) {
            showEditor()
            return
        }
        capture.show()
        capture.raise()
        capture.requestActivate()
    }
    function startRecording(): void {
        diagnosticsOpen = false
        shortcutsOpen = false
        editorWindow.hide()
        capture.hide()
        captureDelay.start()
    }
    function requestNewRecording(): void {
        if (controller.busy || captureDelay.running)
            return
        if (controller.unsaved) {
            if (!editorWindow.visible && !capture.visible)
                showCapture()
            pendingAction = "record"
        } else {
            startRecording()
        }
    }
    function stopRecording(): void { controller.stopCapture() }
    // Closing the editor keeps the clip for this session; New recording or Quit discards it.
    function closeEditor(): void {
        if (controller.busy) {
            showCapture()
            return
        }
        editorWindow.hide()
        if (!trayAvailable)
            showCapture()
    }
    function requestQuit(): void {
        if (controller.busy || captureDelay.running) {
            showCapture()
            return
        }
        if (controller.unsaved) {
            if (!editorWindow.visible && !capture.visible)
                showCapture()
            pendingAction = "quit"
        } else {
            quitRequested()
        }
    }
    function confirmAction(): void {
        const action = pendingAction
        pendingAction = ""
        if (action === "record")
            startRecording()
        else if (action === "quit")
            quitRequested()
    }
    AppController { id: appController }
    RegionSelector { selectionModel: appController.regionSelection }
    RecordingFrame {
        region: appController.captureRegion
        recording: appController.state === AppController.Recording
        elapsedMs: appController.elapsedMs
        selectionModel: appController.regionSelection
        onStopRequested: panel.stopRecording()
    }
    Timer {
        id: captureDelay
        interval: 150
        onTriggered: appController.startCapture()
    }
    Connections {
        target: appController
        function onStateChanged(): void { panel.arrangeWindows() }
        function onSourceChanged(): void { panel.arrangeWindows() }
    }
    function arrangeWindows(): void {
        const state = controller.state
        if (state === AppController.Selecting || state === AppController.Recording) {
            editorWindow.hide()
            if (trayAvailable || state === AppController.Selecting)
                capture.hide()
            else
                showCapture()
        } else if (state === AppController.Finalizing) {
            showCapture()
        } else if (state === AppController.Ready) {
            showEditor()
        } else if (state === AppController.Idle) {
            editorWindow.hide()
            showCapture()
        }
    }
    PreviewPanel {
        anchors.fill: parent
        controller: panel.controller
        dialogOpen: panel.pendingAction.length > 0 || panel.diagnosticsOpen || panel.shortcutsOpen
        onNewRecordingRequested: panel.requestNewRecording()
        onShortcutsRequested: panel.shortcutsOpen = true
        onDiagnosticsRequested: panel.diagnosticsOpen = true
        onCloseRequested: panel.closeEditor()
    }
    CaptureWindow {
        id: capture
        controller: panel.controller
        trayAvailable: panel.trayAvailable
        onRecordRequested: panel.requestNewRecording()
        onStopRequested: panel.stopRecording()
        onEditorRequested: panel.showEditor()
        onDiagnosticsRequested: panel.diagnosticsOpen = true
        onQuitRequested: panel.requestQuit()
    }
    Loader {
        active: panel.pendingAction.length > 0
        sourceComponent: ConfirmDiscardDialog {
            parent: panel.dialogHost
            hostRadius: panel.dialogHostRadius
            objectName: panel.pendingAction === "quit" ? "quitPrompt" : "recordAgainPrompt"
            title: panel.pendingAction === "quit" ? qsTr("Quit without exporting?")
                : qsTr("Record again without exporting?")
            message: panel.pendingAction === "quit"
                ? qsTr("This recording has not been exported. Quitting discards it.")
                : qsTr("This recording has not been exported. It is discarded once the new recording finishes; cancelling the selection keeps it.")
            confirmText: panel.pendingAction === "quit" ? qsTr("Discard and quit") : qsTr("New recording")
            onRejected: panel.pendingAction = ""
            onAccepted: panel.confirmAction()
        }
    }
    Loader {
        active: panel.diagnosticsOpen
        sourceComponent: DiagnosticsDialog {
            parent: panel.dialogHost
            hostRadius: panel.dialogHostRadius
            controller: panel.controller
            onClosed: panel.diagnosticsOpen = false
        }
    }
    Loader {
        active: panel.shortcutsOpen
        sourceComponent: ShortcutsDialog {
            parent: panel.dialogHost
            hostRadius: panel.dialogHostRadius
            onClosed: panel.shortcutsOpen = false
        }
    }
    Component.onCompleted: {
        if (initialSource.toString().length > 0)
            controller.load(initialSource)
        else
            showCapture()
    }
}
