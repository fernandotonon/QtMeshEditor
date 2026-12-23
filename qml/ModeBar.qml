import QtQuick
import EditorMode 1.0

Row {
    id: root
    spacing: 3
    property var modes: EditorModeController.availableModes
    Repeater {
        model: root.modes
        delegate: EditorButton {
            required property var modelData
            anchors.verticalCenter: parent.verticalCenter
            objectName: "editorMode_" + modelData.mode
            text: modelData.label
            active: EditorModeController.currentMode === modelData.mode
            onClicked: EditorModeController.requestMode(modelData.mode)
        }
    }
}
