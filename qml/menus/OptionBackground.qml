import QtQuick

Rectangle {
    required property bool focused
    property bool selected: false
    SystemPalette { id: colors }
    radius: 4
    color: focused ? colors.light
         : selected ? Qt.tint(colors.base, Qt.alpha(colors.accent, 0.09)) : "transparent"
    border.color: focused ? colors.accent : "transparent"
}
