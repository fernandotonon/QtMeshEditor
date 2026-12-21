import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import PropertiesPanel 1.0

Window {
    id: panel
    objectName: "brushSettingsWindow"
    title: qsTr("Brush settings")
    flags: Qt.Tool | Qt.WindowTitleHint | Qt.WindowCloseButtonHint
    width: 364
    height: Math.min(720, Screen.desktopAvailableHeight - 80)
    minimumWidth: 330
    minimumHeight: 380
    SystemPalette { id: colors }
    color: colors.window
    readonly property var paint: TexturePaintController
    readonly property var edit: EditModeController
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: panel.close() }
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

    component Adjust: RowLayout {
        required property string label
        required property string field
        property var controller: panel.paint
        property real from: 0
        property real to: 1
        Layout.fillWidth: true
        Label { text: parent.label; Layout.preferredWidth: 100 }
        Slider {
            id: slider
            Layout.fillWidth: true
            from: parent.from
            to: parent.to
            value: parent.controller[parent.field]
            onMoved: parent.controller[parent.field] = value
            Accessible.name: parent.label
        }
        Label { text: slider.value.toFixed(parent.to > 10 ? 0 : 3); Layout.preferredWidth: 48 }
    }
    component Section: Label {
        font.bold: true
        Layout.topMargin: 9
        Layout.fillWidth: true
    }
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
        anchors.margins: 10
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
                width: scroll.availableWidth - 14
                spacing: 6
                ColumnLayout {
                    visible: !panel.texture
                    Layout.fillWidth: true
                    id: vertex
                    readonly property var controller: VertexPaintController
                    Section { text: qsTr("Vertex paint") }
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
                            Label { text: modelData.label }
                            ThemedComboBox {
                                Layout.fillWidth: true
                                model: modelData.choices
                                currentIndex: model.indexOf(vertex.controller[modelData.key])
                                onActivated: i => vertex.controller[modelData.key] = model[i]
                            }
                        }
                    }
                    SpinBox {
                        visible: vertex.controller.wandMode === "sharp"
                        from: 1
                        to: 120
                        value: vertex.controller.wandSharpAngle
                        onValueModified: vertex.controller.wandSharpAngle = value
                    }
                    CheckBox {
                        text: qsTr("Show shading overlay")
                        checked: vertex.controller.showShadingOverlay
                        onToggled: vertex.controller.showShadingOverlay = checked
                    }
                    RowLayout {
                        Button { text: qsTr("Fill selection"); onClicked: vertex.controller.fillSelection() }
                        Button { text: qsTr("Clear selection"); onClicked: vertex.controller.clearWandSelection() }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: vertex.controller.statusMessage
                        visible: !!text
                    }
                }
                Section { text: qsTr("Brush presets") }
                RowLayout {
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
                    Button {
                        text: qsTr("Delete")
                        enabled: panel.paint.canDeleteBrushPreset(presets.currentText)
                        onClicked: { confirm.preset = true; confirm.open() }
                    }
                }
                RowLayout {
                    TextField { id: presetName; placeholderText: qsTr("New preset name"); Layout.fillWidth: true }
                    Button {
                        text: qsTr("Save")
                        enabled: !!presetName.text.trim()
                        onClicked: {
                            const name = presetName.text.trim()
                            if (panel.check(panel.paint.saveBrushPreset(name))) presets.refresh(name)
                        }
                    }
                }
                RowLayout {
                    Button { text: qsTr("Import…"); onClicked: { files.purpose = "load"; files.open() } }
                    Button { text: qsTr("Export…"); enabled: !!presets.currentText; onClicked: { files.purpose = "save"; files.open() } }
                }
                Section { text: qsTr("Brush") }
                Adjust { label: qsTr("Radius"); field: "vertexPaintRadius"; controller: panel.edit; from: 0.001; to: 2 }
                Adjust { label: qsTr("Strength"); field: "vertexPaintStrength"; controller: panel.edit }
                Adjust { label: qsTr("Falloff"); field: "vertexPaintFalloff"; controller: panel.edit }
                ThemedComboBox {
                    Layout.fillWidth: true
                    model: panel.texture ? [qsTr("Round"), qsTr("Square"), qsTr("Stamp"), qsTr("Tiling texture")]
                                         : [qsTr("Round"), qsTr("Square")]
                    currentIndex: panel.texture ? panel.paint.footprintType : panel.edit.vertexPaintShape
                    onActivated: index => {
                        if (index < 2) panel.edit.vertexPaintShape = index
                        if (panel.texture) panel.paint.footprintType = index
                    }
                }
                ColumnLayout {
                    visible: panel.texture && panel.paint.footprintType >= 2
                    Layout.fillWidth: true
                    Section { text: panel.tiling ? qsTr("Tiling textures") : qsTr("Stamps") }
                    GridView {
                        id: assets
                        Layout.fillWidth: true
                        Layout.preferredHeight: 138
                        clip: true
                        cellWidth: 58; cellHeight: 64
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
                    Label { text: panel.asset; Layout.fillWidth: true; elide: Text.ElideMiddle }
                    RowLayout {
                        Button { text: qsTr("Import image…"); onClicked: { files.purpose = "asset"; files.open() } }
                        Button {
                            id: removeAsset
                            text: qsTr("Delete")
                            enabled: !!panel.asset && !(panel.tiling ? panel.paint.isBundledTiling(panel.asset) : panel.paint.isBundledStamp(panel.asset))
                            onClicked: { confirm.preset = false; confirm.open() }
                        }
                    }
                    RowLayout {
                        visible: removeAsset.enabled
                        TextField { id: assetName; placeholderText: qsTr("New name"); Layout.fillWidth: true }
                        Button {
                            text: qsTr("Rename")
                            enabled: !!assetName.text.trim()
                            onClicked: panel.check(panel.tiling ? panel.paint.renameCustomTiling(panel.asset, assetName.text.trim())
                                                               : panel.paint.renameCustomStamp(panel.asset, assetName.text.trim()))
                        }
                    }
                    ColumnLayout {
                        visible: !panel.tiling
                        Layout.fillWidth: true
                        Adjust { label: qsTr("Spacing"); field: "stampSpacing"; from: 0.05; to: 2 }
                        Adjust { label: qsTr("Scatter"); field: "stampScatter" }
                        Adjust { label: qsTr("Size jitter"); field: "stampSizeJitter" }
                        Adjust { label: qsTr("Opacity jitter"); field: "stampOpacityJitter" }
                        ThemedComboBox {
                            model: [qsTr("No rotation"), qsTr("Fixed angle"), qsTr("Follow stroke"), qsTr("Random")]
                            currentIndex: panel.paint.stampRotation
                            onActivated: index => panel.paint.stampRotation = index
                        }
                        Adjust { label: qsTr("Angle"); field: "stampFixedAngle"; to: 360; visible: panel.paint.stampRotation === 1 }
                    }
                    ColumnLayout {
                        visible: panel.tiling
                        Layout.fillWidth: true
                        Adjust { label: qsTr("Scale"); field: "tilingScale"; from: 0.1; to: 4 }
                        Adjust { label: qsTr("Rotation"); field: "tilingRotation"; to: 360 }
                        Adjust { label: qsTr("Offset U"); field: "tilingOffsetU"; from: -1 }
                        Adjust { label: qsTr("Offset V"); field: "tilingOffsetV"; from: -1 }
                    }
                }
                Section { text: qsTr("Color source") }
                ThemedComboBox {
                    model: [qsTr("Solid"), qsTr("Gradient")]
                    currentIndex: panel.paint.colorSource
                    onActivated: index => panel.paint.colorSource = index
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: panel.paint.colorSource === 1
                    Image { Layout.fillWidth: true; Layout.preferredHeight: 24; source: panel.paint.rampPreviewDataUri }
                    RowLayout {
                        ThemedComboBox {
                            model: [qsTr("Linear"), qsTr("Radial"), qsTr("Angular")]
                            currentIndex: panel.paint.gradientMode
                            onActivated: index => panel.paint.gradientMode = index
                        }
                        Button { text: qsTr("Edit ramp…"); onClicked: panel.paint.openRampEditor() }
                    }
                    CheckBox {
                        text: qsTr("Use foreground and background")
                        checked: panel.paint.useFgBgRamp
                        onToggled: panel.paint.useFgBgRamp = checked
                    }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        enabled: !panel.paint.useFgBgRamp
                        model: panel.paint.rampNames
                        currentIndex: model.indexOf(panel.paint.activeRampName)
                        onActivated: panel.paint.activeRampName = currentText
                    }
                    CheckBox { text: qsTr("Stepped"); checked: panel.paint.gradientStepped; onToggled: panel.paint.gradientStepped = checked }
                    Adjust { label: qsTr("Ramp jitter"); field: "rampJitter" }
                }
                Section { text: qsTr("Palette") }
                Label { text: qsTr("Right-click a color to set the background.") }
                Swatches { values: { panel.paletteRevision; return panel.paint.recentPaintColors() } }
                ThemedComboBox {
                    id: palettes
                    Layout.fillWidth: true
                    model: { panel.paletteRevision; return panel.paint.colorPaletteNames() }
                }
                Swatches { values: { panel.paletteRevision; return panel.paint.colorPaletteSwatches(palettes.currentText) } }
                RowLayout {
                    TextField { id: paletteName; Layout.fillWidth: true; placeholderText: qsTr("Palette name") }
                    Button {
                        text: qsTr("From texture")
                        enabled: !!paletteName.text.trim()
                        onClicked: panel.check(panel.paint.savePaletteFromTexture(paletteName.text.trim(), 10))
                    }
                }
            }
        }
    }
}
