import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import EditorMode 1.0
import PropertiesPanel 1.0

Rectangle {
    id: status
    property string selection
    property string message
    property string hint
    EditorPalette { id: colors }
    color: colors.window
    Connections {
        target: EditModeController
        function onEditHintMessage(message) {
            status.hint = message
            hintTimer.restart()
        }
    }
    Timer { id: hintTimer; interval: 5000; onTriggered: status.hint = "" }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 12
        Text {
            Layout.fillWidth: true
            text: upload?.visible ? upload.label : status.message || status.selection
            color: upload?.visible && upload.failed ? colors.errorText : colors.windowText
            font.pixelSize: 12
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
        }
        ProgressBar {
            visible: !!upload && upload.visible
            Layout.preferredWidth: 160
            value: upload ? upload.current / upload.total : 0
        }
        EditorButton {
            visible: !!upload && upload.visible && !upload.finished
            compact: true
            text: qsTr("Cancel")
            onClicked: upload.cancel()
        }
        Text {
            color: colors.pendingText
            visible: status.hint.length > 0
            text: status.hint
            font.pixelSize: 12
            textFormat: Text.PlainText
            Layout.maximumWidth: status.width / 2
            elide: Text.ElideRight
        }
        Text {
            objectName: "editorStatusMode"
            color: EditModeController.editModeActive ? colors.accent : colors.windowText
            font.bold: true
            font.pixelSize: 12
            text: EditorModeController.statusText
        }
    }
}
