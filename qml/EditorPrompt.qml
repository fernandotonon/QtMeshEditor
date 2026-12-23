import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: prompt
    objectName: "editorPrompt"
    required property string message
    required property var buttons
    property int choice: -1
    property url previewImage
    property bool consent: false
    onClosing: {
        if (consent) {
            if (choice === 0) progressStats.acceptConsent()
            else progressStats.declineConsent()
        }
    }
    flags: Qt.Dialog
    SystemPalette { id: colors }
    color: colors.window
    width: Math.max(420, actions.implicitWidth + 40)
    height: contents.implicitHeight + 40
    minimumWidth: 360
    minimumHeight: 130
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: prompt.close() }
    ColumnLayout {
        id: contents
        anchors.fill: parent
        anchors.margins: 20
        spacing: 18
        Image {
            visible: source.toString() !== "" && status === Image.Ready
            source: prompt.previewImage
            cache: false
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: 128
            Layout.preferredWidth: 210
            sourceSize: Qt.size(420, 256)
            fillMode: Image.PreserveAspectFit
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(body.implicitHeight, 350)
            contentWidth: availableWidth
            clip: true
            TextArea {
                id: body
                text: prompt.message
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                background: null
            }
        }
        RowLayout {
            id: actions
            Layout.alignment: Qt.AlignRight
            Repeater {
                model: prompt.buttons
                delegate: Button {
                    required property int index
                    required property string modelData
                    text: modelData
                    onClicked: { prompt.choice = index; prompt.close() }
                }
            }
        }
    }
}
