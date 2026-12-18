import QtQuick
import QtQuick.Controls.Basic

SplitView {
    id: grid
    required property var views
    required property bool stacked
    orientation: Qt.Vertical
    readonly property int columns: stacked && views.length === 2 ? 1 : 2
    SystemPalette { id: colors }
    component Divider: Rectangle {
        implicitWidth: 4
        implicitHeight: 4
        color: SplitHandle.hovered || SplitHandle.pressed ? colors.highlight : colors.mid
    }
    handle: Divider {}
    Repeater {
        model: Math.ceil(grid.views.length / grid.columns)
        delegate: SplitView {
            id: row
            required property int index
            readonly property int first: index * grid.columns
            SplitView.preferredHeight: grid.height / Math.ceil(grid.views.length / grid.columns)
            SplitView.minimumHeight: 90
            handle: Divider {}
            Repeater {
                model: Math.min(grid.columns, Math.max(0, grid.views.length - row.first))
                delegate: Item {
                    id: cell
                    required property int index
                    readonly property var viewport: grid.views[row.first + index]
                    SplitView.preferredWidth: row.width / 2
                    SplitView.minimumWidth: 125
                    ViewportBar {
                        id: bar
                        objectName: "viewportBar"
                        anchors { top: parent.top; left: parent.left; right: parent.right }
                        viewport: cell.viewport
                        views: grid.views
                    }
                    Item {
                        objectName: "ogreSurface"
                        anchors { top: bar.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
                        property var owner: cell.viewport
                        onOwnerChanged: if (owner) owner.placeIn(this)
                        Component.onCompleted: if (owner) owner.placeIn(this)
                    }
                }
            }
        }
    }
}
