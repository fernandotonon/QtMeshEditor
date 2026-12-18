import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: settings
    objectName: "mcpSettings"
    title: qsTr("MCP Server Settings")
    flags: Qt.Dialog
    width: 390; height: 220
    minimumWidth: 360; minimumHeight: 210
    required property int port
    required property bool running
    property bool failed: false
    SystemPalette { id: colors }
    color: colors.window
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: settings.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        CheckBox {
            text: qsTr("Enable MCP HTTP server")
            checked: settings.running
            onClicked: {
                if (checked) {
                    settings.running = editorHost.startMCPServer(portBox.value)
                    settings.failed = !settings.running
                    checked = settings.running
                } else {
                    editorHost.stopMCPServer()
                    settings.running = false
                    settings.failed = false
                }
            }
        }
        RowLayout {
            Label { text: qsTr("Port") }
            SpinBox {
                id: portBox
                from: 1024; to: 65535
                value: settings.port
                editable: true
                enabled: !settings.running
            }
        }
        Label {
            text: settings.failed ? qsTr("Failed to start on port %1").arg(portBox.value)
                : settings.running ? qsTr("Running on port %1").arg(portBox.value) : qsTr("Stopped")
        }
        Button { text: qsTr("Close"); Layout.alignment: Qt.AlignRight; onClicked: settings.close() }
    }
}
