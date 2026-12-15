pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    objectName: "editorWindow"
    property url initialSource
    property bool trayAvailable: false
    property alias controller: panel.controller
    signal quitRequested()
    visible: false
    width: 960
    height: 640
    minimumWidth: 720
    minimumHeight: 480
    title: qsTr("Klap")
    // Frameless like the capture window: the header moves it, edge grips resize it.
    flags: Qt.Window | Qt.FramelessWindowHint
    readonly property bool windowed: visibility === Window.Windowed
    readonly property real cornerRadius: windowed ? 12 : 0
    color: "transparent"
    palette.window: Theme.surface
    palette.windowText: Theme.text
    palette.text: Theme.text
    palette.base: Theme.field
    palette.button: Theme.field
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    function showCapture(): void { panel.showCapture() }
    function requestNewRecording(): void { panel.requestNewRecording() }
    function stopRecording(): void { panel.stopRecording() }
    function requestQuit(): void { panel.requestQuit() }
    RecorderPanel {
        id: panel
        anchors.fill: parent
        editorWindow: window
        initialSource: window.initialSource
        trayAvailable: window.trayAvailable
        onQuitRequested: window.quitRequested()
    }
    // Drawn above the content so the edge stays crisp over the rounded corners.
    Rectangle {
        anchors.fill: parent
        radius: window.cornerRadius
        color: "transparent"
        border.width: window.windowed ? 1 : 0
        border.color: window.active ? Theme.borderActive : Theme.border
        Accessible.ignored: true
    }
    Repeater {
        model: window.windowed ? [
            { edges: Qt.LeftEdge, cursor: Qt.SizeHorCursor },
            { edges: Qt.RightEdge, cursor: Qt.SizeHorCursor },
            { edges: Qt.TopEdge, cursor: Qt.SizeVerCursor },
            { edges: Qt.BottomEdge, cursor: Qt.SizeVerCursor },
            { edges: Qt.TopEdge | Qt.LeftEdge, cursor: Qt.SizeFDiagCursor },
            { edges: Qt.BottomEdge | Qt.RightEdge, cursor: Qt.SizeFDiagCursor },
            { edges: Qt.TopEdge | Qt.RightEdge, cursor: Qt.SizeBDiagCursor },
            { edges: Qt.BottomEdge | Qt.LeftEdge, cursor: Qt.SizeBDiagCursor }
        ] : []
        MouseArea {
            id: grip
            required property var modelData
            readonly property int thickness: 6
            readonly property int corner: 14
            readonly property bool atLeft: (grip.modelData.edges & Qt.LeftEdge) !== 0
            readonly property bool atRight: (grip.modelData.edges & Qt.RightEdge) !== 0
            readonly property bool atTop: (grip.modelData.edges & Qt.TopEdge) !== 0
            readonly property bool atBottom: (grip.modelData.edges & Qt.BottomEdge) !== 0
            readonly property bool isCorner: (atLeft || atRight) && (atTop || atBottom)
            x: atRight ? window.width - width : 0
            y: atBottom ? window.height - height : 0
            width: isCorner ? corner : (atLeft || atRight) ? thickness : window.width
            height: isCorner ? corner : (atTop || atBottom) ? thickness : window.height
            z: isCorner ? 2 : 1
            cursorShape: grip.modelData.cursor
            acceptedButtons: Qt.LeftButton
            onPressed: window.startSystemResize(grip.modelData.edges)
        }
    }
    onClosing: function(event) {
        event.accepted = false
        panel.closeEditor()
    }
}
