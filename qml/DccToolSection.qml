pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import PropertiesPanel 1.0

// ── DCC Tools (epic #821) ────────────────────────────────────────────────────
// One panel for the DCC-parity tools: boolean, bake maps, physics baking,
// cameras + sequence render, curves / sweep, 3D text and voxel remesh. Every
// button is exactly ONE MCP tool call through DccToolsController, so the panel,
// MCP and the CLI behave identically (and every scene change is undoable).
Column {
    id: dcc
    width: parent ? parent.width : 300
    spacing: 6
    // Breathing room between the section border and the controls.
    leftPadding: 10; rightPadding: 10; topPadding: 8; bottomPadding: 8
    readonly property real contentWidth: width - leftPadding - rightPadding

    // Which tool this instance shows: boolean | bake | physics | camera | curve | text | remesh | sculpt | modeling.
    // PropertiesPanel / the Add menu instantiate one section per tool in the mode where it belongs.
    property string tool: ""
    readonly property var selected: DccToolsController.selectedEntities
    readonly property string firstSel: selected.length > 0 ? selected[0] : ""
    readonly property string secondSel: selected.length > 1 ? selected[1] : ""

    component Btn: Rectangle {
        id: btn
        property string label: ""
        property bool accent: false
        signal clicked()
        width: Math.max(28, lbl.implicitWidth + 16); height: 24; radius: 3
        color: !enabled ? PropertiesPanelController.headerColor
             : accent ? PropertiesPanelController.highlightColor
             : ma.pressed ? Qt.darker(PropertiesPanelController.headerColor, 1.3)
             : ma.containsMouse ? Qt.lighter(PropertiesPanelController.headerColor, 1.15)
             : PropertiesPanelController.headerColor
        border.color: PropertiesPanelController.borderColor; border.width: 1
        opacity: enabled ? 1.0 : 0.45
        Accessible.role: Accessible.Button
        Accessible.name: label
        Text { id: lbl; anchors.centerIn: parent; text: btn.label; color: PropertiesPanelController.textColor; font.pixelSize: 11 }
        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; enabled: btn.enabled; onClicked: btn.clicked() }
    }

    component Field: TextField {
        implicitHeight: 24
        leftPadding: 6; rightPadding: 6; topPadding: 2; bottomPadding: 2
        font.pixelSize: 11
        color: PropertiesPanelController.textColor
        selectByMouse: true
        background: Rectangle {
            color: PropertiesPanelController.inputColor
            border.color: parent.activeFocus ? PropertiesPanelController.highlightColor : PropertiesPanelController.borderColor
            border.width: 1
        }
    }

    component Lbl: Text {
        color: PropertiesPanelController.textColor
        font.pixelSize: 11
        verticalAlignment: Text.AlignVCenter
        height: 24
    }

    component Hint: Text {
        width: dcc.contentWidth - 8
        wrapMode: Text.Wrap
        opacity: 0.75
        color: PropertiesPanelController.textColor
        font.pixelSize: 10
    }

    component Row2: Row {
        property string label: ""
        default property alias content: holder.data
        spacing: 4
        Lbl { width: 62; text: parent.label }
        Item { id: holder; width: dcc.contentWidth - 70; height: 24 }
    }

    // ---------------------------------------------------------------- Boolean
    Column {
        visible: dcc.tool === "boolean"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Select two meshes: the FIRST selected receives the result, the second is the cutter (left in place)." }
        Lbl { text: "A: " + (dcc.firstSel || "-") + "    B: " + (dcc.secondSel || "-") }
        Row2 {
            label: "Operation"
            ComboBox { id: boolOp; anchors.fill: parent; font.pixelSize: 11; model: ["union", "difference", "intersect"] }
        }
        Btn {
            label: "Run boolean"; accent: true
            enabled: dcc.firstSel !== "" && dcc.secondSel !== "" && !DccToolsController.busy
            onClicked: DccToolsController.run("boolean_meshes", {"entity_a": dcc.firstSel, "entity_b": dcc.secondSel, "op": boolOp.currentText})
        }
    }

    // -------------------------------------------------------------- Bake maps
    Column {
        visible: dcc.tool === "bake"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Select the LOW-poly mesh (needs UVs) first and the HIGH-poly mesh second, or bake every <name>_low / <name>_high pair in the scene." }
        Lbl { text: "Low: " + (dcc.firstSel || "-") + "    High: " + (dcc.secondSel || "-") }
        Row2 { label: "Maps"; Field { id: bakeMaps; anchors.fill: parent; text: "normal,ao,height" } }
        Row2 {
            label: "Folder"
            Row {
                anchors.fill: parent; spacing: 4
                Field { id: bakeDir; width: parent.width - 30; height: parent.height; text: DccToolsController.defaultOutputDir("QtMeshEditor_maps") }
                Btn { label: "..."; width: 26; onClicked: bakeDir.text = DccToolsController.pickFolder("Folder for the baked maps", bakeDir.text) }
            }
        }
        Row2 { label: "Size"; ComboBox { id: bakeRes; anchors.fill: parent; font.pixelSize: 11; model: ["512", "1024", "2048", "4096"]; currentIndex: 1 } }
        Row2 { label: "Format"; ComboBox { id: bakeFmt; anchors.fill: parent; font.pixelSize: 11; model: ["png", "exr"] } }
        Row {
            spacing: 4
            Btn {
                label: "Bake selected"; accent: true
                enabled: dcc.firstSel !== "" && dcc.secondSel !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("bake_maps", {"low": dcc.firstSel, "high": dcc.secondSel,
                    "maps": DccToolsController.splitList(bakeMaps.text), "output_dir": bakeDir.text,
                    "resolution": parseInt(bakeRes.currentText), "format": bakeFmt.currentText})
            }
            Btn {
                label: "Bake _low/_high pairs"
                enabled: !DccToolsController.busy
                onClicked: DccToolsController.run("bake_maps", {"groups": true,
                    "maps": DccToolsController.splitList(bakeMaps.text), "output_dir": bakeDir.text,
                    "resolution": parseInt(bakeRes.currentText), "format": bakeFmt.currentText})
            }
        }
    }

    // Progress + preview of the last bake
    Column {
        visible: dcc.tool === "bake" && (DccToolsController.progress >= 0 || DccToolsController.bakedFiles.length > 0)
        width: dcc.contentWidth; spacing: 4
        Row {
            visible: DccToolsController.progress >= 0
            spacing: 6; width: parent.width
            ProgressBar { width: parent.width - 60; value: Math.max(0, DccToolsController.progress); indeterminate: DccToolsController.progress < 0 }
            Btn { label: "Stop"; width: 48; onClicked: DccToolsController.cancelRunning() }
        }
        Repeater {
            model: DccToolsController.progress < 0 ? DccToolsController.bakedFiles : []
            Column {
                required property var modelData   // ComponentBehavior: Bound => no implicit modelData
                width: parent.width; spacing: 2
                Lbl { text: modelData.split("/").pop() }
                Image { width: Math.min(parent.width, 160); height: width; fillMode: Image.PreserveAspectFit; cache: false; source: "file://" + modelData }
                Btn { label: "Use as paint layer"; onClicked: DccToolsController.importBakedAsPaintLayer(modelData) }
            }
        }
    }

    // ---------------------------------------------------------------- Physics
    Column {
        visible: dcc.tool === "physics"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Simulate and BAKE the result as an animation clip (no runtime physics). Rigid: every mesh in the scene falls onto the floor; Ragdoll / Cloth use the selected mesh." }
        Row2 { label: "Mode"; ComboBox { id: simMode; anchors.fill: parent; font.pixelSize: 11; model: ["rigid", "ragdoll", "cloth"] } }
        Row2 { label: "Frames"; Field { id: simFrames; anchors.fill: parent; text: "90"; validator: IntValidator { bottom: 2; top: 2000 } } }
        Row2 { label: "FPS"; Field { id: simFps; anchors.fill: parent; text: "30"; validator: IntValidator { bottom: 1; top: 240 } } }
        Row2 { label: "Floor"; Field { id: simFloor; anchors.fill: parent; text: "0"; validator: DoubleValidator { notation: DoubleValidator.StandardNotation } } }
        Lbl { visible: simMode.currentIndex > 0; text: "Mesh: " + (dcc.firstSel || "- (select one)") }
        Btn {
            label: "Simulate + bake"; accent: true
            enabled: !DccToolsController.busy && (simMode.currentIndex === 0 || dcc.firstSel !== "")
            onClicked: {
                var a = {"mode": simMode.currentText, "frames": parseInt(simFrames.text) || 90, "fps": parseInt(simFps.text) || 30}
                if (simMode.currentIndex === 0) a["ground"] = parseFloat(simFloor.text) || 0
                else a["entity"] = dcc.firstSel
                if (simMode.currentIndex === 1) a["ground_height"] = parseFloat(simFloor.text) || 0
                if (simMode.currentIndex === 2) { a["ground"] = parseFloat(simFloor.text) || 0; a["pin_top"] = 0.05 }
                DccToolsController.run("simulate_physics", a)
            }
        }
    }

    // ----------------------------------------------------------------- Camera
    Column {
        visible: dcc.tool === "camera"
        width: dcc.contentWidth; spacing: 4
        Btn { label: qsTr("Cinematic scene…"); accent: true; onClicked: DccToolsController.editScene("") }
        Hint { text: "Camera objects are scene nodes: animate them with node keyframes, then render the shot as a PNG sequence." }
        Row2 { label: "Name"; Field { id: camName; anchors.fill: parent; text: "Camera1" } }
        Row2 { label: "FOV"; Field { id: camFov; anchors.fill: parent; text: "45"; validator: DoubleValidator { bottom: 5; top: 150 } } }
        Btn {
            label: "Create framing the selection"
            enabled: dcc.firstSel !== "" && !DccToolsController.busy
            onClicked: {
                var f = DccToolsController.frameSelection()
                if (f.position) DccToolsController.run("create_camera", {"name": camName.text, "position": f.position, "target": f.target, "fov": parseFloat(camFov.text) || 45})
            }
        }
        Row2 {
            label: "Render"
            ComboBox { id: camPick; anchors.fill: parent; font.pixelSize: 11; model: DccToolsController.cameraNames }
        }
        Row {
            spacing: 4
            Btn {
                label: "Look through"
                enabled: camPick.currentText !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("look_through_camera", {"camera": camPick.currentText})
            }
            Btn { label: "Exit camera view"; onClicked: DccToolsController.run("look_through_camera", {"enabled": false}) }
        }
        Row2 { label: "FPS"; Field { id: camFps; anchors.fill: parent; text: "24"; validator: IntValidator { bottom: 1; top: 120 } } }
        Row2 { label: "Folder"; Field { id: camDir; anchors.fill: parent; text: DccToolsController.defaultOutputDir("QtMeshEditor_sequence") } }
        Btn {
            label: "Render sequence"; accent: true
            enabled: camPick.currentText !== "" && !DccToolsController.busy
            onClicked: DccToolsController.run("render_camera_sequence", {"camera": camPick.currentText, "output_dir": camDir.text,
                "fps": parseInt(camFps.text) || 24, "width": 960, "height": 540})
        }
    }

    // ------------------------------------------------------------ Curve/sweep
    Column {
        visible: dcc.tool === "curve"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Points as x,y,z separated by ';'. A curve is an editable object; sweep a round profile along it to make a pipe / rail / cable." }
        Row2 { label: "Name"; Field { id: curveName; anchors.fill: parent; text: "Curve1" } }
        Row2 { label: "Points"; Field { id: curvePts; anchors.fill: parent; text: "0,0,0; 2,1,0; 4,0,2; 6,1,0" } }
        Row {
            spacing: 4
            Btn {
                label: "Create curve"; accent: true
                enabled: !DccToolsController.busy
                onClicked: {
                    var p = DccToolsController.parsePoints(curvePts.text)
                    DccToolsController.run("create_curve", {"name": curveName.text, "points": p})
                }
            }
            Btn {
                label: "Update points"
                enabled: curvePick.currentText !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("set_curve_points", {"name": curvePick.currentText, "points": DccToolsController.parsePoints(curvePts.text)})
            }
        }
        Row2 { label: "Curve"; ComboBox { id: curvePick; anchors.fill: parent; font.pixelSize: 11; model: DccToolsController.curveNames } }
        Row {
            spacing: 4
            Btn {
                label: "Select to edit in viewport"
                enabled: curvePick.currentText !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("select_entity", {"name": curvePick.currentText})
            }
            Btn { label: "+ Point"; enabled: curvePick.currentText !== ""; onClicked: DccToolsController.appendCurvePoint(curvePick.currentText) }
            Btn { label: "- Point"; enabled: curvePick.currentText !== ""; onClicked: DccToolsController.removeLastCurvePoint(curvePick.currentText) }
        }
        Hint { text: "With a curve selected, drag its control points in the viewport (camera plane). One drag = one undo step." }
        Row2 { label: "Radius"; Field { id: sweepR; anchors.fill: parent; text: "0.15"; validator: DoubleValidator { bottom: 0.001; top: 100 } } }
        Btn {
            label: "Sweep a pipe along the curve"
            enabled: curvePick.currentText !== "" && !DccToolsController.busy
            onClicked: DccToolsController.run("create_sweep", {"profile": DccToolsController.circleProfile(parseFloat(sweepR.text) || 0.15, 12),
                "path_curve": curvePick.currentText, "name": "Pipe"})
        }
    }

    // -------------------------------------------------------------------- Text
    Column {
        visible: dcc.tool === "text"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Extruded 3D text from any installed font (holes in B, 8, @ are handled). Use \\n for a new line." }
        Row2 { label: "Text"; Field { id: txt; anchors.fill: parent; text: "Hello" } }
        Row2 { label: "Font"; Field { id: txtFont; anchors.fill: parent; placeholderText: "system default" } }
        Row2 { label: "Size"; Field { id: txtSize; anchors.fill: parent; text: "1"; validator: DoubleValidator { bottom: 0.01; top: 1000 } } }
        Row2 { label: "Depth"; Field { id: txtDepth; anchors.fill: parent; text: "0.2"; validator: DoubleValidator { bottom: 0.001; top: 1000 } } }
        Row2 { label: "Bevel"; Field { id: txtBevel; anchors.fill: parent; text: "0"; validator: DoubleValidator { bottom: 0; top: 1000 } } }
        Row2 {
            label: "On curve"
            ComboBox { id: txtCurve; anchors.fill: parent; font.pixelSize: 11; model: [""].concat(DccToolsController.curveNames) }
        }
        Btn {
            label: "Create text"; accent: true
            enabled: txt.text.trim() !== "" && !DccToolsController.busy
            onClicked: DccToolsController.run("create_text", {"text": txt.text.replace(/\\n/g, "\n"), "font": txtFont.text,
                "size": parseFloat(txtSize.text) || 1, "depth": parseFloat(txtDepth.text) || 0.2,
                "bevel": parseFloat(txtBevel.text) || 0, "along_curve": txtCurve.currentText})
        }
    }

    // ------------------------------------------------------------------ Remesh
    Column {
        visible: dcc.tool === "remesh"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Voxel remesh rebuilds the selected static mesh as one closed manifold surface (UVs are dropped: re-unwrap afterwards). Higher resolution = more triangles." }
        Lbl { text: "Mesh: " + (dcc.firstSel || "- (select one)") }
        Row2 { label: "Cells"; Field { id: voxRes; anchors.fill: parent; text: "96"; validator: IntValidator { bottom: 16; top: 512 } } }
        Row {
            spacing: 4
            Btn {
                label: "Voxel remesh"; accent: true
                enabled: dcc.firstSel !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("edit_mesh_op", {"entity_name": dcc.firstSel, "op": "voxel_remesh", "resolution": parseInt(voxRes.text) || 96})
            }
            Btn {
                label: "Solidify"
                enabled: dcc.firstSel !== "" && !DccToolsController.busy
                onClicked: DccToolsController.run("edit_mesh_op", {"entity_name": dcc.firstSel, "op": "solidify"})
            }
        }
    }

    // ------------------------------------------------------------------ Sculpt
    Column {
        visible: dcc.tool === "sculpt"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Arm the brush, then left-drag over the selected mesh (static meshes only; works from Edit mode). One drag = one undo step. Grab drags the surface along the screen." }
        Lbl { text: "Mesh: " + (dcc.firstSel || "- (select one)") }
        Btn {
            label: SculptController.enabled ? "Brush ARMED - click to disarm" : "Arm sculpt brush"
            accent: SculptController.enabled
            enabled: SculptController.enabled || SculptController.canSculpt
            onClicked: SculptController.enabled = !SculptController.enabled
        }
        Row2 {
            label: "Brush"
            ComboBox {
                id: sculptMode; anchors.fill: parent; font.pixelSize: 11
                model: ["inflate", "grab", "smooth", "pinch", "flatten", "crease"]
                currentIndex: Math.max(0, model.indexOf(SculptController.mode))
                onActivated: SculptController.mode = currentText
            }
        }
        Row2 {
            label: "Radius"
            Slider { anchors.fill: parent; from: 0.01; to: 0.4; value: SculptController.radius; onMoved: SculptController.radius = value }
        }
        Row2 {
            label: "Strength"
            Slider { anchors.fill: parent; from: 0.05; to: 1; value: SculptController.strength; onMoved: SculptController.strength = value }
        }
        Row2 {
            label: "Falloff"
            ComboBox {
                anchors.fill: parent; font.pixelSize: 11; model: ["smooth", "sphere", "linear", "sharp"]
                currentIndex: Math.max(0, model.indexOf(SculptController.falloff))
                onActivated: SculptController.falloff = currentText
            }
        }
        Row2 {
            label: "Mirror"
            ComboBox {
                anchors.fill: parent; font.pixelSize: 11; model: ["off", "x", "y", "z"]
                currentIndex: Math.max(0, model.indexOf(SculptController.mirrorAxis))
                onActivated: SculptController.mirrorAxis = currentText
            }
        }
        Hint { visible: SculptController.status !== ""; text: SculptController.status }
    }

    // ---------------------------------------------------------------- Modeling
    Column {
        visible: dcc.tool === "modeling"
        width: dcc.contentWidth; spacing: 4
        Hint { text: "Edit Mode operations on the current selection (Tab to enter Edit Mode, then select faces / loops). Each is one undo step." }
        Lbl { text: EditModeController.editModeActive ? "Edit Mode: " + EditModeController.selectedFaceCount + " faces, " + EditModeController.selectedVertexCount + " verts selected" : "Not in Edit Mode" }
        Row2 { label: "Inset"; Field { anchors.fill: parent; text: EditModeController.insetThickness.toString()
            validator: DoubleValidator { bottom: 0.000001; top: 1000 }
            onEditingFinished: EditModeController.insetThickness = parseFloat(text) || 0.1 } }
        Row2 { label: "Wall"; Field { anchors.fill: parent; text: EditModeController.solidifyThickness.toString()
            placeholderText: "0 = auto"
            validator: DoubleValidator { bottom: 0; top: 1000 }
            onEditingFinished: EditModeController.solidifyThickness = parseFloat(text) || 0 } }
        Row {
            spacing: 4
            Btn { label: "Inset"; enabled: EditModeController.editModeActive; onClicked: EditModeController.insetSelection(EditModeController.insetThickness, 0, false) }
            Btn { label: "Inset each"; enabled: EditModeController.editModeActive; onClicked: EditModeController.insetSelection(EditModeController.insetThickness, 0, true) }
            Btn { label: "Solidify"; enabled: EditModeController.editModeActive; onClicked: EditModeController.solidifyMesh(EditModeController.solidifyThickness) }
        }
        Btn { label: "Bridge edge loops"; enabled: EditModeController.editModeActive; onClicked: EditModeController.bridgeSelectedLoops(1) }
        Row2 {
            label: "Symmetrize"
            ComboBox {
                id: symAxis; anchors.fill: parent; font.pixelSize: 11
                model: ["+X to -X", "-X to +X", "+Y to -Y", "-Y to +Y", "+Z to -Z", "-Z to +Z"]
                onActivated: EditModeController.symmetrizeMesh(Math.floor(currentIndex / 2), currentIndex % 2 === 0)
            }
        }
        Row2 {
            label: "Mirror edit"
            ComboBox {
                anchors.fill: parent; font.pixelSize: 11; model: ["off", "X", "Y", "Z"]
                currentIndex: EditModeController.symmetryAxis + 1
                onActivated: EditModeController.symmetryAxis = currentIndex - 1
            }
        }
        Hint { text: "Proportional editing = the Soft Selection checkbox, radius and falloff in Edit Mode Tools (one setting). Geodesic and mirror options:" }
        CheckBox {
            text: "Connected only (geodesic)"
            font.pixelSize: 11
            checked: EditModeController.proportionalConnectedOnly
            onToggled: EditModeController.proportionalConnectedOnly = checked
        }
    }

    // ------------------------------------------------------------------ Status
    Text {
        visible: DccToolsController.status !== ""
        width: dcc.contentWidth - 8
        wrapMode: Text.Wrap
        font.pixelSize: 10
        color: DccToolsController.statusIsError ? "#e06060" : PropertiesPanelController.textColor
        text: (DccToolsController.busy ? "Working... " : "") + DccToolsController.status
    }
}
