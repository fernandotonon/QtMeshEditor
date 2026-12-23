import QtQuick
import QtQuick.Controls.Basic
import "qrc:/menus"

ComboBox {
    id: control
    SystemPalette { id: colors }
    implicitHeight: 28
    leftPadding: 9
    rightPadding: 26
    hoverEnabled: true

    contentItem: Text {
        text: control.displayText
        textFormat: Text.PlainText
        font: control.font
        color: control.enabled ? colors.text : colors.placeholderText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideMiddle
    }

    indicator: Text {
        x: control.width - width - 9
        anchors.verticalCenter: parent.verticalCenter
        text: control.popup.visible ? "▴" : "▾"
        font.pixelSize: 16
        color: control.enabled ? colors.accent : colors.placeholderText
    }

    background: Rectangle {
        implicitWidth: 120
        radius: 5
        color: control.enabled ? colors.base : colors.window
        border.color: control.activeFocus || control.hovered || control.popup.visible
            ? colors.accent : colors.mid
    }

    delegate: ItemDelegate {
        id: option
        required property int index
        readonly property bool selected: control.currentIndex === index
        width: choices.width
        implicitHeight: Math.max(32, label.implicitHeight + 12)
        verticalPadding: 6
        leftPadding: 10
        rightPadding: 12
        hoverEnabled: true
        highlighted: control.highlightedIndex === index
        text: control.textAt(index)
        contentItem: Row {
            spacing: 6
            Text {
                width: 16
                anchors.verticalCenter: parent.verticalCenter
                text: option.selected ? "✓" : ""
                color: colors.accent
                font.bold: true
            }
            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 22
                text: option.text
                textFormat: Text.PlainText
                font.pixelSize: Math.max(13, control.font.pixelSize)
                font.weight: option.selected ? Font.DemiBold : Font.Normal
                color: colors.text
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
        background: OptionBackground {
            focused: option.highlighted || option.hovered
            selected: option.selected
        }
        ToolTip.visible: hovered && label.truncated
        ToolTip.text: text
        ToolTip.delay: 400
    }

    // The separate window also keeps long lists above the native Ogre viewport.
    popup: Popup {
        popupType: Popup.Window
        y: control.height + 3
        width: Math.max(control.width, 180)
        implicitHeight: Math.min(choices.contentHeight + 10, 300)
        padding: 5
        contentItem: ListView {
            id: choices
            clip: true
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
        }
        background: PopupSurface {}
    }
}
