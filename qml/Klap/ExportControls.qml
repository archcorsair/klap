pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import Klap

// Export controls at the right of the transport row: a settings chip that opens an upward
// popover, then the Export button, which also shows progress and the result. Links for the
// result (Cancel, Show in folder, Details) sit between them.
Item {
    id: exports
    objectName: "exportControls"
    required property AppController controller
    property bool canExport: false
    property bool chooseFile: false
    // Pixel size of the recorded clip; empty while unknown.
    property size sourceSize: Qt.size(0, 0)
    // idle | exporting | success | failed | cancelled, as the Export button shows it.
    property string phase: "idle"
    property real progress: 0
    property string resultText: ""
    property bool folderLinkShown: false
    property bool detailsShown: false
    // The clip's current trim and FPS have been exported; any edit marks them unsaved again.
    readonly property bool exported: !controller.unsaved && controller.source.toString().length > 0
    // True while the options popover is open; its controls use the arrow keys.
    readonly property bool popupOpen: popup.visible
    readonly property bool sourceKnown: sourceSize.width > 0 && sourceSize.height > 0
    readonly property bool limited: controller.exportMaxSizeMb > 0
    readonly property var scaleChoices: [100, 75, 50]
    readonly property var sizeChoices: [0, 10, 25, 50]
    readonly property real spacing: 8
    // The result slot is always reserved, so the chip and button never shift when it fills.
    readonly property real slotSize: 32
    // Width the chip may use after the Export button and the result slot.
    readonly property real chipBudget: width - exportButton.width - slotSize - 2 * spacing
    readonly property string chipFullText: qsTr("%1 · %2 FPS ▴").arg(qualityName()).arg(controller.exportFps)
    readonly property string chipShortText: qsTr("%1 ▴").arg(qualityName())
    // Full summary, then the quality alone, then just the arrow in a very narrow editor.
    readonly property real chipPadding: 20
    readonly property string chipText: chipMetrics.advanceWidth(chipFullText) + chipPadding <= chipBudget ? chipFullText
        : chipMetrics.advanceWidth(chipShortText) + chipPadding <= chipBudget ? chipShortText : "▴"
    signal exportToFileRequested(url destination)
    signal exportToClipboardRequested()
    signal cancelRequested()
    signal detailsRequested()
    signal folderRequested()
    implicitWidth: row.implicitWidth
    implicitHeight: 32

    // Output size for a scale in percent: even dimensions, 100% being the source padded to even.
    function outputText(percent: int): string {
        return qsTr("%1 × %2").arg(Math.floor(sourceSize.width * percent / 200) * 2)
            .arg(Math.floor(sourceSize.height * percent / 200) * 2)
    }
    function qualityName(): string {
        if (limited)
            return qsTr("≤ %1 MB").arg(controller.exportMaxSizeMb)
        switch (controller.exportQuality) {
        case AppController.Small: return qsTr("Small")
        case AppController.Balanced: return qsTr("Balanced")
        case AppController.High: return qsTr("High")
        default: return ""
        }
    }
    function qualityHint(): string {
        if (limited)
            return qsTr("Quality adapts to fit %1 MB").arg(controller.exportMaxSizeMb)
        switch (controller.exportQuality) {
        case AppController.Small: return qsTr("Smallest file, softer detail")
        case AppController.Balanced: return qsTr("Good quality at a reasonable size")
        case AppController.High: return qsTr("Sharp text and detail, larger file")
        default: return ""
        }
    }
    onPhaseChanged: if (phase === "exporting") popup.close()
    function closeOptions(): void { popup.close() }
    // Export with the current settings, whatever the "To" setting says (the keyboard shortcuts).
    function exportTo(file: bool): void {
        if (!canExport || chooseFile || controller.busy)
            return
        popup.close()
        if (file)
            chooseFile = true
        else
            exportToClipboardRequested()
    }

    FontMetrics {
        id: chipMetrics
        font.pixelSize: 12
    }
    RowLayout {
        id: row
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: exports.spacing
        EditorButton {
            id: chip
            objectName: "exportOptions"
            checkable: true
            checked: popup.visible
            enabled: !exports.controller.busy
            text: exports.chipText
            font.pixelSize: 12
            leftPadding: exports.chipPadding / 2
            rightPadding: exports.chipPadding / 2
            implicitHeight: 32
            // Whole pixels: fractional text widths would nudge the layout by sub-pixels.
            implicitWidth: Math.ceil(Math.min(chipMetrics.advanceWidth(exports.chipText) + exports.chipPadding,
                Math.max(0, Math.floor(exports.chipBudget))))
            helpText: qsTr("%1 · %2 · %3 FPS · %4").arg(exports.qualityName())
                .arg(exports.sourceKnown ? exports.outputText(exports.controller.exportScale) : qsTr("source size"))
                .arg(exports.controller.exportFps)
                .arg(destination.currentIndex === 0 ? qsTr("Clipboard") : qsTr("File"))
            Accessible.name: qsTr("Export options")
            Layout.preferredWidth: implicitWidth
            background: Rectangle {
                radius: 6
                color: chip.down ? Theme.pressed : chip.checked || chip.hovered ? Theme.hover : Theme.field
                border.width: chip.visualFocus ? 2 : 1
                border.color: chip.visualFocus ? Theme.accent : Theme.borderStrong
            }
            contentItem: Text {
                text: chip.text
                font: chip.font
                color: chip.enabled ? Theme.text : Theme.textDisabled
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            onClicked: popup.visible ? popup.close() : popup.open()
        }
        // Cancel, Show in folder and Details share one fixed icon slot left of the Export button.
        Item {
            id: extras
            implicitWidth: exports.slotSize
            implicitHeight: exports.slotSize
            Layout.preferredWidth: exports.slotSize
            Layout.preferredHeight: exports.slotSize
            component SlotButton: EditorButton {
                anchors.fill: parent
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: 200 } }
            }
            SlotButton {
                id: cancel
                objectName: "cancelExport"
                text: qsTr("×")
                font.pixelSize: 20
                opacity: exports.phase === "exporting" ? 1 : 0
                helpText: qsTr("Cancel export")
                Accessible.name: qsTr("Cancel export")
                onClicked: exports.cancelRequested()
            }
            SlotButton {
                id: folderLink
                objectName: "showExportFolder"
                opacity: exports.folderLinkShown && exports.phase !== "exporting" ? 1 : 0
                helpText: qsTr("Show in folder")
                Accessible.name: qsTr("Show in folder")
                onClicked: exports.folderRequested()
                // Folder glyph: tab plus body.
                contentItem: Item {
                    Rectangle {
                        x: (parent.width - 16) / 2
                        y: (parent.height - 12) / 2 - 1
                        width: 7
                        height: 3
                        radius: 1
                        color: Theme.textMuted
                    }
                    Rectangle {
                        x: (parent.width - 16) / 2
                        y: (parent.height - 12) / 2 + 1
                        width: 16
                        height: 11
                        radius: 2
                        color: "transparent"
                        border.width: 1.5
                        border.color: folderLink.hovered ? Theme.text : Theme.textMuted
                    }
                }
            }
            SlotButton {
                id: detailsLink
                objectName: "exportDetails"
                opacity: exports.detailsShown && exports.phase !== "exporting" ? 1 : 0
                helpText: qsTr("Export failed — show details")
                Accessible.name: qsTr("Show export failure details")
                onClicked: exports.detailsRequested()
                // Alert glyph: "!" in a ring, in the error colour.
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 17
                        height: 17
                        radius: width / 2
                        color: "transparent"
                        border.width: 1.5
                        border.color: Theme.error
                        Text {
                            anchors.centerIn: parent
                            text: "!"
                            color: Theme.error
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
        ExportButton {
            id: exportButton
            objectName: "saveExport"
            phase: exports.phase
            progress: exports.progress
            resultText: exports.resultText
            idleText: exports.exported ? qsTr("Export again") : qsTr("Export")
            enabled: exports.canExport
            helpText: exports.phase === "idle" ? qsTr("Export (Ctrl+S to save, Ctrl+C to copy)") : ""
            Layout.preferredWidth: implicitWidth
            onClicked: {
                popup.close()
                if (destination.currentIndex === 1)
                    exports.chooseFile = true
                else
                    exports.exportToClipboardRequested()
            }
        }
    }
    Popup {
        id: popup
        objectName: "exportOptionsPopup"
        parent: chip
        popupType: Popup.Item
        modal: true
        dim: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        // Opens upward, right-aligned to the chip, over the video.
        x: chip.width - width
        y: -height - 8
        padding: 14
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 90 } }
        background: Rectangle {
            radius: 8
            color: Theme.surface
            border.color: Theme.borderStrong
        }
        contentItem: ColumnLayout {
            spacing: 10
            component RowLabel: Label {
                color: Theme.textMuted
                font.pixelSize: 11
                Layout.preferredWidth: 52
                Layout.preferredHeight: 28
                Layout.alignment: Qt.AlignTop
                verticalAlignment: Text.AlignVCenter
            }
            RowLayout {
                spacing: 12
                RowLabel { text: qsTr("Quality") }
                ColumnLayout {
                    spacing: 4
                    SegmentedControl {
                        id: quality
                        objectName: "exportQuality"
                        model: [qsTr("Small"), qsTr("Balanced"), qsTr("High")]
                        segmentWidth: 76
                        // With a max size set no preset applies; clicking one clears the limit.
                        currentIndex: exports.limited ? -1 : exports.controller.exportQuality
                        opacity: exports.limited ? 0.5 : 1
                        enabled: exports.canExport
                        onActivated: function(index) {
                            if (index < 0)
                                return
                            exports.controller.exportMaxSizeMb = 0
                            if (index !== exports.controller.exportQuality)
                                exports.controller.exportQuality = index
                        }
                        Accessible.name: qsTr("Export quality")
                    }
                    Label {
                        objectName: "exportQualityHint"
                        text: exports.qualityHint()
                        color: Theme.textMuted
                        font.pixelSize: 11
                    }
                }
            }
            RowLayout {
                spacing: 12
                RowLabel { text: qsTr("Max size") }
                SegmentedControl {
                    objectName: "exportMaxSize"
                    model: [qsTr("None"), qsTr("10 MB"), qsTr("25 MB"), qsTr("50 MB")]
                    segmentWidth: 57
                    currentIndex: exports.sizeChoices.indexOf(exports.controller.exportMaxSizeMb)
                    enabled: exports.canExport
                    onActivated: function(index) {
                        if (index >= 0 && exports.sizeChoices[index] !== exports.controller.exportMaxSizeMb)
                            exports.controller.exportMaxSizeMb = exports.sizeChoices[index]
                    }
                    Accessible.name: qsTr("Maximum file size")
                }
            }
            RowLayout {
                spacing: 12
                RowLabel { text: qsTr("Size") }
                RowLayout {
                    spacing: 10
                    SegmentedControl {
                        objectName: "exportScale"
                        model: exports.scaleChoices.map(percent => qsTr("%1%").arg(percent))
                        segmentWidth: 56
                        currentIndex: exports.scaleChoices.indexOf(exports.controller.exportScale)
                        enabled: exports.canExport
                        onActivated: function(index) {
                            if (index >= 0 && exports.scaleChoices[index] !== exports.controller.exportScale)
                                exports.controller.exportScale = exports.scaleChoices[index]
                        }
                        Accessible.name: qsTr("Export size")
                    }
                    Label {
                        visible: exports.sourceKnown
                        text: qsTr("→ %1").arg(exports.outputText(exports.controller.exportScale))
                        color: Theme.textMuted
                        font.pixelSize: 11
                        font.features: { "tnum": 1 }
                    }
                }
            }
            RowLayout {
                spacing: 12
                RowLabel { text: qsTr("FPS") }
                SpinBox {
                    id: fps
                    objectName: "exportFps"
                    from: 1
                    to: 120
                    value: exports.controller.exportFps
                    editable: true
                    enabled: exports.canExport
                    onValueModified: exports.controller.exportFps = value
                    Layout.preferredWidth: 102
                        implicitHeight: 28
                    leftPadding: 26
                    rightPadding: 26
                    topPadding: 0
                    bottomPadding: 0
                    validator: IntValidator { bottom: fps.from; top: fps.to }
                    contentItem: TextInput {
                        text: fps.displayText
                        font.family: "monospace"
                        font.pixelSize: 12
                        color: fps.enabled ? Theme.text : Theme.textDisabled
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        readOnly: !fps.editable
                        validator: fps.validator
                        inputMethodHints: Qt.ImhFormattedNumbersOnly
                        selectByMouse: true
                    }
                    background: Rectangle {
                        radius: 5
                        color: Theme.field
                        border.color: fps.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                    down.indicator: Rectangle {
                        implicitWidth: 25
                        implicitHeight: 28
                        radius: 5
                        color: fps.down.pressed ? Theme.pressed : fps.down.hovered ? Theme.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "−"
                            font.pixelSize: 17
                            color: fps.enabled ? Theme.textMuted : Theme.textDisabled
                            Accessible.ignored: true
                        }
                    }
                    up.indicator: Rectangle {
                        x: fps.width - width
                        implicitWidth: 25
                        implicitHeight: 28
                        radius: 5
                        color: fps.up.pressed ? Theme.pressed : fps.up.hovered ? Theme.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            font.pixelSize: 17
                            color: fps.enabled ? Theme.textMuted : Theme.textDisabled
                            Accessible.ignored: true
                        }
                    }
                    Accessible.name: qsTr("Export frame rate")
                }
            }
            RowLayout {
                spacing: 12
                RowLabel { text: qsTr("To") }
                SegmentedControl {
                    id: destination
                    objectName: "exportDestination"
                    model: [qsTr("Clipboard"), qsTr("File…")]
                    segmentWidth: 87
                    enabled: exports.canExport
                    Accessible.name: qsTr("Export destination")
                }
            }
        }
    }
    Loader {
        active: exports.chooseFile
        sourceComponent: FileDialog {
            title: qsTr("Save MP4")
            fileMode: FileDialog.SaveFile
            nameFilters: [qsTr("MP4 video (*.mp4)")]
            defaultSuffix: "mp4"
            currentFolder: exports.controller.exportFolder
            Component.onCompleted: open()
            onAccepted: {
                exports.exportToFileRequested(selectedFile)
                exports.chooseFile = false
            }
            onRejected: exports.chooseFile = false
        }
    }
}
