pragma Singleton
import QtQuick

// Klap's shared palette. Components use these tokens instead of colour literals.
QtObject {
    // Surfaces, darkest first.
    readonly property color canvas: "#181b1f"
    readonly property color panel: "#202429"
    readonly property color surface: "#24272b"
    readonly property color surfaceTranslucent: "#f024272b"
    readonly property color card: "#272c32"
    readonly property color field: "#30343a"
    readonly property color hover: "#383d44"
    readonly property color pressed: "#41464d"
    readonly property color scrim: "#77111519"
    readonly property color dialogDim: "#73101215"
    readonly property color shadow: "#000000"
    readonly property color trimMask: "#b31c2025"
    readonly property color rail: "#454b53"

    // Lines.
    readonly property color border: "#383e46"
    readonly property color borderStrong: "#454c55"
    readonly property color borderActive: "#525962"

    // Text.
    readonly property color text: "#eef0f2"
    readonly property color textMuted: "#a3a9b2"
    readonly property color textDisabled: "#68707a"
    readonly property color error: "#e8a3a3"

    // Accent and status.
    readonly property color accent: "#ecd789"
    readonly property color accentPressed: "#d5bf73"
    readonly property color accentTint: "#454237"
    readonly property color accentText: "#302a17"
    readonly property color recording: "#fa7778"
    readonly property color danger: "#d9474d"
    readonly property color dangerHover: "#e2585e"
    readonly property color dangerPressed: "#bd3a40"
    readonly property color success: "#9fd3a8"
}
