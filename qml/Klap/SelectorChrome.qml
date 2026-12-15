pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Klap

// Region selector chrome: labelled mode card with keyboard hints (see RegionSelector.qml).
// A labelled card: mode switcher with icons, Record, and a hint row that teaches the shortcuts.
Item {
    id: chrome
    required property RegionSelection selectionModel
    // Selection in global logical pixels, and its geometry on this overlay's screen.
    required property rect selection
    required property real regionX
    required property real regionY
    required property real leftEdge
    required property real topEdge
    required property real rightEdge
    required property real bottomEdge
    required property bool intersectsSelection
    // A drawn region or picked window carries the controls; Screen mode keeps them at the top.
    required property bool anchored
    // This screen holds the region's bottom centre, so it shows the anchored controls.
    required property bool ownsRegion
    readonly property real toolbarBelow: regionY + selection.height + 12
    readonly property bool toolbarAbove: toolbarBelow + toolbar.height > height - 8
        && topEdge - toolbar.height - 12 >= 8
    readonly property bool hasSelection: selection.width > 0 && selection.height > 0
    readonly property bool windowMode: selectionModel.mode === RegionSelection.Window
    // Size only: a window's title shows in its own badge so the card never changes width.
    readonly property string sizeText: qsTr("%1 × %2").arg(selection.width).arg(selection.height)
    readonly property bool readoutShown: toolbar.visible && hasSelection
    // The size shows in the card; while the card is hidden (during a drag, or on a screen
    // that doesn't carry it) a small pill above the selection shows it instead.

    // An icon is drawn into a 14 x 14 box with the given colour.
    component ModeIcon: Item {
        property color color: Theme.text
    }
    component RegionIcon: ModeIcon {
        id: regionIcon
        implicitWidth: 14
        implicitHeight: 14
        Repeater {
            model: 4
            Item {
                id: corner
                required property int index
                readonly property bool atRight: index % 2 === 1
                readonly property bool atBottom: index >= 2
                x: atRight ? 14 - 6 : 0
                y: atBottom ? 14 - 6 : 0
                width: 6
                height: 6
                Rectangle {
                    x: corner.atRight ? 4 : 0
                    y: 0
                    width: 2
                    height: 6
                    color: regionIcon.color
                }
                Rectangle {
                    x: 0
                    y: corner.atBottom ? 4 : 0
                    width: 6
                    height: 2
                    color: regionIcon.color
                }
            }
        }
    }
    component WindowIcon: ModeIcon {
        id: windowIcon
        implicitWidth: 14
        implicitHeight: 14
        Rectangle {
            y: 1
            width: 14
            height: 12
            radius: 2
            color: "transparent"
            border.width: 1
            border.color: windowIcon.color
        }
        Rectangle {
            x: 1
            y: 4
            width: 12
            height: 1
            color: windowIcon.color
        }
    }
    component ScreenIcon: ModeIcon {
        id: screenIcon
        implicitWidth: 14
        implicitHeight: 14
        Rectangle {
            y: 1
            width: 14
            height: 9
            radius: 1
            color: "transparent"
            border.width: 1
            border.color: screenIcon.color
        }
        Rectangle {
            x: 6
            y: 10
            width: 2
            height: 2
            color: screenIcon.color
        }
        Rectangle {
            x: 3
            y: 12
            width: 8
            height: 1
            color: screenIcon.color
        }
    }
    component ModeButton: TabButton {
        id: mode
        property Component glyph
        implicitHeight: 30
        padding: 6
        font.pixelSize: 12
        contentItem: Item {
            implicitWidth: modeRow.implicitWidth
            implicitHeight: modeRow.implicitHeight
            Row {
                id: modeRow
                anchors.centerIn: parent
                spacing: 6
                Loader {
                    anchors.verticalCenter: parent.verticalCenter
                    sourceComponent: mode.glyph
                    onLoaded: (item as ModeIcon).color = Qt.binding(() => mode.checked ? Theme.accent : Theme.textMuted)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: mode.text
                    font: mode.font
                    color: mode.checked ? Theme.accent : Theme.textMuted
                }
            }
        }
        background: Rectangle {
            radius: 6
            color: mode.checked ? Theme.accentTint : mode.hovered ? Theme.hover : "transparent"
            border.width: mode.visualFocus ? 1 : 0
            border.color: Theme.accent
        }
    }

    Rectangle {
        id: sizePill
        objectName: "regionSize"
        visible: chrome.intersectsSelection && !toolbar.visible
        x: Math.max(8, Math.min(chrome.width - width - 8, chrome.leftEdge))
        readonly property real aboveRegion: chrome.topEdge - height - 8
        // A visible card placed above the region would cover the pill.
        readonly property bool sharesCardRow: toolbar.visible && chrome.anchored
            && chrome.toolbarAbove && x < toolbar.x + toolbar.width && x + width > toolbar.x
        // Stay above the region's top-left corner, stacked above the card when it sits
        // there too; a region touching the screen top puts it just inside instead.
        y: sharesCardRow && toolbar.y - height - 6 >= 8 ? toolbar.y - height - 6
            : aboveRegion >= 8 ? aboveRegion
            : Math.min(chrome.height - height - 8, chrome.topEdge + 8)
        width: Math.min(pillText.implicitWidth + 16, chrome.width - 16)
        height: pillText.implicitHeight + 10
        radius: 5
        color: Theme.surfaceTranslucent
        Label {
            id: pillText
            anchors.centerIn: parent
            text: chrome.sizeText
            elide: Text.ElideRight
            width: sizePill.width - 16
            font.family: "monospace"
            font.pixelSize: 11
            color: Theme.accent
        }
        Accessible.ignored: true
    }

    // The window's title floats just outside the card, on the side away from the selection,
    // so long titles never widen the card or cover what is being recorded.
    Rectangle {
        id: titleBadge
        objectName: "windowTitleBadge"
        readonly property bool below: !chrome.anchored || !chrome.toolbarAbove
        readonly property real belowY: toolbar.y + toolbar.height + 8
        readonly property real aboveY: toolbar.y - height - 8
        visible: toolbar.visible && chrome.windowMode && chrome.hasSelection
            && chrome.selectionModel.windowTitle !== ""
        width: Math.min(titleText.implicitWidth + 24, 360, chrome.width - 16)
        height: titleText.implicitHeight + 10
        radius: height / 2
        x: Math.round(Math.max(8, Math.min(chrome.width - width - 8, toolbar.x + toolbar.width / 2 - width / 2)))
        y: Math.round(below && belowY + height <= chrome.height - 8 ? belowY
            : !below && aboveY >= 8 ? aboveY
            : below ? aboveY : belowY)
        color: Theme.surfaceTranslucent
        border.width: 1
        border.color: Theme.borderStrong
        Label {
            id: titleText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, titleBadge.width - 24)
            text: chrome.selectionModel.windowTitle
            maximumLineCount: 1
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: 12
        }
        Accessible.name: qsTr("Window: %1").arg(chrome.selectionModel.windowTitle)
    }

    Rectangle {
        id: toolbar
        objectName: "regionSelectorToolbar"
        visible: !chrome.selectionModel.dragging && (!chrome.anchored || chrome.ownsRegion)
        x: chrome.anchored
            ? Math.max(8, Math.min(chrome.width - width - 8,
                chrome.regionX + chrome.selection.width / 2 - width / 2))
            : (chrome.width - width) / 2
        y: !chrome.anchored ? 16
            : !chrome.toolbarAbove ? Math.min(chrome.height - height - 8, chrome.toolbarBelow)
            : chrome.topEdge - height - 12
        // Fixed width: the hint elides rather than resizing the card.
        width: Math.min(400, chrome.width - 24)
        height: toolbarContent.implicitHeight + 20
        radius: 12
        color: Theme.surfaceTranslucent
        border.width: 1
        border.color: Theme.borderStrong
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }
        ColumnLayout {
            id: toolbarContent
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: 10
            anchors.bottomMargin: 10
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TabBar {
                    id: modeTabs
                    objectName: "regionSelectorMode"
                    currentIndex: chrome.selectionModel.mode
                    Layout.fillWidth: true
                    Layout.preferredWidth: 200
                    padding: 2
                    spacing: 2
                    background: Rectangle {
                        radius: 8
                        color: Theme.field
                    }
                    ModeButton {
                        text: qsTr("Region")
                        glyph: Component { RegionIcon {} }
                        onClicked: chrome.selectionModel.mode = RegionSelection.Region
                    }
                    ModeButton {
                        objectName: "windowModeButton"
                        text: qsTr("Window")
                        glyph: Component { WindowIcon {} }
                        enabled: chrome.selectionModel.windowsAvailable
                        opacity: enabled ? 1 : 0.4
                        ToolTip.visible: !enabled && hovered
                        ToolTip.text: qsTr("Window selection needs Klap to be installed and launched from the menu.")
                        onClicked: chrome.selectionModel.mode = RegionSelection.Window
                    }
                    ModeButton {
                        text: qsTr("Screen")
                        glyph: Component { ScreenIcon {} }
                        onClicked: chrome.selectionModel.mode = RegionSelection.Screen
                    }
                    Accessible.name: qsTr("Recording area mode")
                }
                Button {
                    id: record
                    objectName: "confirmRegionSelection"
                    text: qsTr("Record")
                    enabled: chrome.selectionModel.valid
                    Layout.preferredHeight: modeTabs.implicitHeight
                    implicitWidth: 92
                    padding: 8
                    font.pixelSize: 12
                    font.bold: true
                    onClicked: chrome.selectionModel.confirm()
                    contentItem: Item {
                        implicitWidth: recordRow.implicitWidth
                        implicitHeight: recordRow.implicitHeight
                        Row {
                            id: recordRow
                            anchors.centerIn: parent
                            spacing: 7
                            opacity: record.enabled ? 1 : 0.5
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 8
                                height: 8
                                radius: 4
                                color: Theme.danger
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: record.text
                                font: record.font
                                color: Theme.accentText
                            }
                        }
                    }
                    background: Rectangle {
                        radius: 8
                        color: !record.enabled ? Theme.field
                            : record.down ? Theme.accentPressed : Theme.accent
                        opacity: record.enabled ? (record.hovered && !record.down ? 0.92 : 1) : 0.6
                        border.width: record.visualFocus ? 2 : 0
                        border.color: Theme.text
                    }
                    Accessible.name: qsTr("Record the selected area")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                Label {
                    id: hintLabel
                    // Before a selection: how to make one; after: how to change it.
                    text: chrome.selectionModel.mode === RegionSelection.Screen
                            ? (chrome.selectionModel.valid ? qsTr("Click to switch screen")
                               : chrome.hasSelection ? qsTr("Click to record this screen")
                               : qsTr("Click a screen to select it"))
                        : chrome.windowMode
                            ? (chrome.selectionModel.valid ? qsTr("Click to switch window")
                                                           : qsTr("Click a window to select it"))
                        : chrome.selectionModel.valid ? qsTr("Drag to redraw")
                        : qsTr("Drag to select a region")
                    color: Theme.textMuted
                    font.pixelSize: 11
                    // Up to its natural width; shrinks (eliding) only when the row is tight.
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth
                    Layout.minimumWidth: 40
                    elide: Text.ElideRight
                }
                Label {
                    text: " · "
                    visible: chrome.readoutShown
                    color: Theme.textMuted
                    font.pixelSize: 11
                }
                Label {
                    id: readout
                    objectName: "regionSize"
                    visible: chrome.readoutShown
                    text: chrome.sizeText
                    color: Theme.text
                    font.pixelSize: 11
                    // The size never truncates; the hint gives way first.
                    Layout.minimumWidth: implicitWidth
                    Layout.maximumWidth: implicitWidth
                    Accessible.name: qsTr("Selection size")
                }
                Item {
                    Layout.fillWidth: true
                    visible: chrome.readoutShown
                }
                AbstractButton {
                    id: cancel
                    objectName: "cancelRegionSelection"
                    Layout.leftMargin: 10
                    padding: 3
                    hoverEnabled: true
                    onClicked: chrome.selectionModel.cancel()
                    contentItem: Row {
                        spacing: 5
                        KeyCap {
                            anchors.verticalCenter: parent.verticalCenter
                            pixelSize: 10
                            text: "Esc"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("cancel")
                            font.pixelSize: 11
                            color: cancel.hovered ? Theme.text : Theme.textMuted
                        }
                    }
                    background: Rectangle {
                        radius: 5
                        color: cancel.down ? Theme.pressed : cancel.hovered ? Theme.hover : "transparent"
                        border.width: cancel.visualFocus ? 1 : 0
                        border.color: Theme.accent
                    }
                    Accessible.name: qsTr("Cancel selection")
                }
                Row {
                    Layout.leftMargin: 6
                    spacing: 5
                    KeyCap {
                        anchors.verticalCenter: parent.verticalCenter
                        pixelSize: 10
                        text: "Enter"
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("record")
                        font.pixelSize: 11
                        color: Theme.textMuted
                    }
                }
            }
        }
    }
}
