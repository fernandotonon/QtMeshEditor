import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PropertiesPanel 1.0

ColumnLayout {
    id: history
    readonly property var entries: PropertiesPanelController.undoHistory
    spacing: 0

    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 5
        Label {
            Layout.fillWidth: true
            text: history.entries.length ? qsTr("Undo History") : qsTr("No undo history")
            font.bold: true
        }
        EditorButton {
            accent: true
            height: 26
            text: qsTr("Clear History")
            enabled: history.entries.length > 0
            onClicked: PropertiesPanelController.clearUndoHistory()
        }
    }

    ListView {
        id: commands
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: history.entries.length ? history.entries.length + 1 : 0
        currentIndex: PropertiesPanelController.undoIndex
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            required property int index
            objectName: "historyEntry_" + index
            width: commands.width
            height: 28
            highlighted: ListView.isCurrentItem
            background: Rectangle {
                color: parent.highlighted ? parent.palette.highlight
                    : parent.hovered ? Qt.alpha(parent.palette.text, 0.1) : "transparent"
            }
            text: index === 0 ? qsTr("Initial State")
                  : history.entries[index - 1]?.text || qsTr("Command %1").arg(index)
            font.italic: index === 0
            font.bold: highlighted
            opacity: index > commands.currentIndex ? 0.65 : 1
            onClicked: PropertiesPanelController.undoToIndex(index)
        }
    }
}
