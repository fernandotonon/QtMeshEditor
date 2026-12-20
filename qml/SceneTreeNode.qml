import QtQuick
import QtQuick.Controls
import PropertiesPanel 1.0
import "qrc:/menus"
import ThemeManager 1.0

Column {
    id: treeNode
    SystemPalette { id: treeColors }

    property var nodeIndex
    property var treeModel: null
    property int indentLevel: 0

    property bool expanded: false  // All nodes start collapsed to avoid loading full subtree
    property int childCount: treeModel ? treeModel.rowCount(nodeIndex) : 0
    property bool hasChildren: childCount > 0
    property string nodeName: treeModel ? (treeModel.data(nodeIndex) || "") : ""
    property bool selected: false
    // Only Node-type items are draggable (not entities/submeshes)
    property bool isNodeType: treeModel ? (treeModel.data(nodeIndex, 259) === "Node"
                                           || treeModel.data(nodeIndex, 259) === "Group"
                                           || treeModel.data(nodeIndex, 259) === "Light") : false
    property bool isLightType: treeModel ? (treeModel.data(nodeIndex, 259) === "Light") : false
    property bool renaming: false
    // SceneOps (#623)
    property bool isSubmeshType: typeLabel() === "Submesh"
    property bool isMeshType: typeLabel() === "Mesh"
    property bool subVisible: treeModel && isSubmeshType
                              ? treeModel.isSubMeshVisible(nodeIndex.row, treeModel.parent(nodeIndex)) : true
    // "<entity>|<submesh row>" for a submesh, "<entity>" for a mesh (drag payload)
    function entityNameOfRow() {
        if (!treeModel) return ""
        if (isMeshType) return nodeName
        if (isSubmeshType) return treeModel.data(treeModel.parent(nodeIndex)) || ""
        return ""
    }

    width: parent ? parent.width : 200

    Component.onCompleted: refreshSelected()

    function refreshSelected() {
        if (treeModel && nodeIndex)
            selected = treeModel.isSelected(nodeIndex.row, treeModel.parent(nodeIndex))
    }

    function typeLabel() {
        return treeModel ? (treeModel.data(nodeIndex, 259) || "") : ""
    }

    function impactBadgeText() {
        switch (typeLabel()) {
        case "Node":
        case "Group":
            return "PLACEMENT"
        case "Light":
            return "LIGHT"
        case "Mesh":
            return "MESH DATA"
        case "Submesh":
            return "SUBMESH"
        default:
            return ""
        }
    }

    function impactBadgeColor() {
        switch (typeLabel()) {
        case "Node":
        case "Group":
            return "#6ca0dc"
        case "Light":
            return "#6cdc6c"
        case "Mesh":
            return "#55b65a"
        case "Submesh":
            return "#c9b64f"
        default:
            return PropertiesPanelController.borderColor
        }
    }

    Connections {
        target: treeModel
        function onSelectionUpdated() { treeNode.refreshSelected() }
        function onDataChanged(topLeft, bottomRight, roles) {
            // Only visibility changes matter; selection-only updates fire while
            // the tree may still hold pre-rebuild items.
            if (roles && roles.indexOf(Qt.UserRole + 6) < 0) return
            if (treeNode.isSubmeshType && treeNode.treeModel)
                treeNode.subVisible = treeNode.treeModel.isSubMeshVisible(
                    treeNode.nodeIndex.row, treeNode.treeModel.parent(treeNode.nodeIndex))
        }
    }

    // Row for this node
    Rectangle {
        id: nodeRow
        width: treeNode.width
        height: 22
        color: treeNode.selected
               ? PropertiesPanelController.highlightColor
               : (rowMouse.containsMouse ? Qt.lighter(PropertiesPanelController.panelColor, 1.15)
                                         : "transparent")

        // Full-row mouse area for selection
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true

            acceptedButtons: Qt.LeftButton | Qt.RightButton

            onClicked: function(mouse) {
                if (mouse.button === Qt.RightButton) {
                    if (treeNode.isLightType)
                        lightContextMenu.popup()
                    else if (treeNode.isSubmeshType) {
                        // Right-click keeps an existing multi-selection (Join needs it).
                        if (!treeNode.selected)
                            treeModel.selectItem(nodeIndex.row, treeModel.parent(nodeIndex), false)
                        subMeshMenu.popup()
                    } else if (treeNode.isMeshType)
                        meshMenu.popup()
                    return
                }
                if (treeModel) {
                    var multiSelect = (mouse.modifiers & Qt.ControlModifier) ||
                                      (mouse.modifiers & Qt.ShiftModifier)
                    treeModel.selectItem(nodeIndex.row, treeModel.parent(nodeIndex), multiSelect)
                }
            }

            onDoubleClicked: function(mouse) {
                if (treeNode.isLightType)
                    treeNode.renaming = true
            }

        }

        // Drag a submesh onto another mesh to move it; drag a mesh onto a node
        // to move the mesh there (SceneOps #625 / #629).
        DragHandler {
            id: opsDragHandler
            target: null
            enabled: treeNode.isSubmeshType || treeNode.isMeshType
            onActiveChanged: {
                if (active) {
                    nodeRow.Drag.mimeData = {
                        "text/plain": treeNode.isSubmeshType
                            ? ("submesh|" + treeNode.entityNameOfRow() + "|" + treeNode.nodeIndex.row)
                            : ("mesh|" + treeNode.nodeName)
                    }
                    nodeRow.Drag.startDrag(Qt.MoveAction)
                }
            }
        }
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction

        DropArea {
            anchors.fill: parent
            enabled: treeNode.isMeshType || treeNode.isNodeType
            onDropped: function(drop) {
                var parts = (drop.text || "").split("|")
                if (!treeModel || parts.length < 2) return
                if (parts[0] === "submesh" && treeNode.isMeshType) {
                    treeModel.moveSubMeshByEntity(parts[1], parseInt(parts[2]), treeNode.nodeName)
                } else if (parts[0] === "mesh" && treeNode.isNodeType) {
                    if (!treeModel.moveEntity(parts[1], treeNode.nodeName, true))
                        treeModel.moveEntity(parts[1], treeNode.nodeName, false)
                }
                drop.accept()
            }
        }

        Row {
            id: treeRowContent
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 4 + indentLevel * 16
            spacing: 4
            z: 10  // Above drop areas

            // Expand/collapse chevron button
            Item {
                width: 14
                height: 22

                Text {
                    visible: treeNode.hasChildren
                    anchors.centerIn: parent
                    text: treeNode.expanded ? "\u25BC" : "\u25B6"
                    color: treeNode.selected ? "white" : PropertiesPanelController.textColor
                    font.pixelSize: 8
                }

                MouseArea {
                    anchors.fill: parent
                    visible: treeNode.hasChildren
                    z: 10  // Above rowMouse
                    onClicked: treeNode.expanded = !treeNode.expanded
                }
            }

            // Per-submesh visibility toggle (SceneOps #624)
            Item {
                visible: treeNode.isSubmeshType
                width: visible ? 16 : 0
                height: 22
                Text {
                    anchors.centerIn: parent
                    text: treeNode.subVisible ? "\uD83D\uDC41" : "\u2715"
                    opacity: treeNode.subVisible ? 1.0 : 0.55
                    font.pixelSize: 11
                    color: treeNode.selected ? "white" : PropertiesPanelController.textColor
                }
                MouseArea {
                    anchors.fill: parent
                    z: 20
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.text: treeNode.subVisible ? qsTr("Hide submesh") : qsTr("Show submesh")
                    hoverEnabled: true
                    onClicked: treeModel.setSubMeshVisible(nodeIndex.row, treeModel.parent(nodeIndex),
                                                           !treeNode.subVisible)
                }
            }

            // Icon based on type
            Text {
                text: {
                    if (!treeModel) return ""
                    var t = treeModel.data(nodeIndex, 259)
                    switch(t) {
                    case "Node":    return "\u25A0"
                    case "Light":   return "\u2600"
                    case "Mesh":    return "\u25C6"
                    case "Submesh": return "\u25CB"
                    default:        return "\u25A1"
                    }
                }
                color: {
                    if (treeNode.selected) return "white"
                    if (!treeModel) return PropertiesPanelController.textColor
                    var t = treeModel.data(nodeIndex, 259)
                    switch(t) {
                    case "Node":    return "#6ca0dc"
                    case "Light":   return "#6cdc6c"
                    case "Mesh":    return "#6cdc6c"
                    case "Submesh": return "#dcdc6c"
                    default:        return PropertiesPanelController.textColor
                    }
                }
                font.pixelSize: 10
                anchors.verticalCenter: parent.verticalCenter
            }

            // Name + type label
            Text {
                id: nameLabel
                visible: !treeNode.renaming
                text: {
                    if (!treeModel) return ""
                    var n = treeNode.nodeName
                    var t = treeModel.data(nodeIndex, 259)
                    return n + (t ? " (" + t + ")" : "")
                }
                color: treeNode.selected ? "white" : PropertiesPanelController.textColor
                font.pixelSize: 11
                elide: Text.ElideRight
                width: Math.max(40, treeNode.width - treeRowContent.anchors.leftMargin
                                - 14 - 10 - 4
                                - (treeNode.impactBadgeText() !== "" ? badgeText.implicitWidth + 12 : 0)
                                - (matSelector.visible ? matSelector.width + 4 : 0)
                                - (treeNode.isNodeType ? 26 : 0)
                                - (treeNode.isSubmeshType ? 20 : 0)
                                - 8)
                anchors.verticalCenter: parent.verticalCenter
            }

            TextInput {
                id: renameInput
                visible: treeNode.renaming
                text: treeNode.nodeName
                color: PropertiesPanelController.textColor
                font.pixelSize: 11
                selectByMouse: true
                width: nameLabel.width
                anchors.verticalCenter: parent.verticalCenter
                onVisibleChanged: if (visible) { selectAll(); forceActiveFocus() }
                onEditingFinished: {
                    var trimmed = text.trim()
                    if (trimmed.length > 0 && trimmed !== treeNode.nodeName)
                        PropertiesPanelController.renameSceneTreeLight(treeNode.nodeName, trimmed)
                    treeNode.renaming = false
                }
                Keys.onEscapePressed: treeNode.renaming = false
            }

            Rectangle {
                visible: treeNode.impactBadgeText() !== ""
                width: visible ? badgeText.implicitWidth + 8 : 0
                height: 16
                radius: 3
                color: treeNode.selected ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0)
                border.color: treeNode.selected ? "white" : treeNode.impactBadgeColor()
                border.width: 1
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: treeNode.impactBadgeText()
                    color: treeNode.selected ? "white" : treeNode.impactBadgeColor()
                    font.pixelSize: 8
                    font.bold: true
                }
            }

            // Material selector (typeahead combo for submeshes)
            Item {
                id: matSelector
                visible: treeModel ? treeModel.data(nodeIndex, 259) === "Submesh" : false
                width: visible ? Math.max(90, matLabel.implicitWidth + 20) : 0
                height: 18
                anchors.verticalCenter: parent.verticalCenter

                property string currentMat: treeModel ? (treeModel.materialName(nodeIndex.row, treeModel.parent(nodeIndex)) || "") : ""
                property bool dropdownOpen: false

                // Display label (click to open dropdown)
                Text {
                    id: matLabel
                    anchors.verticalCenter: parent.verticalCenter
                    text: "[" + matSelector.currentMat + "]"
                    color: treeNode.selected ? Qt.lighter(PropertiesPanelController.highlightColor, 1.5)
                                             : PropertiesPanelController.highlightColor
                    font.pixelSize: 10
                    font.italic: true

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -2
                        z: 10
                        onClicked: {
                            matSelector.dropdownOpen = !matSelector.dropdownOpen
                            if (matSelector.dropdownOpen) {
                                // Fetch the current list lazily, on open, so we
                                // don't fan out availableMaterials() across every
                                // node when materialsChanged fires.
                                if (treeModel)
                                    matFilter.allMaterials = treeModel.availableMaterials()
                                matFilter.text = ""
                                matFilter.forceActiveFocus()
                            }
                        }
                    }
                }
            }

            Item {
                width: treeNode.isNodeType ? 22 : 0
                height: 22
                visible: treeNode.isNodeType
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    anchors.centerIn: parent
                    text: "\uD83D\uDDD1"
                    font.pixelSize: 12
                    color: treeNode.selected ? "white" : PropertiesPanelController.textColor
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    z: 20
                    onClicked: {
                        if (treeNode.isLightType)
                            LightsController.deleteLightByName(treeNode.nodeName)
                        else
                            PropertiesPanelController.deleteSceneTreeNode(treeNode.nodeName)
                    }
                }
            }
        }
    }

    // ---- SceneOps menus (#623) ------------------------------------------------
    ThemedMenu {
        id: subMeshMenu
        onAboutToShow: joinMenuItem.enabled = treeModel ? treeModel.joinableSelectedSubMeshCount() >= 2 : false
        ThemedMenuItem {
            text: treeNode.subVisible ? qsTr("Hide") : qsTr("Show")
            onTriggered: treeModel.setSubMeshVisible(nodeIndex.row, treeModel.parent(nodeIndex),
                                                     !treeNode.subVisible)
        }
        ThemedMenu {
            id: moveToMeshMenu
            title: qsTr("Move to mesh")
            onAboutToShow: moveToMeshInst.model = treeModel.otherMeshNames(
                               nodeIndex.row, treeModel.parent(nodeIndex))
            ThemedMenuItem {
                text: qsTr("No other meshes available")
                enabled: false
                visible: moveToMeshInst.count === 0
                height: visible ? implicitHeight : 0
            }
            Instantiator {
                id: moveToMeshInst
                model: []
                delegate: ThemedMenuItem {
                    text: modelData
                    onTriggered: treeModel.moveSubMesh(treeNode.nodeIndex.row,
                                                       treeModel.parent(treeNode.nodeIndex), modelData)
                }
                onObjectAdded: function(i, o) { moveToMeshMenu.insertItem(i, o) }
                onObjectRemoved: function(i, o) { moveToMeshMenu.removeItem(o) }
            }
        }
        ThemedMenuItem {
            id: joinMenuItem
            text: qsTr("Join selected submeshes (Ctrl+click to select several)")
            enabled: false
            onTriggered: treeModel.joinSelectedSubMeshes("")
        }
        ThemedMenu {
            title: qsTr("Split")
            ThemedMenuItem {
                text: qsTr("By connected component")
                onTriggered: treeModel.splitSubMesh(nodeIndex.row, treeModel.parent(nodeIndex), "component")
            }
            ThemedMenuItem {
                text: qsTr("By material")
                onTriggered: treeModel.splitSubMesh(nodeIndex.row, treeModel.parent(nodeIndex), "material")
            }
            ThemedMenuItem {
                text: qsTr("By selected faces (Edit Mode)")
                onTriggered: treeModel.splitSubMesh(nodeIndex.row, treeModel.parent(nodeIndex), "selection")
            }
        }
        MenuSeparator {
            contentItem: Rectangle {
                implicitHeight: 1
                color: ThemeManager.borderColor
            }
        }
        ThemedMenuItem {
            text: qsTr("Remove submesh")
            onTriggered: treeModel.removeSubMesh(nodeIndex.row, treeModel.parent(nodeIndex))
        }
    }

    ThemedMenu {
        id: meshMenu
        ThemedMenu {
            id: moveKeepWorldMenu
            title: qsTr("Move to node (keep world position)")
            onAboutToShow: keepWorldInst.model = treeModel.moveTargetNodeNames(treeNode.nodeName)
            ThemedMenuItem {
                text: qsTr("No other nodes available")
                enabled: false
                visible: keepWorldInst.count === 0
                height: visible ? implicitHeight : 0
            }
            Instantiator {
                id: keepWorldInst
                model: []
                delegate: ThemedMenuItem {
                    text: modelData
                    onTriggered: treeModel.moveEntity(treeNode.nodeName, modelData, true)
                }
                onObjectAdded: function(i, o) { moveKeepWorldMenu.insertItem(i, o) }
                onObjectRemoved: function(i, o) { moveKeepWorldMenu.removeItem(o) }
            }
        }
        ThemedMenu {
            id: moveKeepLocalMenu
            title: qsTr("Move to node (keep local, follows node)")
            onAboutToShow: keepLocalInst.model = treeModel.moveTargetNodeNames(treeNode.nodeName)
            ThemedMenuItem {
                text: qsTr("No other nodes available")
                enabled: false
                visible: keepLocalInst.count === 0
                height: visible ? implicitHeight : 0
            }
            Instantiator {
                id: keepLocalInst
                model: []
                delegate: ThemedMenuItem {
                    text: modelData
                    onTriggered: treeModel.moveEntity(treeNode.nodeName, modelData, false)
                }
                onObjectAdded: function(i, o) { moveKeepLocalMenu.insertItem(i, o) }
                onObjectRemoved: function(i, o) { moveKeepLocalMenu.removeItem(o) }
            }
        }
    }

    ThemedMenu {
        id: lightContextMenu

        ThemedMenuItem {
            text: qsTr("Rename")
            onTriggered: treeNode.renaming = true
        }
        ThemedMenuItem {
            text: qsTr("Duplicate")
            onTriggered: LightsController.duplicateLightByName(treeNode.nodeName)
        }
        ThemedMenuItem {
            text: qsTr("Delete")
            onTriggered: LightsController.deleteLightByName(treeNode.nodeName)
        }
    }

    // Material typeahead dropdown (outside Row to avoid clipping)
    Popup {
        id: matDropdown
        visible: matSelector.dropdownOpen
        x: 4 + indentLevel * 16
        y: 22
        width: Math.min(treeNode.width - x, 220)
        height: Math.min(matFilteredList.contentHeight + 30, 160)
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onClosed: matSelector.dropdownOpen = false

        background: Rectangle {
            color: PropertiesPanelController.inputColor
            border.color: PropertiesPanelController.borderColor
            border.width: 1
            radius: 3
        }

        Column {
            anchors.fill: parent
            spacing: 0

            // Filter input
            Rectangle {
                width: parent.width
                height: 24
                color: PropertiesPanelController.panelColor
                border.color: PropertiesPanelController.borderColor
                border.width: 1
                radius: 3

                TextInput {
                    id: matFilter
                    anchors.fill: parent
                    anchors.margins: 4
                    color: PropertiesPanelController.textColor
                    font.pixelSize: 11
                    clip: true
                    verticalAlignment: TextInput.AlignVCenter

                    property var allMaterials: treeModel ? treeModel.availableMaterials() : []
                    // Re-fetch the material list whenever it may have changed
                    // (model load / node + entity created / selection change),
                    // so the dropdown always offers an up-to-date set.
                    Connections {
                        target: treeModel
                        ignoreUnknownSignals: true
                        function onMaterialsChanged() {
                            // Only the open submesh dropdown needs a fresh list;
                            // refetching on every node would fan out one signal
                            // into one availableMaterials() call per tree node
                            // and stall large scenes. Closed dropdowns re-fetch
                            // lazily when opened (matSelector click handler).
                            if (!treeModel || !matSelector.visible || !matSelector.dropdownOpen)
                                return
                            matFilter.allMaterials = treeModel.availableMaterials()
                        }
                    }
                    property var filtered: {
                        var query = text.toLowerCase()
                        if (query.length === 0) return allMaterials
                        var result = []
                        for (var i = 0; i < allMaterials.length; i++) {
                            if (allMaterials[i].toLowerCase().indexOf(query) >= 0)
                                result.push(allMaterials[i])
                        }
                        return result
                    }

                    Keys.onEscapePressed: matSelector.dropdownOpen = false
                    Keys.onReturnPressed: {
                        if (filtered.length > 0) {
                            treeModel.setMaterial(nodeIndex.row, treeModel.parent(nodeIndex), filtered[0])
                            matSelector.currentMat = filtered[0]
                            matSelector.dropdownOpen = false
                        }
                    }
                }

                Text {
                    anchors.fill: parent
                    anchors.margins: 4
                    text: "Type to filter..."
                    color: PropertiesPanelController.borderColor
                    font.pixelSize: 11
                    font.italic: true
                    visible: matFilter.text.length === 0 && !matFilter.activeFocus
                    verticalAlignment: Text.AlignVCenter
                }
            }

            // Material list
            ListView {
                id: matFilteredList
                width: parent.width
                height: parent.height - 24
                model: matFilter.filtered
                clip: true

                delegate: Rectangle {
                    width: matFilteredList.width
                    height: 28
                    color: matDelegateMouse.containsMouse ? treeColors.light : treeColors.base
                    border.color: matDelegateMouse.containsMouse ? treeColors.accent : "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData
                        width: parent.width - 12
                        color: treeColors.text
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: matDelegateMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            treeModel.setMaterial(nodeIndex.row, treeModel.parent(nodeIndex), modelData)
                            matSelector.currentMat = modelData
                            matSelector.dropdownOpen = false
                        }
                    }
                }
            }
        }
    }

    // Children (using Loader to break recursion)
    Loader {
        active: treeNode.expanded && treeNode.hasChildren
        visible: active
        width: treeNode.width

        sourceComponent: Component {
            Column {
                width: treeNode.width

                Repeater {
                    model: treeNode.childCount

                    Loader {
                        width: treeNode.width
                        source: "qrc:/PropertiesPanel/SceneTreeNode.qml"
                        asynchronous: false
                        onLoaded: {
                            item.nodeIndex = treeModel.index(index, 0, treeNode.nodeIndex)
                            item.treeModel = treeNode.treeModel
                            item.indentLevel = treeNode.indentLevel + 1
                            item.width = Qt.binding(function() { return treeNode.width })
                            if (item.refreshSelected)
                                item.refreshSelected()
                        }
                    }
                }
            }
        }
    }
}
