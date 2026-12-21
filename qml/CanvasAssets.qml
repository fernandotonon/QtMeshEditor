import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: assets
    title: qsTr("Workflow assets")
    flags: Qt.Dialog
    width: 600; height: 440
    minimumWidth: 520; minimumHeight: 300
    SystemPalette { id: colors }
    color: colors.window
    required property var entries
    property int choice: -1
    readonly property int selected: list.currentIndex
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: assets.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: assets.entries
            ScrollBar.vertical: ScrollBar {}
            Label { anchors.centerIn: parent; visible: !list.count; text: qsTr("Run a workflow to produce assets.") }
            delegate: ItemDelegate {
                required property var modelData
                required property int index
                width: list.width
                highlighted: ListView.isCurrentItem
                contentItem: RowLayout {
                    Image { source: modelData.thumbnail; Layout.preferredWidth: 44; Layout.preferredHeight: 44; fillMode: Image.PreserveAspectFit }
                    Label { text: modelData.title; Layout.fillWidth: true; elide: Text.ElideRight }
                }
                onClicked: list.currentIndex = index
                onDoubleClicked: if (modelData.thumbnail.toString()) {
                    list.currentIndex = index
                    assets.choice = 0
                    assets.close()
                }
            }
        }
        RowLayout {
            Button {
                text: qsTr("Expand preview…")
                enabled: !!assets.entries[assets.selected]?.thumbnail.toString()
                onClicked: { assets.choice = 0; assets.close() }
            }
            Button {
                text: qsTr("Open artifact folder")
                enabled: assets.selected >= 0
                onClicked: Qt.openUrlExternally(assets.entries[assets.selected].folder)
            }
            Button {
                text: qsTr("Cloud quality gate…")
                enabled: assets.selected >= 0
                onClicked: { assets.choice = 1; assets.close() }
            }
        }
    }
}
