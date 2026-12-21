import QtQuick
import QtQuick.Controls
import QtQuick.Window
import PropertiesPanel 1.0
import AnimationControl 1.0
import "qrc:/menus"

// Floating inspector-styled context menu for bone hierarchy ops.
// Opened from the Skeleton Tools bone picker or a viewport bone right-click.
Window {
    id: boneMenu
    flags: Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
    color: "transparent"
    width: menuFrame.implicitWidth
    height: menuFrame.implicitHeight

    property bool closeOnDeactivate: false
    property bool boneConnectedSnapshot: false

    signal setParentRequested()
    signal detachRequested()
    signal splitRequested()
    signal connectToggleRequested()
    signal attachRequested()
    signal duplicateRequested()
    signal renameRequested()
    signal removeRequested()

    Timer {
        id: armCloseTimer
        interval: 200
        onTriggered: boneMenu.closeOnDeactivate = true
    }

    function openAt(globalX, globalY) {
        boneMenu.closeOnDeactivate = false
        boneMenu.boneConnectedSnapshot = SkeletonEditor.isSelectedBoneConnected()
        boneMenu.x = globalX
        boneMenu.y = globalY
        boneMenu.show()
        boneMenu.raise()
        boneMenu.requestActivate()
        armCloseTimer.restart()
    }

    function closeMenu() {
        armCloseTimer.stop()
        boneMenu.closeOnDeactivate = false
        boneMenu.close()
    }

    readonly property bool hasBone: AnimationControlController.selectedBone.length > 0

    PopupSurface {
        id: menuFrame
        implicitWidth: 210
        implicitHeight: menuCol.implicitHeight + 10

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 5

            component MenuRow: ThemedMenuItem {
                width: parent.width
                enabled: boneMenu.hasBone
                signal activated()
                onTriggered: {
                    activated()
                    boneMenu.closeMenu()
                }
            }

            MenuRow {
                text: "Set parent…"
                onActivated: boneMenu.setParentRequested()
            }
            MenuRow {
                text: "Detach"
                onActivated: boneMenu.detachRequested()
            }
            MenuRow {
                text: "Split…"
                onActivated: boneMenu.splitRequested()
            }
            MenuRow {
                text: boneMenu.boneConnectedSnapshot ? "Disconnect" : "Connect"
                onActivated: boneMenu.connectToggleRequested()
            }
            MenuRow {
                text: "Attach to entity…"
                onActivated: boneMenu.attachRequested()
            }

            ThemedMenuSeparator { width: parent.width }

            MenuRow {
                text: "Duplicate"
                onActivated: boneMenu.duplicateRequested()
            }
            MenuRow {
                text: "Rename…"
                onActivated: boneMenu.renameRequested()
            }
            MenuRow {
                text: "Remove…"
                danger: true
                onActivated: boneMenu.removeRequested()
            }
        }
    }

    // Click outside closes — armed after a short delay so the viewport
    // keeping focus on open doesn't dismiss the menu immediately.
    onActiveChanged: {
        if (!active && visible && boneMenu.closeOnDeactivate)
            Qt.callLater(boneMenu.closeMenu)
    }
}
