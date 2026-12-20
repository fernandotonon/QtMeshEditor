import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import WelcomeScreen 1.0

Window {
    id: about
    title: qsTr("About QtMesh Platform")
    required property string version
    required property string description
    flags: Qt.Dialog
    width: 530; height: 410
    minimumWidth: 470; minimumHeight: 390
    SystemPalette { id: colors }
    color: colors.window
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: about.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 22
        spacing: 12
        RowLayout {
            Image { source: "qrc:/icones/icone.ico"; sourceSize: Qt.size(52,52) }
            ColumnLayout {
                Label { text: "QtMesh Platform"; font.pixelSize: 23; font.bold: true }
                Label { text: qsTr("Version %1").arg(about.version) }
            }
        }
        Label { text: about.description; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Label { text: WelcomeScreenController.tagline; font.bold: true; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Label { text: WelcomeScreenController.platformsSummary; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Flow {
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: [["Website","website"], ["GitHub","github"], ["QtMesh Cloud","cloud"], ["Games","games"],
                        [qsTr("Report an issue"),"issues"], [qsTr("Contribute"),"contribute"], [qsTr("Sponsor"),"sponsor"]]
                delegate: Button {
                    required property var modelData
                    text: modelData[0]
                    onClicked: WelcomeScreenController.openEcosystemLink(modelData[1])
                }
            }
        }
        Item { Layout.fillHeight: true }
        Button { text: qsTr("Close"); Layout.alignment: Qt.AlignRight; onClicked: about.close() }
    }
}
