import QtQuick

// Semantic states use paired foregrounds and fills alongside the Qt palette.
SystemPalette {
    readonly property bool darkTheme: window.hslLightness < 0.5
    readonly property color readyText: darkTheme ? "#8ee4b5" : "#11613d"
    readonly property color readyFill: darkTheme ? "#203e34" : "#e4f6ed"
    readonly property color pendingText: darkTheme ? "#ffd28a" : "#814800"
    readonly property color pendingFill: darkTheme ? "#453721" : "#fff1d8"
    readonly property color errorText: darkTheme ? "#ffa6a6" : "#a22631"
    readonly property color errorFill: darkTheme ? "#492930" : "#ffe8ea"
}
