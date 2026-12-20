import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PropertiesPanel 1.0

ColumnLayout {
    id: outlinerColumn
    spacing: 0
    readonly property var treeModel: PropertiesPanelController.sceneTreeModel
    property int nodeCount: treeModel ? treeModel.rowCount() : 0
    property bool delegatesActive: true

    // SceneOps (#623): surface a refused operation ("cannot remove the
    // only submesh", skeleton mismatch, ...) instead of failing silently.
    Text {
        id: sceneOpsError
        visible: text.length > 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: "#e0805a"
        font.pixelSize: 10
        Timer { id: sceneOpsErrorTimer; interval: 6000; onTriggered: sceneOpsError.text = "" }
    }
    Connections {
        target: outlinerColumn.treeModel
        ignoreUnknownSignals: true
        function onOperationFailed(message) {
            sceneOpsError.text = message
            sceneOpsErrorTimer.restart()
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 4
        Layout.margins: 5
        Layout.preferredHeight: implicitHeight
        Label {
            height: 26
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Scene (Root)")
            font.bold: true
            rightPadding: 8
        }
        EditorButton {
            accent: true
            height: 26
            text: qsTr("Merge animations")
            enabled: PropertiesPanelController.mergeAnimationsEnabled
            onClicked: PropertiesPanelController.triggerMergeAnimations()
        }
        EditorButton {
            accent: true
            height: 26
            text: qsTr("Move to Root")
            visible: PropertiesPanelController.selectionName !== ""
                && PropertiesPanelController.canReparentNode(PropertiesPanelController.selectionName, "root")
            onClicked: PropertiesPanelController.reparentNode(PropertiesPanelController.selectionName, "root")
        }
        EditorButton {
            accent: true
            height: 26
            text: qsTr("Clear Scene")
            visible: outlinerColumn.nodeCount > 0
            onClicked: PropertiesPanelController.clearSceneTreeAllNodes()
        }
    }

    ScrollView {
        id: tree
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        Column {
            width: tree.availableWidth
            Repeater {
                model: outlinerColumn.nodeCount

                Loader {
                    active: outlinerColumn.delegatesActive
                    width: tree.availableWidth
                    source: "qrc:/PropertiesPanel/SceneTreeNode.qml"
                    onLoaded: {
                        item.nodeIndex = outlinerColumn.treeModel.index(index, 0)
                        item.treeModel = outlinerColumn.treeModel
                        item.indentLevel = 0
                        item.width = Qt.binding(function() { return tree.availableWidth })
                        if (item.refreshSelected)
                            item.refreshSelected()
                    }
                }
            }

            Connections {
                target: outlinerColumn.treeModel
                function onModelReset() {
                    outlinerColumn.delegatesActive = false
                    outlinerColumn.nodeCount = outlinerColumn.treeModel
                        ? outlinerColumn.treeModel.rowCount() : 0
                    Qt.callLater(function() { outlinerColumn.delegatesActive = true })
                }
            }
        }
    }
}
