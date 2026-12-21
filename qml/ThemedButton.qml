import QtQuick
import QtQuick.Controls

Button {
    SystemPalette { id: colors }
    implicitHeight: 24
    leftPadding: 10
    rightPadding: 10
    topPadding: 2
    bottomPadding: 2
    font.pixelSize: 11

    background: Rectangle {
        radius: 3
        color: !parent.enabled
            ? colors.window
            : parent.pressed
                ? colors.midlight
                : parent.hovered
                    ? colors.light
                    : colors.button
        border.color: parent.visualFocus || parent.hovered ? colors.accent : colors.mid
        border.width: 1
    }

    contentItem: Text {
        text: parent.text
        font: parent.font
        color: parent.enabled
            ? colors.buttonText
            : colors.placeholderText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
