import QtQuick
import QtQuick.Controls
import ThemeManager 1.0

// Context menu / submenu in the inspector palette (input colour, border,
// rounded corners) instead of the platform default.
Menu {
    id: control
    padding: 4
    implicitWidth: 200

    delegate: ThemedMenuItem {}

    background: Rectangle {
        implicitWidth: 200
        color: ThemeManager.inputColor
        border.color: ThemeManager.borderColor
        border.width: 1
        radius: 4
    }
}
