import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

MenuItem {
    id: option
    property string shortcutText: ""
    property bool danger: false
    EditorPalette { id: colors }
    implicitHeight: Math.max(32, implicitContentHeight + 12)
    verticalPadding: 6
    leftPadding: 10
    rightPadding: 12
    hoverEnabled: true
    indicator: null
    arrow: null
    contentItem: RowLayout {
        spacing: 6
        Text {
            Layout.preferredWidth: 16
            text: option.checked ? "✓" : ""
            color: option.enabled ? colors.accent : colors.placeholderText
            font.bold: true
        }
        Text {
            id: label
            Layout.fillWidth: true
            text: option.text
            textFormat: Text.PlainText
            color: !option.enabled ? colors.placeholderText
                 : option.danger ? colors.errorText
                 : colors.text
            font.pixelSize: 13
            font.weight: option.checked ? Font.DemiBold : Font.Normal
            elide: Text.ElideMiddle
        }
        Text {
            visible: option.shortcutText.length > 0
            Layout.leftMargin: 18
            text: option.shortcutText
            textFormat: Text.PlainText
            color: colors.placeholderText
            font.pixelSize: 12
        }
        Text {
            visible: !!option.subMenu
            text: option.mirrored ? "‹" : "›"
            color: option.enabled ? colors.accent : colors.placeholderText
            font.pixelSize: 18
        }
    }
    background: OptionBackground {
        focused: option.enabled && (option.highlighted || option.hovered || !!option.subMenu?.visible)
        selected: option.checked
    }
    ToolTip.visible: hovered && label.truncated
    ToolTip.text: text
    ToolTip.delay: 400
}
