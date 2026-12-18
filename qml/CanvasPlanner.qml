import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: planner
    objectName: "canvasPlannerWindow"
    flags: Qt.Dialog
    title: qsTr("Workflow planner")
    width: 670; height: 680
    minimumWidth: 610; minimumHeight: 580
    SystemPalette { id: colors }
    color: colors.window
    required property var sendCommand
    required property var applyCommand
    required property var runCommand
    required property var validateCommand
    required property var resetCommand
    property int choice: -1
    property bool waiting: false
    property alias remote: remote.checked
    property alias structured: tools.checked
    property alias endpoint: endpoint.text
    property alias modelName: modelName.text
    property alias apiKey: key.text
    property alias request: prompt.text
    property alias proposal: proposal.text
    property alias models: modelPicker.model
    property alias modelIndex: modelPicker.currentIndex
    readonly property string modelPath: modelPicker.currentValue ?? ""
    property string status
    onRemoteChanged: status = ""
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: planner.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 8
        RowLayout {
            enabled: !remote.checked && !planner.waiting
            ThemedComboBox {
                id: modelPicker
                objectName: "canvasLocalModel"
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "path"
                displayText: count > 0 ? currentText : qsTr("No AI model downloaded")
            }
            Button {
                text: qsTr("AI Model Settings…")
                onClicked: {
                    settings.active = true
                    if (settings.item) {
                        settings.item.popupType = Popup.Window
                        settings.item.open()
                    }
                }
            }
        }
        RowLayout {
            enabled: !planner.waiting
            CheckBox { id: remote; objectName: "canvasCustomEndpoint"; text: qsTr("Use a custom endpoint") }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Clear conversation")
                onClicked: { planner.resetCommand.trigger(); proposal.clear(); planner.status = "" }
            }
        }
        ColumnLayout {
            visible: remote.checked
            enabled: !planner.waiting
            TextField {
                id: endpoint
                objectName: "canvasEndpoint"
                Layout.fillWidth: true
                placeholderText: qsTr("Chat completions URL")
            }
            RowLayout {
                TextField { id: modelName; objectName: "canvasModel"; Layout.fillWidth: true; placeholderText: qsTr("Endpoint model") }
                TextField { id: key; Layout.fillWidth: true; echoMode: TextInput.Password; placeholderText: qsTr("API key (optional)") }
            }
            CheckBox { id: tools; text: qsTr("Use structured tool calls") }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 95
            TextArea {
                id: prompt
                objectName: "canvasRequest"
                placeholderText: qsTr("Describe a workflow or a change to the current graph.")
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: remote.checked
                ? qsTr("Sends your request, recent conversation, operation schemas and graph connections to the endpoint. Review edits before applying.")
                : qsTr("Uses your local chat model. Review edits before applying.")
        }
        RowLayout {
            Button {
                objectName: "canvasSend"
                enabled: !planner.waiting
                text: remote.checked ? qsTr("Send request to endpoint") : qsTr("Generate proposal")
                onClicked: planner.sendCommand.trigger()
            }
            Label {
                Layout.fillWidth: true
                text: planner.status
                textFormat: Text.PlainText
                maximumLineCount: 3
                elide: Text.ElideRight
                wrapMode: Text.Wrap
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 155
            TextArea {
                id: proposal
                objectName: "canvasProposal"
                placeholderText: qsTr("Editable JSON proposal")
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                font.family: "monospace"
            }
        }
        RowLayout {
            enabled: !planner.waiting
            Button { text: qsTr("Validate proposal"); onClicked: planner.validateCommand.trigger() }
            Button { text: qsTr("Validate and apply edits"); objectName: "canvasApply"; onClicked: planner.applyCommand.trigger() }
            Button { text: qsTr("Approve edits and run workflow"); onClicked: planner.runCommand.trigger() }
        }
    }
    Loader { id: settings; anchors.centerIn: parent; active: false; source: "qrc:/MaterialEditorQML/AISettingsDialog.qml" }
}
