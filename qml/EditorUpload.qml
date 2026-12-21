import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: dialog
    title: qsTr("Upload to QtMesh Cloud")
    flags: Qt.Dialog
    SystemPalette { id: colors }
    color: colors.window
    width: 540; height: 490
    minimumWidth: 400; minimumHeight: 340
    required property string account
    required property string asset
    required property var projects
    required property var files
    property int choice: -1
    property list<string> selectedFiles
    property alias scan: scanBox.checked
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: dialog.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 10
        Label { text: qsTr("Destination account  %1").arg(dialog.account); font.bold: true }
        ThemedComboBox { id: project; model: dialog.projects; Layout.fillWidth: true }
        Label { text: dialog.asset; Layout.fillWidth: true; elide: Text.ElideMiddle }
        Label { text: qsTr("Dependencies") }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            Column {
                width: parent.width
                Repeater {
                    id: entries
                    model: dialog.files
                    delegate: CheckBox {
                        required property var modelData
                        width: parent.width
                        text: modelData.path + (modelData.exists ? "" : qsTr(" (missing)"))
                        checked: modelData.selected
                        ToolTip.visible: hovered
                        ToolTip.text: modelData.reference
                    }
                }
            }
        }
        CheckBox { id: scanBox; checked: true; text: qsTr("Run local scan before upload") }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button { text: qsTr("Cancel"); onClicked: dialog.close() }
            Button {
                text: qsTr("Upload")
                enabled: project.currentIndex >= 0
                onClicked: {
                    dialog.choice = project.currentIndex
                    for (let i = 0; i < entries.count; ++i)
                        if (entries.itemAt(i).checked) dialog.selectedFiles.push(dialog.files[i].path)
                    dialog.close()
                }
            }
        }
    }
}
