import QtQuick
import QtQuick.Controls
import ThemeManager 1.0

// Menu item matching the inspector look (hover = highlight colour, dimmed when
// disabled). Use inside a ThemedMenu.
MenuItem {
    id: control
    implicitHeight: 24
    leftPadding: 10
    rightPadding: 10

    contentItem: Text {
        text: control.text
        color: control.highlighted && control.enabled ? "white" : ThemeManager.textColor
        opacity: control.enabled ? 1.0 : 0.45
        font.pixelSize: 11
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    arrow: Text {
        x: control.width - width - 8
        anchors.verticalCenter: parent.verticalCenter
        visible: control.subMenu
        text: "▸"
        font.pixelSize: 10
        color: control.highlighted ? "white" : ThemeManager.textColor
    }

    background: Rectangle {
        radius: 3
        color: control.highlighted && control.enabled ? ThemeManager.highlightColor : "transparent"
    }
}
