import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    SystemPalette { id: colors }
    color: colors.base
    property alias logDocument: log.textDocument
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 5
        spacing: 3
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            TextArea {
                id: log
                objectName: "consoleText"
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                font.family: fixedFamily
                font.pixelSize: 12
                color: colors.text
                background: null
                onContentHeightChanged: scroll.contentItem.contentY = Math.max(0, contentHeight - scroll.availableHeight)
            }
        }
        EditorButton {
            objectName: "clearConsole"
            Layout.alignment: Qt.AlignRight
            text: qsTr("Clear")
            enabled: log.length > 0
            accent: true
            onClicked: log.clear()
        }
    }
}
