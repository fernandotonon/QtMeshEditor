import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: header
    property bool showTools: true
    property Component workspaceTools: null
    readonly property bool editorActive: !!editorCommand && editorCommand.checked
    readonly property bool canvasActive: !!canvasCommand && canvasCommand.checked
    implicitHeight: 44
    color: colors.window
    SystemPalette { id: colors }

    Flickable {
        id: commands
        anchors.left: parent.left
        anchors.leftMargin: 6
        anchors.right: header.editorActive ? modes.left : divider.left
        anchors.rightMargin: 8
        height: parent.height
        clip: true
        contentWidth: tools.width
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds
        onContentWidthChanged: contentX = 0
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
        Row {
            id: tools
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Loader {
                sourceComponent: header.workspaceTools
                visible: !!item
            }
            Repeater {
                model: header.canvasActive ? workflowTools : header.editorActive && header.showTools ? transformTools : []
                delegate: EditorButton {
                    required property var modelData
                    command: modelData.command
                    imageUrl: modelData.image
                    submenu: modelData.submenu
                    width: modelData.separator ? 9 : implicitWidth
                    background: Rectangle {
                        radius: 4
                        color: parent.active ? colors.light
                            : parent.hovered ? Qt.alpha(colors.text, 0.12) : "transparent"
                        Rectangle {
                            anchors.centerIn: parent
                            width: 1
                            height: 19
                            color: colors.mid
                            visible: modelData.separator
                        }
                    }
                }
            }
        }
    }
    ModeBar {
        id: modes
        objectName: "editorModes"
        visible: header.editorActive
        anchors.centerIn: parent
        height: parent.height
    }
    Rectangle {
        id: divider
        anchors.right: workspace.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 1
        height: 24
        color: colors.mid
    }
    Row {
        id: workspace
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3
        Repeater {
            model: workspaceModules
            delegate: EditorButton {
                required property var modelData
                command: modelData.command
                accent: true
                width: 66
            }
        }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: colors.mid }
}
