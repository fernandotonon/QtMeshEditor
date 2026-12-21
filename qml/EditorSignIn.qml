import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: prompt
    required property string userCode
    required property var copyAction
    required property var openAction
    property string statusText: qsTr("Waiting for approval…")
    property int choice: -1
    title: qsTr("Sign in with QtMesh ID")
    flags: Qt.Dialog
    SystemPalette { id: colors }
    color: colors.window
    width: 450
    minimumWidth: 380
    height: content.implicitHeight + 40
    minimumHeight: height
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: prompt.close() }
    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 20
        spacing: 16
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Enter this code on qtmesh.dev or open your browser to sign in. You can create a free account on the same page.")
        }
        RowLayout {
            TextField {
                Layout.fillWidth: true
                font.pixelSize: 20
                readOnly: true
                selectByMouse: true
                text: prompt.userCode
            }
            Button { text: qsTr("Copy Code"); onClicked: prompt.copyAction.trigger() }
        }
        Label { text: prompt.statusText }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button { text: qsTr("Cancel"); onClicked: prompt.close() }
            Button { text: qsTr("Open Browser"); highlighted: true; onClicked: prompt.openAction.trigger() }
        }
    }
}
