import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PS1Runtime 1.0
import "qrc:/menus"

Rectangle {
    id: root
    SystemPalette { id: palette }
    color: palette.window
    property bool capturing: false
    property bool armed: false
    property bool hooks: false
    property string footer
    property string statusText: qsTr("Choose a BIOS and disc image to start.")
    readonly property int duration: seconds.value
    property var options: savedOptions
    function updateOption(name, value) {
        const settings = Object.assign({}, options)
        settings[name] = value
        options = settings
        session.configure(settings)
    }
    Shortcut { sequence: "C"; enabled: screen.activeFocus; onActivated: session.onCaptureFrame() }
    Shortcut { sequence: "Shift+C"; enabled: screen.activeFocus && !root.capturing; onActivated: session.onCaptureScene() }
    Shortcut { sequence: "V"; enabled: screen.activeFocus; onActivated: session.onDumpVram() }

    component Option: CheckBox {
        required property string key
        checked: root.options[key]
        onClicked: root.updateOption(key, checked)
    }
    component Filters: RowLayout {
        required property var proxy
        property bool inspector: false
        spacing: 2
        CheckBox { text: qsTr("Textured"); checked: true; onClicked: proxy.setShowTextured(checked) }
        CheckBox {
            text: qsTr("Colored")
            checked: true
            onClicked: if (inspector) proxy.setShowColored(checked); else proxy.setShowColoredOnly(checked)
        }
        CheckBox { text: qsTr("Instanced"); checked: true; onClicked: proxy.setShowInstanced(checked) }
        CheckBox {
            text: qsTr("Hide discarded")
            visible: inspector
            onClicked: proxy.setHideDiscarded(checked)
        }
        TextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Filter")
            onTextEdited: proxy.setSearchText(text)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6
        RowLayout {
            Button { text: qsTr("BIOS…"); onClicked: session.pickBios() }
            Button { text: qsTr("Open disc…"); onClicked: session.pickIso() }
            ThemedComboBox {
                Layout.preferredWidth: 155
                currentIndex: -1
                displayText: qsTr("Recent discs")
                model: recentDiscs
                enabled: count > 0
                onActivated: index => session.applyIsoPath(recentDiscs[index])
            }
            Button { text: qsTr("Reload"); onClicked: session.onReloadIso() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Start"); onClicked: session.onStart() }
            Button { text: qsTr("Pause"); onClicked: session.onPause() }
            Button { text: qsTr("Step"); onClicked: session.onStep() }
            Button { text: qsTr("Reset"); onClicked: session.onReset() }
            Button { text: qsTr("Stop"); onClicked: session.onStop() }
        }
        RowLayout {
            CheckBox { text: qsTr("Arm capture"); checked: root.armed; onClicked: session.arm(checked) }
            Button { text: qsTr("Frame (C)"); onClicked: session.onCaptureFrame() }
            SpinBox { id: seconds; from: 1; to: 60; value: savedSeconds; enabled: !root.capturing }
            Button { text: qsTr("Scene (Shift+C)"); enabled: !root.capturing; onClicked: session.onCaptureScene() }
            Button { text: qsTr("End capture"); enabled: root.armed || root.capturing; onClicked: session.onStopCapture() }
            Button { text: qsTr("Dump VRAM (V)"); onClicked: session.onDumpVram() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Clear meshes"); onClicked: session.onClearCapturedMeshes() }
        }
        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical
            SplitView {
                SplitView.fillHeight: true
                SplitView.minimumHeight: 180
                EmuViewport {
                    id: screen
                    objectName: "emulator"
                    focus: true
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 300
                }
                ScrollView {
                    SplitView.preferredWidth: 258
                    SplitView.minimumWidth: 215
                    clip: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width
                        spacing: 1
                        Button { text: qsTr("Keyboard mapping…"); onClicked: mapping.open() }
                        Option { key: "viewportIntegerScale"; text: qsTr("Integer scale") }
                        Option { key: "viewportSmoothFilter"; text: qsTr("Smooth filtering") }
                        Option { key: "viewportAspect43"; text: qsTr("4∶3 display") }
                        Label { text: qsTr("Capture settings"); font.bold: true; Layout.topMargin: 8 }
                        Option { key: "dedupeStrict"; text: qsTr("Strict deduplication") }
                        Option { key: "trackedGeometryOnly"; text: qsTr("Tracked only") }
                        Option { key: "cleanupWeldNormals"; text: qsTr("Smooth normals") }
                        Option { key: "cleanupRemoveZeroArea"; text: qsTr("Drop slivers") }
                        Option { key: "mergeSameObjectParts"; text: qsTr("Merge frames") }
                        Option { key: "captureRigidAnimation"; text: qsTr("Rigid animation") }
                        Label { text: qsTr("Normalize"); font.bold: true; Layout.topMargin: 8 }
                        RowLayout {
                            Label { text: qsTr("Scale") }
                            TextField {
                                Layout.fillWidth: true
                                text: root.options.scale.toString()
                                validator: DoubleValidator { bottom: 0.000001; top: 100000; locale: "C" }
                                onEditingFinished: if (acceptableInput) root.updateOption("scale", Number(text))
                            }
                        }
                        RowLayout {
                            Label { text: qsTr("Flip") }
                            Option { key: "flipX"; text: "X" }
                            Option { key: "flipY"; text: "Y" }
                            Option { key: "flipZ"; text: "Z" }
                        }
                        Option { text: qsTr("Perspective-correct UVs"); key: "perspective" }
                    }
                }
            }
            ColumnLayout {
                SplitView.preferredHeight: 252
                SplitView.minimumHeight: 110
                TabBar {
                    id: tabs
                    Layout.fillWidth: true
                    TabButton { text: qsTr("Geometry") }
                    TabButton { text: qsTr("Meshes") }
                    TabButton { text: qsTr("Textures") }
                    TabButton { text: qsTr("Materials") }
                    TabButton { text: qsTr("VRAM") }
                }
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: tabs.currentIndex
                    ColumnLayout {
                        Filters { proxy: geometryModel; inspector: true; Layout.fillWidth: true }
                        HorizontalHeaderView { syncView: table; Layout.fillWidth: true; clip: true }
                        TableView {
                            id: table
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: geometryModel
                            columnWidthProvider: column => column === 7 ? 220 : column === 9 ? 108 : 75
                            ScrollBar.vertical: ScrollBar {}
                            ScrollBar.horizontal: ScrollBar {}
                            delegate: ItemDelegate {
                                required property var model
                                required property int row
                                required property int column
                                text: String(model.display ?? "")
                                implicitHeight: 26
                                onClicked: {
                                    const data = session.rowInfo(row)
                                    if (column === 10) session.discardInspectorRow(data.id, !data.discarded)
                                    else session.highlightInspectorRow(data.id)
                                }
                                TapHandler {
                                    acceptedButtons: Qt.RightButton
                                    onTapped: { actions.dataRow = session.rowInfo(row); actions.popup() }
                                }
                            }
                            ThemedMenu {
                                id: actions
                                property var dataRow: ({})
                                ThemedMenuItem { text: qsTr("Highlight"); onTriggered: session.highlightInspectorRow(actions.dataRow.id) }
                                ThemedMenuItem {
                                    text: actions.dataRow.hidden ? qsTr("Show") : qsTr("Hide")
                                    onTriggered: session.setInspectorRowVisible(actions.dataRow.id, actions.dataRow.hidden)
                                }
                                ThemedMenuItem { text: qsTr("Promote to scene"); onTriggered: session.promoteInspectorRow(actions.dataRow.id) }
                                ThemedMenuItem {
                                    text: actions.dataRow.discarded ? qsTr("Restore") : qsTr("Discard")
                                    onTriggered: session.discardInspectorRow(actions.dataRow.id, !actions.dataRow.discarded)
                                }
                            }
                        }
                    }
                    Repeater {
                        model: assetModels
                        delegate: ColumnLayout {
                            id: page
                            required property var modelData
                            Filters { proxy: page.modelData; Layout.fillWidth: true }
                            GridView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: page.modelData
                                cellWidth: 150
                                cellHeight: 132
                                ScrollBar.vertical: ScrollBar {}
                                delegate: Column {
                                    id: tile
                                    required property string display
                                    required property string assetId
                                    required property int meshIndex
                                    required property string details
                                    required property string thumbnail
                                    width: 144
                                    height: 125
                                    Image { anchors.horizontalCenter: parent.horizontalCenter; source: tile.thumbnail; width: 96; height: 96 }
                                    Label { width: parent.width; text: tile.display; elide: Text.ElideMiddle }
                                    ToolTip.visible: hover.hovered
                                    ToolTip.text: details
                                    HoverHandler { id: hover }
                                    TapHandler {
                                        onDoubleTapped: if (tile.meshIndex >= 0) session.promoteUniqueMesh(tile.meshIndex, tile.assetId, -1)
                                    }
                                    DragHandler { id: drag; target: null; enabled: tile.meshIndex >= 0 }
                                    Drag.active: drag.active
                                    Drag.dragType: Drag.Automatic
                                    Drag.supportedActions: Qt.CopyAction
                                    Drag.mimeData: ({"application/x-ps1rip-mesh": tile.assetId,
                                                     "application/x-ps1rip-meshindex": tile.meshIndex.toString()})
                                }
                            }
                        }
                    }
                    ColumnLayout {
                        RowLayout {
                            ThemedComboBox {
                                id: mode
                                model: ["16-bit (RGB555)", "4bpp index", "8bpp index", "CLUT preview"]
                                onActivated: session.setVramMode(currentIndex)
                            }
                            Label { id: pixel }
                        }
                        ScrollView {
                            clip: true
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            VramView {
                                objectName: "vram"
                                width: 2048
                                height: 1024
                                onVisibleChanged: if (visible) session.setVramMode(mode.currentIndex)
                                HoverHandler {
                                    onPointChanged: pixel.text = session.pixelInfo(Math.floor(point.position.x / 2), Math.floor(point.position.y / 2))
                                }
                            }
                        }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: [root.statusText, root.hooks ? qsTr("Core hooks active") : "", root.footer].filter(Boolean).join(" · ")
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }
    Dialog {
        id: mapping
        title: qsTr("Keyboard mapping")
        modal: true
        anchors.centerIn: parent
        width: 380
        height: Math.min(600, root.height - 36)
        property int capture: -1
        property var rows
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: { capture = -1; rows = session.keys() }
        onAccepted: session.finishKeys(true)
        onRejected: session.finishKeys(false)
        ColumnLayout {
            anchors.fill: parent
            ListView {
                id: bindings
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: mapping.rows
                Keys.priority: Keys.BeforeItem
                Keys.onPressed: event => {
                    if (mapping.capture === -1) return
                    event.accepted = true
                    if (event.key !== Qt.Key_Escape) session.bindKey(mapping.capture, event.key)
                    mapping.capture = -1
                    mapping.rows = session.keys()
                }
                delegate: RowLayout {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    Label { text: modelData.name; Layout.fillWidth: true }
                    Button {
                        text: mapping.capture === index ? qsTr("Press a key…") : modelData.key
                        onClicked: { mapping.capture = index; bindings.forceActiveFocus() }
                    }
                }
            }
            Button {
                text: qsTr("Restore defaults")
                onClicked: { session.resetKeys(); mapping.capture = -1; mapping.rows = session.keys() }
            }
        }
    }
}
