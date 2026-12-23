import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "qrc:/menus"

Rectangle {
    id: bar
    required property var viewport
    required property var views
    SystemPalette { id: colors }
    color: colors.window
    implicitHeight: 26
    component Tool: EditorButton {
        compact: true
        accent: true
        Layout.preferredWidth: 23
        visible: !!command
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 4
        spacing: 3
        Text {
            objectName: "viewportTitleLabel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            verticalAlignment: Text.AlignVCenter
            text: bar.viewport?.title ?? ""
            color: colors.windowText
            elide: Text.ElideRight
            font.pixelSize: 12
        }
        Tool { objectName: "viewportGrid"; command: gridCommand; text: "G" }
        Tool { objectName: "viewportNormals"; command: normalsCommand; text: "N" }
        Tool { objectName: "viewportInfo"; command: infoCommand; text: "I" }
        Tool { objectName: "viewportCube"; command: cubeCommand; text: "C" }
        Tool { objectName: "viewportLights"; command: lightsCommand; text: "L" }
        Tool {
            objectName: "viewportPreviewButton"
            text: "P"
            hint: qsTr("Material preview for this viewport")
            active: bar.viewport?.manualPreview ?? false
            onClicked: preview.popup(0, height)
            ThemedMenu {
                id: preview
                ThemedMenuItem {
                    text: qsTr("Follow global")
                    checkable: true
                    checked: !bar.viewport?.manualPreview
                    onTriggered: bar.viewport.setManualPreview(false)
                }
                ThemedMenuItem {
                    text: qsTr("Manual (this viewport only)")
                    checkable: true
                    checked: bar.viewport?.manualPreview ?? false
                    onTriggered: bar.viewport.setManualPreview(true)
                }
                Repeater {
                    model: bar.views.filter(view => view !== bar.viewport)
                    delegate: ThemedMenuItem {
                        required property var modelData
                        text: qsTr("Inherit from %1").arg(modelData?.title ?? "")
                        onTriggered: bar.viewport.inheritPreview(modelData)
                    }
                }
            }
        }
        Tool {
            objectName: "viewportCloseButton"
            visible: bar.views.length > 1
            text: "×"
            hint: qsTr("Close viewport")
            onClicked: bar.viewport.close()
        }
    }
}
