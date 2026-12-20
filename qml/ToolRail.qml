import QtQuick
import QtQuick.Controls.Basic
import PropertiesPanel 1.0
import WelcomeScreen 1.0
import "qrc:/menus"

Rectangle {
    id: rail
    SystemPalette { id: colors }
    color: colors.window
    implicitWidth: 44

    Loader {
        id: brushLoader
        active: false
        source: "BrushSettings.qml"
    }
    onVisibleChanged: if (!visible && brushLoader.item) brushLoader.item.hide()
    Flickable {
        anchors { top: parent.top; bottom: account.top; left: parent.left; right: parent.right; margins: 3 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: tools.height
        contentWidth: width
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        Column {
            id: tools
            width: parent.width
            spacing: 3
            Repeater {
                model: railTools
                delegate: Column {
                    required property var modelData
                    width: tools.width
                    visible: !!modelData.command && modelData.command.visible
                    EditorButton {
                        command: modelData.command
                        width: parent.width
                        height: 34
                        railTool: true
                        imageUrl: enabled ? modelData.image : modelData.disabledImage
                        glyph: text.length === 1
                        submenu: modelData.submenu
                        iconSize: objectName === "modeObjectPrimitiveAction" ? 27 : 19
                    }
                    EditorButton {
                        visible: modelData.command?.objectName === "modeMaterialPaintBrushAction"
                        hint: qsTr("Brush settings")
                        onClicked: {
                            brushLoader.active = true
                            brushLoader.item.show()
                            brushLoader.item.raise()
                            brushLoader.item.requestActivate()
                        }
                        objectName: modelData.command?.objectName === "modeMaterialPaintBrushAction" ? "brushSettings" : ""
                        railTool: true
                        text: "•••"
                        compact: true
                        width: parent.width
                    }
                }
            }
            Item {
                width: tools.width
                height: 38
                visible: !!paintColors && paintColors.visible
                component Swatch: EditorButton {
                    property color swatch
                    width: 21
                    height: 21
                    background: Rectangle {
                        color: parent.swatch
                        border.color: parent.hovered ? colors.highlight : colors.mid
                        radius: 3
                    }
                }
                Swatch {
                    x: 14; y: 14
                    objectName: "paintBgSwatch"
                    swatch: EditModeController.vertexPaintBackgroundColor
                    command: chooseBackground
                    hint: qsTr("Background color")
                }
                Swatch {
                    objectName: "paintFgSwatch"
                    swatch: EditModeController.vertexPaintColor
                    command: chooseForeground
                    hint: qsTr("Foreground color")
                }
                EditorButton {
                    x: 21; width: 16; height: 14; compact: true; railTool: true
                    text: "⇄"; hint: qsTr("Swap colors")
                    onClicked: EditModeController.swapPaintColors()
                }
                EditorButton {
                    y: 21; width: 14; height: 16; compact: true; railTool: true
                    text: "◰"; hint: qsTr("Reset colors")
                    onClicked: EditModeController.resetPaintColors()
                }
            }
        }
    }
    EditorButton {
        id: account
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 6 }
        width: 34; height: 34
        onClicked: accountMenu.popup(0, -accountMenu.implicitHeight)
        ThemedMenu {
            id: accountMenu
            ThemedMenuItem { text: account.hint; enabled: false }
            ThemedMenuItem {
                visible: progressStats.statsAvailable
                height: visible ? implicitHeight : 0
                text: qsTr("Level %1 · %2 XP").arg(progressStats.level).arg(progressStats.xp)
                enabled: false
            }
            ThemedMenuSeparator {}
            ThemedMenuItem { text: qsTr("My Cloud Projects…"); onTriggered: editorHost.showCloudProjectsDialog() }
            ThemedMenuItem { text: uploadCommand.text; enabled: uploadCommand.enabled; onTriggered: uploadCommand.trigger() }
            ThemedMenuItem { text: feedbackCommand.text; onTriggered: feedbackCommand.trigger() }
            ThemedMenuSeparator {}
            ThemedMenuItem {
                text: account.signedIn ? qsTr("Sign out") : qsTr("Sign in to QtMesh Cloud")
                onTriggered: account.signedIn ? editorHost.signOutOfQtMeshCloud() : editorHost.signInToQtMeshCloud()
            }
        }
        objectName: "cloudAccountButton"
        readonly property bool signedIn: WelcomeScreenController.accountState === "signedIn"
        hint: signedIn ? WelcomeScreenController.accountName : qsTr("QtMesh ID")
        text: signedIn ? WelcomeScreenController.accountInitials : "ID"
        background: Rectangle {
            radius: width / 2
            color: account.hovered ? colors.mid : colors.base
            border.color: account.signedIn ? colors.highlight : colors.mid
            border.width: account.signedIn ? 2 : 1
        }
    }
}
