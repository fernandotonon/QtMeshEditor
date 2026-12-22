import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    SystemPalette { id: buttonColors }
    property var command: null
    property url imageUrl
    property bool active: !!command && command.checked
    property string hint: command ? command.toolTip : text
    property var submenu
    // A "portal": settings panel opened from the tool icon's corner arrow (or a right click), 3.x style.
    property bool portal: false
    signal portalRequested()
    readonly property bool dropdown: !!submenu
    EditorMenu { id: menu; commands: control.submenu }
    property bool compact: false
    property int labelPadding: compact ? 4 : 9
    property bool glyph: false
    property bool railTool: false
    readonly property color iconColor: railTool ? (enabled ? "#7bbd2a" : "#b8b8b8")
                                               : active ? buttonColors.accent : buttonColors.buttonText
    property bool accent: false
    property int iconSize: 22
    objectName: command ? command.objectName : ""
    text: command ? command.text : ""
    enabled: !command || command.enabled
    visible: !command || command.visible
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.name: hint
    Accessible.checkable: !!command && command.checkable
    Accessible.checked: active
    // The viewport is a native window drawn above the QML overlay layer, so a plain (in-scene) tooltip is hidden
    // behind it: give the tooltip its own top-level window.
    ToolTip {
        visible: control.hovered && control.hint.length > 0
        delay: 550
        text: control.hint
        popupType: Popup.Window
    }
    onClicked: if (submenu) menu.popup(0, height); else if (command) command.trigger()
    implicitWidth: Math.max(compact ? 22 : 32, label.implicitWidth + 2 * labelPadding)
    implicitHeight: compact ? 20 : 30
    opacity: enabled ? 1 : 0.65
    background: Rectangle {
        radius: control.compact ? 3 : 5
        color: control.active ? buttonColors.light
             : control.down ? buttonColors.mid
             : control.hovered ? buttonColors.light
             : control.accent ? buttonColors.base : "transparent"
        border.width: control.visualFocus || control.active || control.accent ? 1 : 0
        border.color: control.visualFocus ? buttonColors.text
                    : control.active ? buttonColors.accent : buttonColors.mid
    }
    contentItem: Item {
        Text {
            id: label
            anchors.centerIn: parent
            text: commandIcon.source.toString() ? "" : control.text + (control.railTool && control.glyph ? "\uFE0E" : "")
            textFormat: Text.PlainText
            font.pixelSize: control.glyph ? 16 : control.compact ? 10 : 12
            font.bold: control.glyph || control.accent
            color: control.iconColor
        }
        Image {
            id: commandIcon
            anchors.centerIn: parent
            width: control.iconSize
            height: width
            source: control.imageUrl
            fillMode: Image.PreserveAspectFit
            smooth: true
        }
    }
    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 1
        text: "▾"
        font.pixelSize: 10
        color: control.railTool ? control.iconColor : buttonColors.buttonText
        visible: control.dropdown || control.portal
    }
    TapHandler {
        enabled: control.portal
        acceptedButtons: Qt.RightButton
        onTapped: control.portalRequested()
    }
}
