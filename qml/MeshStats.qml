import QtQuick

Rectangle {
    property alias stats: label.text
    width: label.implicitWidth + 20
    height: label.implicitHeight + 12
    color: "#85000000"
    radius: 4
    Text {
        id: label
        anchors.centerIn: parent
        textFormat: Text.PlainText
        color: "white"
        font.family: "monospace"
        font.pixelSize: 11
    }
}
