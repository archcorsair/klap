pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import Klap

Item {
    id: selector
    required property RegionSelection selectionModel

    Instantiator {
        active: selector.selectionModel.active
        model: Application.screens
        delegate: Window {
            id: overlay
            required property var modelData
            property bool ready: false
            screen: modelData
            x: Screen.virtualX
            y: Screen.virtualY
            width: Screen.width
            height: Screen.height
            objectName: "regionSelectorWindow"
            flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
            color: "transparent"
            title: qsTr("Klap — select recording area")
            visible: ready && selector.selectionModel.active
            Component.onCompleted: {
                selector.selectionModel.prepareWindow(overlay)
                ready = true
            }
            onClosing: function(event) {
                event.accepted = false
                selector.selectionModel.cancel()
            }
            Shortcut {
                sequence: "Escape"
                context: Qt.WindowShortcut
                enabled: selector.selectionModel.active
                onActivated: selector.selectionModel.cancel()
            }
            Shortcut {
                sequences: ["Return", "Enter"]
                context: Qt.WindowShortcut
                enabled: selector.selectionModel.active && selector.selectionModel.valid
                    && !selector.selectionModel.dragging
                onActivated: selector.selectionModel.confirm()
            }
            Item {
                id: desktop
                anchors.fill: parent
                clip: true
                readonly property rect selection: selector.selectionModel.selection
                readonly property real regionX: selection.x - overlay.Screen.virtualX
                readonly property real regionY: selection.y - overlay.Screen.virtualY
                readonly property real leftEdge: Math.max(0, Math.min(width, regionX))
                readonly property real topEdge: Math.max(0, Math.min(height, regionY))
                readonly property real rightEdge: Math.max(0, Math.min(width, regionX + selection.width))
                readonly property real bottomEdge: Math.max(0, Math.min(height, regionY + selection.height))
                readonly property bool intersectsSelection: selection.width > 0 && selection.height > 0
                    && rightEdge > leftEdge && bottomEdge > topEdge
                // A drawn region or picked window carries the toolbar; Screen mode keeps it at the top.
                readonly property bool anchored: selector.selectionModel.mode !== RegionSelection.Screen
                    && selector.selectionModel.valid
                // Only the screen holding the region's bottom centre shows the anchored toolbar.
                readonly property bool ownsRegion: {
                    const centerX = regionX + selection.width / 2
                    const bottomY = regionY + selection.height - 1
                    return centerX >= 0 && centerX < width && bottomY >= 0 && bottomY < height
                }

                Rectangle {
                    width: desktop.width
                    height: desktop.intersectsSelection ? desktop.topEdge : desktop.height
                    color: Theme.scrim
                    Accessible.ignored: true
                }
                Rectangle {
                    visible: desktop.intersectsSelection
                    y: desktop.bottomEdge
                    width: desktop.width
                    height: desktop.height - y
                    color: Theme.scrim
                    Accessible.ignored: true
                }
                Rectangle {
                    visible: desktop.intersectsSelection
                    y: desktop.topEdge
                    width: desktop.leftEdge
                    height: desktop.bottomEdge - y
                    color: Theme.scrim
                    Accessible.ignored: true
                }
                Rectangle {
                    visible: desktop.intersectsSelection
                    x: desktop.rightEdge
                    y: desktop.topEdge
                    width: desktop.width - x
                    height: desktop.bottomEdge - y
                    color: Theme.scrim
                    Accessible.ignored: true
                }
                Rectangle {
                    visible: desktop.intersectsSelection
                    x: desktop.regionX
                    y: desktop.regionY
                    width: desktop.selection.width
                    height: desktop.selection.height
                    color: "transparent"
                    border.color: Theme.accent
                    border.width: 2
                    Accessible.ignored: true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    hoverEnabled: true
                    cursorShape: selector.selectionModel.mode === RegionSelection.Region
                        ? Qt.CrossCursor : Qt.PointingHandCursor
                    preventStealing: true
                    onPressed: function(mouse) {
                        selector.selectionModel.press(overlay.Screen.virtualX + mouse.x,
                            overlay.Screen.virtualY + mouse.y)
                    }
                    onPositionChanged: function(mouse) {
                        // Window and Screen modes preview what a click would pick.
                        if (selector.selectionModel.mode !== RegionSelection.Region) {
                            if (!pressed)
                                selector.selectionModel.hover(overlay.Screen.virtualX + mouse.x,
                                    overlay.Screen.virtualY + mouse.y)
                        } else if (selector.selectionModel.dragging)
                            selector.selectionModel.move(overlay.Screen.virtualX + mouse.x,
                                overlay.Screen.virtualY + mouse.y)
                    }
                    onReleased: function(mouse) {
                        selector.selectionModel.move(overlay.Screen.virtualX + mouse.x,
                            overlay.Screen.virtualY + mouse.y)
                        selector.selectionModel.release()
                    }
                    onCanceled: selector.selectionModel.release()
                    Accessible.role: Accessible.Pane
                    Accessible.name: qsTr("Recording area selection")
                }
                // Mode switcher, size readout and Cancel/Record.
                SelectorChrome {
                    anchors.fill: parent
                    selectionModel: selector.selectionModel
                    selection: desktop.selection
                    regionX: desktop.regionX
                    regionY: desktop.regionY
                    leftEdge: desktop.leftEdge
                    topEdge: desktop.topEdge
                    rightEdge: desktop.rightEdge
                    bottomEdge: desktop.bottomEdge
                    intersectsSelection: desktop.intersectsSelection
                    anchored: desktop.anchored
                    ownsRegion: desktop.ownsRegion
                }
            }
        }
    }
}
