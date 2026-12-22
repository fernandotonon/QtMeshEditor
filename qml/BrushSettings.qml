import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import PropertiesPanel 1.0

// Brush portal: the content of the popup that opens from the paint tool's ▾ in the tool rail (3.x layout:
// compact grouped sections, labelled sliders, segmented toggles). Hosted by ToolRail.qml.
Item {
    id: panel
    objectName: "brushSettingsWindow"
    implicitWidth: 330
    implicitHeight: 660
    SystemPalette { id: colors }
    readonly property var paint: TexturePaintController
    readonly property var edit: EditModeController
    readonly property bool texture: paint.paintTarget === 0
    readonly property bool tiling: paint.footprintType === 3
    readonly property string asset: tiling ? paint.activeTilingName : paint.activeStampName
    property string error
    property int paletteRevision: 0
    Connections {
        target: panel.paint
        function onPaletteChanged() { panel.paletteRevision++ }
    }

    function check(result) {
        error = result ? "" : qsTr("Could not complete the operation. Check the name or file and try again.")
        return !!result
    }
    function loadAsset(url) {
        const file = brushHost.localBrushFile(url)
        const name = tiling ? paint.importTilingAsset(file) : paint.importStampAsset(file)
        if (!check(name)) return
        if (tiling) paint.activeTilingName = name
        else paint.activeStampName = name
    }
    Dialogs.FileDialog {
        id: files
        property string purpose
        nameFilters: purpose === "asset" ? [qsTr("Images (*.png *.jpg *.jpeg *.bmp *.tga *.webp)")]
                                       : [qsTr("Brush preset (*.json)")]
        fileMode: purpose === "save" ? Dialogs.FileDialog.SaveFile : Dialogs.FileDialog.OpenFile
        defaultSuffix: purpose === "save" ? "json" : ""
        onAccepted: {
            const path = brushHost.localBrushFile(selectedFile)
            if (purpose === "asset") panel.loadAsset(selectedFile)
            else if (purpose === "save") panel.check(panel.paint.exportBrushPreset(presets.currentText, path))
            else {
                const name = panel.paint.importBrushPreset(path)
                if (panel.check(name)) presets.refresh(name)
            }
        }
    }
    Dialog {
        id: confirm
        anchors.centerIn: parent
        modal: true
        popupType: Popup.Window
        property bool preset
        title: qsTr("Delete %1?").arg(preset ? presets.currentText : panel.asset)
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: {
            if (preset) {
                panel.check(panel.paint.deleteBrushPreset(presets.currentText))
                presets.refresh("")
            } else panel.check(panel.tiling ? panel.paint.deleteCustomTiling(panel.asset)
                                           : panel.paint.deleteCustomStamp(panel.asset))
        }
    }

    component Adjust: ColumnLayout {
        required property string label
        required property string field
        property var controller: panel.paint
        property real from: 0
        property real to: 1
        Layout.fillWidth: true
        spacing: 0
        Label {
            font.pixelSize: 11
            text: parent.label + ": " + Math.round(slider.value * (parent.to > 10 ? 1 : 100)) + (parent.to > 10 ? "\u00b0" : "%")
        }
        Slider {
            id: slider
            Layout.fillWidth: true
            implicitHeight: 20
            from: parent.from
            to: parent.to
            value: parent.controller[parent.field]
            onMoved: parent.controller[parent.field] = value
            Accessible.name: parent.label
        }
    }
    // Segmented toggle row (the 3.x checkable buttons).
    component Seg: RowLayout {
        id: seg
        property var options: []
        property int current: 0
        signal picked(int index)
        Layout.fillWidth: true
        spacing: 3
        Repeater {
            model: seg.options
            delegate: Button {
                required property string modelData
                required property int index
                Layout.fillWidth: true
                implicitHeight: 22
                text: modelData
                font.pixelSize: 11
                onClicked: seg.picked(index)
                background: Rectangle {
                    radius: 3
                    color: seg.current === index ? colors.highlight : parent.hovered ? colors.light : colors.button
                    border.color: seg.current === index ? Qt.lighter(colors.highlight, 1.3) : colors.mid
                }
                contentItem: Text {
                    text: parent.text; font: parent.font
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    color: seg.current === index ? colors.highlightedText : colors.buttonText
                }
            }
        }
    }
    component Rule: Rectangle { Layout.fillWidth: true; Layout.topMargin: 4; Layout.bottomMargin: 2; implicitHeight: 1; color: colors.mid }
    component Section: Label {
        font.bold: true
        font.pixelSize: 11
        Layout.topMargin: 2
        Layout.fillWidth: true
    }
    component Small: Button { implicitHeight: 22; font.pixelSize: 11 }
    component Swatches: Flow {
        required property var values
        Layout.fillWidth: true
        spacing: 4
        Repeater {
            model: parent.values
            delegate: Rectangle {
                required property string modelData
                width: 24; height: 24; radius: 3
                color: modelData
                border.color: colors.mid
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: event => panel.paint.applyPaletteColor(parent.modelData, event.button === Qt.RightButton)
                }
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        Label {
            visible: panel.error.length > 0
            text: panel.error
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        ScrollView {
            id: scroll
            clip: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ColumnLayout {
                width: scroll.availableWidth - 12
                spacing: 4

                // ---- Brush: size / strength / falloff / edge
                Adjust { label: qsTr("Radius"); field: "vertexPaintRadius"; controller: panel.edit; from: 0.001; to: 2 }
                Adjust { label: qsTr("Strength"); field: "vertexPaintStrength"; controller: panel.edit }
                Adjust { label: qsTr("Falloff"); field: "vertexPaintFalloff"; controller: panel.edit }
                RowLayout {
                    visible: !panel.texture || panel.paint.footprintType < 2
                    Layout.fillWidth: true
                    Label { text: qsTr("Edge:"); font.pixelSize: 11 }
                    Seg {
                        options: [qsTr("Round"), qsTr("Square")]
                        current: panel.edit.vertexPaintShape
                        onPicked: i => {
                            panel.edit.vertexPaintShape = i
                            if (panel.texture) panel.paint.footprintType = i   // keep the texture dab shape in step (0 round, 1 square)
                        }
                    }
                }
                Rule {}

                // ---- Colour source
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Color:"); font.pixelSize: 11 }
                    Seg {
                        options: [qsTr("Solid"), qsTr("Gradient")]
                        current: panel.paint.colorSource
                        onPicked: i => panel.paint.colorSource = i
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: panel.paint.colorSource === 1
                    spacing: 3
                    Image { Layout.fillWidth: true; Layout.preferredHeight: 20; source: panel.paint.rampPreviewDataUri }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Mode:"); font.pixelSize: 11 }
                        Seg {
                            options: [qsTr("Linear"), qsTr("Radial"), qsTr("Angular")]
                            current: panel.paint.gradientMode
                            onPicked: i => panel.paint.gradientMode = i
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Ramp:"); font.pixelSize: 11 }
                        ThemedComboBox {
                            Layout.fillWidth: true
                            enabled: !panel.paint.useFgBgRamp
                            model: panel.paint.rampNames
                            currentIndex: model.indexOf(panel.paint.activeRampName)
                            onActivated: panel.paint.activeRampName = currentText
                        }
                        Small { text: qsTr("Edit…"); onClicked: panel.paint.openRampEditor() }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        CheckBox { text: qsTr("FG/BG"); checked: panel.paint.useFgBgRamp; onToggled: panel.paint.useFgBgRamp = checked }
                        CheckBox { text: qsTr("Stepped"); checked: panel.paint.gradientStepped; onToggled: panel.paint.gradientStepped = checked }
                    }
                    Adjust { label: qsTr("Jitter"); field: "rampJitter" }
                }
                Rule {}

                // ---- Dab shape (texture target only)
                ColumnLayout {
                    visible: panel.texture
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Dab:"); font.pixelSize: 11 }
                        Seg {
                            options: [qsTr("Round"), qsTr("Square"), qsTr("Stamp"), qsTr("Tiling")]
                            current: panel.paint.footprintType
                            onPicked: i => { if (i < 2) panel.edit.vertexPaintShape = i; panel.paint.footprintType = i }
                        }
                    }
                    ColumnLayout {
                        visible: panel.paint.footprintType >= 2
                        Layout.fillWidth: true
                        spacing: 3
                        Section { text: panel.tiling ? qsTr("Tiling textures") : qsTr("Stamps") }
                        GridView {
                            id: assets
                            Layout.fillWidth: true
                            Layout.preferredHeight: 128
                            clip: true
                            cellWidth: 58; cellHeight: 62
                            model: panel.tiling ? panel.paint.tilingNames : panel.paint.stampNames
                            ScrollBar.vertical: ScrollBar {}
                            delegate: ItemDelegate {
                                required property string modelData
                                width: assets.cellWidth - 3; height: assets.cellHeight - 3
                                highlighted: panel.asset === modelData
                                ToolTip.visible: hovered
                                ToolTip.text: modelData
                                contentItem: Image {
                                    source: panel.tiling ? panel.paint.tilingThumbnailUri(modelData) : panel.paint.stampThumbnailUri(modelData)
                                    fillMode: Image.PreserveAspectFit
                                }
                                onClicked: {
                                    if (panel.tiling) panel.paint.activeTilingName = modelData
                                    else panel.paint.activeStampName = modelData
                                }
                            }
                            DropArea {
                                anchors.fill: parent
                                onDropped: drop => {
                                    for (const file of drop.urls) panel.loadAsset(file)
                                    drop.acceptProposedAction()
                                }
                            }
                        }
                        Label { text: panel.asset; Layout.fillWidth: true; elide: Text.ElideMiddle; font.pixelSize: 11 }
                        RowLayout {
                            Small { text: qsTr("Import image…"); onClicked: { files.purpose = "asset"; files.open() } }
                            Small {
                                id: removeAsset
                                text: qsTr("Delete")
                                enabled: !!panel.asset && !(panel.tiling ? panel.paint.isBundledTiling(panel.asset) : panel.paint.isBundledStamp(panel.asset))
                                onClicked: { confirm.preset = false; confirm.open() }
                            }
                        }
                        RowLayout {
                            visible: removeAsset.enabled
                            TextField { id: assetName; placeholderText: qsTr("New name"); Layout.fillWidth: true }
                            Small {
                                text: qsTr("Rename")
                                enabled: !!assetName.text.trim()
                                onClicked: panel.check(panel.tiling ? panel.paint.renameCustomTiling(panel.asset, assetName.text.trim())
                                                                   : panel.paint.renameCustomStamp(panel.asset, assetName.text.trim()))
                            }
                        }
                        ColumnLayout {
                            visible: !panel.tiling
                            Layout.fillWidth: true
                            spacing: 2
                            Adjust { label: qsTr("Spacing"); field: "stampSpacing"; from: 0.05; to: 2 }
                            Adjust { label: qsTr("Scatter"); field: "stampScatter" }
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: qsTr("Rotation:"); font.pixelSize: 11 }
                                ThemedComboBox {
                                    Layout.fillWidth: true
                                    model: [qsTr("None"), qsTr("Fixed angle"), qsTr("Follow stroke"), qsTr("Random")]
                                    currentIndex: panel.paint.stampRotation
                                    onActivated: index => panel.paint.stampRotation = index
                                }
                            }
                            Adjust { label: qsTr("Angle"); field: "stampFixedAngle"; to: 360; visible: panel.paint.stampRotation === 1 }
                            Adjust { label: qsTr("Size jitter"); field: "stampSizeJitter" }
                            Adjust { label: qsTr("Opacity jitter"); field: "stampOpacityJitter" }
                        }
                        ColumnLayout {
                            visible: panel.tiling
                            Layout.fillWidth: true
                            spacing: 2
                            Adjust { label: qsTr("Tile scale"); field: "tilingScale"; from: 0.1; to: 4 }
                            Adjust { label: qsTr("Tile rotation"); field: "tilingRotation"; to: 360 }
                            Adjust { label: qsTr("Tile offset U"); field: "tilingOffsetU"; from: -1 }
                            Adjust { label: qsTr("Tile offset V"); field: "tilingOffsetV"; from: -1 }
                        }
                    }
                    Rule {}
                }

                // ---- Vertex brush (vertex target only)
                ColumnLayout {
                    visible: !panel.texture
                    Layout.fillWidth: true
                    id: vertex
                    spacing: 3
                    readonly property var controller: VertexPaintController
                    Section { text: qsTr("Vertex brush") }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        model: [qsTr("Inherit face shading"), qsTr("Flat shading"), qsTr("Smooth shading")]
                        currentIndex: vertex.controller.strokeShading
                        onActivated: i => vertex.controller.strokeShading = i
                    }
                    Repeater {
                        model: [
                            {key: "channelMode", label: qsTr("Channels"), choices: ["all","colour","alpha","r","g","b"]},
                            {key: "wandMode", label: qsTr("Wand"), choices: ["face","island","material","sharp","colour"]},
                            {key: "fillMode", label: qsTr("Fill"), choices: ["solid","random","linear","radial"]}
                        ]
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Label { text: modelData.label + ":"; font.pixelSize: 11; Layout.preferredWidth: 58 }
                            ThemedComboBox {
                                Layout.fillWidth: true
                                model: modelData.choices
                                currentIndex: model.indexOf(vertex.controller[modelData.key])
                                onActivated: i => vertex.controller[modelData.key] = model[i]
                            }
                        }
                    }
                    RowLayout {
                        visible: vertex.controller.wandMode === "sharp"
                        Label { text: qsTr("Sharp angle:"); font.pixelSize: 11 }
                        SpinBox {
                            from: 1; to: 120
                            value: vertex.controller.wandSharpAngle
                            onValueModified: vertex.controller.wandSharpAngle = value
                        }
                    }
                    CheckBox {
                        text: qsTr("Show shading overlay")
                        checked: vertex.controller.showShadingOverlay
                        onToggled: vertex.controller.showShadingOverlay = checked
                    }
                    RowLayout {
                        Small { text: qsTr("Fill selection"); onClicked: vertex.controller.fillSelection() }
                        Small { text: qsTr("Clear selection"); onClicked: vertex.controller.clearWandSelection() }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: vertex.controller.statusMessage
                        visible: !!text
                        font.pixelSize: 11
                    }
                    Rule {}
                }

                // ---- Presets
                Section { text: qsTr("Brush presets") }
                RowLayout {
                    Layout.fillWidth: true
                    ThemedComboBox {
                        id: presets
                        Layout.fillWidth: true
                        model: panel.paint.brushPresetNames()
                        onActivated: panel.check(panel.paint.applyBrushPreset(currentText))
                        function refresh(name) {
                            model = panel.paint.brushPresetNames()
                            currentIndex = Math.max(0, find(name))
                        }
                    }
                    Small {
                        text: qsTr("Delete")
                        enabled: panel.paint.canDeleteBrushPreset(presets.currentText)
                        onClicked: { confirm.preset = true; confirm.open() }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField { id: presetName; placeholderText: qsTr("New preset name"); Layout.fillWidth: true }
                    Small {
                        text: qsTr("Save")
                        enabled: !!presetName.text.trim()
                        onClicked: {
                            const name = presetName.text.trim()
                            if (panel.check(panel.paint.saveBrushPreset(name))) presets.refresh(name)
                        }
                    }
                }
                RowLayout {
                    Small { text: qsTr("Import…"); onClicked: { files.purpose = "load"; files.open() } }
                    Small { text: qsTr("Export…"); enabled: !!presets.currentText; onClicked: { files.purpose = "save"; files.open() } }
                }
                Rule {}

                // ---- Palette
                Section { text: qsTr("Colors") }
                Label { text: qsTr("Right-click a color to set the background."); font.pixelSize: 10; opacity: 0.75 }
                Swatches { values: { panel.paletteRevision; return panel.paint.recentPaintColors() } }
                ThemedComboBox {
                    id: palettes
                    Layout.fillWidth: true
                    model: { panel.paletteRevision; return panel.paint.colorPaletteNames() }
                }
                Swatches { values: { panel.paletteRevision; return panel.paint.colorPaletteSwatches(palettes.currentText) } }
                RowLayout {
                    Layout.fillWidth: true
                    TextField { id: paletteName; Layout.fillWidth: true; placeholderText: qsTr("Palette name") }
                    Small {
                        text: qsTr("From texture")
                        enabled: !!paletteName.text.trim()
                        onClicked: panel.check(panel.paint.savePaletteFromTexture(paletteName.text.trim(), 10))
                    }
                }
            }
        }
    }
}
