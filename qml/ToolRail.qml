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

    // Portal popup shared by the tools with settings (paint brush, sculpt brush): a top-level popup window next
    // to the tool icon, opened from its corner arrow / right click. Content is loaded lazily and kept.
    Popup {
        id: portalPopup
        objectName: "brushPortalPopup"
        property Item anchorItem
        property string kind
        popupType: Popup.Window
        parent: anchorItem
        // A tool can hide while the rail stays visible: do not leave the settings floating without their anchor.
        Connections {
            target: portalPopup.anchorItem
            function onVisibleChanged() { if (portalPopup.anchorItem && !portalPopup.anchorItem.visible) portalPopup.close() }
        }
        x: anchorItem ? anchorItem.width + 6 : 0
        y: 0
        width: kind === "paint" ? 346 : 330
        height: Math.min(kind === "paint" ? 680 : sculptBody.implicitHeight + 20, Screen.desktopAvailableHeight - 80)
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        // A popup window does not inherit the app's dark palette: pass it down so labels, fields and checkboxes
        // are legible (they came out black on dark).
        palette {
            window: colors.window; windowText: colors.windowText
            base: colors.base; text: colors.text
            button: colors.button; buttonText: colors.buttonText
            highlight: colors.highlight; highlightedText: colors.highlightedText
            light: colors.light; mid: colors.mid; dark: colors.dark
            placeholderText: Qt.rgba(colors.text.r, colors.text.g, colors.text.b, 0.5)
            toolTipBase: colors.toolTipBase; toolTipText: colors.toolTipText
        }
        background: Rectangle { color: colors.window; border.color: colors.mid; radius: 6 }
        contentItem: Item {
            Loader {
                id: paintBody
                anchors.fill: parent
                active: portalPopup.kind === "paint"
                source: "BrushSettings.qml"
            }
            Loader {
                id: sculptBody
                width: parent.width
                active: portalPopup.kind === "sculpt"
                source: "qrc:/AnimationControl/DccToolSection.qml"
                onLoaded: item.tool = "sculpt"
            }
        }
        function show(item, what) {
            anchorItem = item
            kind = what
            open()
        }
    }
    onVisibleChanged: if (!visible) portalPopup.close()
    Flickable {
        anchors { top: parent.top; bottom: account.top; left: parent.left; right: parent.right; margins: 3 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: tools.height
        contentWidth: width
        // Only take pointer events when there is something to scroll: the invisible bar used to swallow clicks on the
        // right third of every tool button (including the portal arrow).
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; enabled: size < 1.0 }
        Column {
            id: tools
            width: parent.width
            spacing: 3
            Repeater {
                model: railTools
                delegate: Item {
                    required property var modelData
                    width: tools.width
                    height: visible ? 34 : 0
                    visible: !!modelData.command && modelData.command.visible
                    EditorButton {
                        id: toolButton
                        anchors.fill: parent
                        command: modelData.command
                        railTool: true
                        imageUrl: enabled ? modelData.image : modelData.disabledImage
                        glyph: text.length === 1
                        submenu: modelData.submenu
                        portal: objectName === "modeMaterialPaintBrushAction" || objectName === "modeEditSculptAction"
                        onPortalRequested: portalPopup.show(toolButton, objectName === "modeEditSculptAction" ? "sculpt" : "paint")
                        iconSize: objectName === "modeObjectPrimitiveAction" ? 27 : 19
                    }
                    // The corner arrow is a SIBLING of the button (a child never got the click: the button owns its pointer).
                    MouseArea {
                        visible: toolButton.portal
                        z: 10
                        anchors { right: parent.right; bottom: parent.bottom }
                        width: 18; height: 18
                        cursorShape: Qt.PointingHandCursor
                        onClicked: toolButton.portalRequested()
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
            ThemedMenuItem { text: qsTr("Asset Library…"); onTriggered: editorHost.showMarketplaceDialog() }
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
