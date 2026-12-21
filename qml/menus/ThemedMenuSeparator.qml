import QtQuick
import QtQuick.Controls.Basic

MenuSeparator {
    SystemPalette { id: colors }
    horizontalPadding: 8
    verticalPadding: 4
    contentItem: Rectangle {
        implicitHeight: 1
        color: colors.mid
    }
}
