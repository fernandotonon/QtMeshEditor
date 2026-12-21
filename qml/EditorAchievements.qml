import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: toast
    required property var achievements
    flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    SystemPalette { id: colors }
    color: colors.base
    width: content.implicitWidth + 36
    height: content.implicitHeight + 28
    x: transientParent ? transientParent.x + transientParent.width - width - 20 : 0
    y: transientParent ? transientParent.y + 60 : 0
    ColumnLayout {
        id: content
        anchors.centerIn: parent
        Label { text: qsTr("Achievement unlocked"); color: colors.accent; font.bold: true }
        Repeater {
            model: toast.achievements
            delegate: Label {
                required property var modelData
                text: modelData.title + (modelData.xp > 0 ? "  +" + modelData.xp + " XP" : "")
                textFormat: Text.PlainText
                color: colors.text
            }
        }
    }
    Timer { interval: 4500; running: toast.visible; onTriggered: toast.close() }
    TapHandler { onTapped: toast.close() }
}
