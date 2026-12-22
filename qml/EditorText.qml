import QtQuick
import QtQuick.Controls.Basic

// Add > 3D Text...: a small dialog hosting the shared DCC tool section in "text" mode.
Window {
    id: dlg
    objectName: "editorText"
    title: qsTr("Add 3D Text")
    flags: Qt.Dialog
    SystemPalette { id: colors }
    color: colors.window
    width: 360
    height: body.item ? body.item.height + 24 : 260
    minimumWidth: 320
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: dlg.close() }
    Loader {
        id: body
        x: 8; y: 8
        width: parent.width - 16
        source: "qrc:/AnimationControl/DccToolSection.qml"
        onLoaded: item.tool = "text"
    }
}
