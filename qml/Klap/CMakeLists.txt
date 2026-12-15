qt_add_library(klap_ui STATIC)
set_source_files_properties(Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(klap_ui
    URI Klap
    SOURCES
        ../../src/appcontroller.h
        ../../src/appcontroller.cpp
        ../../src/previewframes.h
        ../../src/previewframes.cpp
        ../../src/regionselection.h
        ../../src/regionselection.cpp
    QML_FILES
        Main.qml
        RecorderPanel.qml
        PreviewPanel.qml
        TrimTimeline.qml
        EditorButton.qml
        ExportControls.qml
        ExportButton.qml
        SegmentedControl.qml
        EditorHeader.qml
        CaptureWindow.qml
        RegionSelector.qml
        SelectorChrome.qml
        KeyCap.qml
        KlapDialog.qml
        RecordingFrame.qml
        PlaybackIcon.qml
        SuccessCheck.qml
        Theme.qml
        DiagnosticsDialog.qml
        ShortcutsDialog.qml
        ConfirmDiscardDialog.qml
)
target_link_libraries(klap_ui PUBLIC klap_core klap_capture Qt6::Quick Qt6::QuickControls2 PRIVATE LayerShellQt::Interface)
target_compile_options(klap_ui PRIVATE -Wall -Wextra -Wpedantic)
