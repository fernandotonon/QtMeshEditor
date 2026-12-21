import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import AnimationControl 1.0

ColumnLayout {
    id: panels
    objectName: "bottomTools"
    spacing: 0
    property string activeTool: "context"
    property alias logDocument: consolePanel.logDocument
    readonly property var tools: ["context", "scene", "history", "console", "assetBrowser", "dopeSheet", "curveEditor"]
    readonly property var openTools: tools.filter(id => panelCommands[id].checked)
    readonly property bool hasPanels: openTools.length > 0
    onOpenToolsChanged: if (!openTools.includes(activeTool)) activeTool = openTools[0] ?? ""

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 4
        Layout.rightMargin: 4
        spacing: 2
        Flickable {
            id: tabStrip
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            clip: true
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
            contentWidth: tabs.width
            contentHeight: height
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: tabs
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    model: panels.openTools
                    delegate: EditorButton {
                        required property string modelData
                        objectName: modelData + "Tab"
                        text: modelData === "context" ? qsTr("Context")
                             : modelData === "dopeSheet" && AnimationControlController.selectedAnimation
                             ? qsTr("Dope Sheet — %1").arg(AnimationControlController.selectedAnimation)
                             : panelCommands[modelData].text
                        active: panels.activeTool === modelData
                        labelPadding: tabStrip.width < 440 ? 5 : 9
                        height: 25
                        onClicked: panels.activeTool = modelData
                    }
                }
            }
        }
        EditorButton {
            text: "×"
            compact: true
            hint: qsTr("Close current panel")
            onClicked: panelCommands[panels.activeTool].trigger()
        }
    }
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        component ToolPanel: Loader {
            required property string tool
            objectName: tool + "Panel"
            anchors.fill: parent
            visible: panels.activeTool === tool
            active: false
            onVisibleChanged: if (visible) active = true
            Component.onCompleted: if (visible) active = true
        }
        ToolPanel {
            tool: "context"
            source: "qrc:/BottomContextPanel/BottomContextPanel.qml"
            onLoaded: item.materialEditorAction = materialCommand
        }
        ToolPanel { tool: "scene"; source: "ScenePanel.qml" }
        ToolPanel { tool: "history"; source: "HistoryPanel.qml" }
        ConsolePanel {
            id: consolePanel
            anchors.fill: parent
            visible: panels.activeTool === "console"
        }
        ToolPanel { tool: "assetBrowser"; source: "qrc:/AssetBrowser/AssetBrowser.qml" }
        ToolPanel { tool: "dopeSheet"; source: "qrc:/AnimationControl/AnimationDopeSheet.qml" }
        ToolPanel { tool: "curveEditor"; source: "qrc:/AnimationControl/AnimationCurveEditor.qml" }
    }
}
