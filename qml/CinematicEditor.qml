import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs as Dialogs
import PropertiesPanel 1.0

Window {
    id: root
    required property url initialFile
    property url file
    property var scene: ({version:1, frames:120, camera:"Camera1",
                          cameras:[{id:"Camera1", path:"0:2,2,5>0,1,0", fov:45}], objects:[]})
    property var history: []
    property var future: []
    property int selected: 0
    readonly property var actor: scene.objects[selected] ?? ({})
    readonly property var camera: scene.cameras.find(c => c.id === scene.camera) ?? ({})
    property bool busy: false
    property bool pendingPreview: false
    // Identifies this window's playback worker: Stop must not end another editor's.
    readonly property string previewSession: Date.now().toString(36)+Math.random().toString(36).slice(2)
    onBusyChanged: if (!busy && pendingPreview) Qt.callLater(render)
    property bool dirty: false
    property bool discard: false
    title: (dirty ? "* " : "") + qsTr("QtMesh Cinematic") + (file.toString() ? " · " + file : "")
    width: 1030; height: 730
    minimumWidth: 810; minimumHeight: 590
    EditorPalette { id: colors }
    // The look matches QtMesh Studio (qml/Studio/StudioWorkspace.qml): accent
    // buttons, titled panels, themed fields and combo boxes.
    component ActionButton: EditorButton {
        focusPolicy: Qt.StrongFocus
        accent: true
    }
    component TextLabel: Label {
        textFormat: Text.PlainText
        color: colors.text
        font.pixelSize: 12
    }
    component Caption: TextLabel {
        Layout.fillWidth: true
        elide: Text.ElideRight
    }
    component Heading: Caption {
        font.bold: true
        font.pixelSize: 14
        Layout.topMargin: 4
    }
    component Field: TextField {
        Layout.minimumWidth: 0
        implicitHeight: 29
        selectByMouse: true
        color: colors.text
        placeholderTextColor: colors.placeholderText
        background: Rectangle { color: colors.base; radius: 4; border.color: parent.activeFocus ? colors.accent : colors.mid }
    }
    component ValueSlider: Slider {
        id: control
        implicitHeight: 24
        implicitWidth: 200
        background: Rectangle {
            x: control.leftPadding
            y: control.topPadding + (control.availableHeight - height) / 2
            width: control.availableWidth
            height: 4
            radius: 2
            color: colors.mid
            Rectangle {
                width: control.visualPosition * parent.width
                height: parent.height
                radius: 2
                color: control.enabled ? colors.accent : colors.placeholderText
            }
        }
        handle: Rectangle {
            x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
            y: control.topPadding + (control.availableHeight - height) / 2
            width: 14; height: 14; radius: 7
            color: control.pressed ? colors.light : colors.base
            border.color: control.enabled ? colors.accent : colors.mid
            border.width: 2
        }
    }
    component Panel: Rectangle {
        color: colors.alternateBase
        radius: 6
        border.color: colors.mid
        clip: true
    }
    component Side: Panel {
        default property alias controls: content.data
        ScrollView {
            anchors.fill: parent
            anchors.margins: 10
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: content
                width: parent.width
                spacing: 7
            }
        }
    }
    color: colors.window
    Component.onCompleted: if (initialFile.toString()) load(initialFile)
    onClosing: event => {
        if (dirty && !discard) { event.accepted = false; confirm.open() }
    }
    Dialog {
        id: confirm
        anchors.centerIn: parent
        title: qsTr("Discard unsaved changes?")
        modal: true
        standardButtons: Dialog.Discard | Dialog.Cancel
        onDiscarded: { root.discard = true; root.close() }
    }
    Dialog {
        id: looks
        objectName: "cinematicLook"
        title: qsTr("Lighting and finish")
        function setKey(degrees) {
            const a = degrees * Math.PI / 180
            const key = draft.keyDirection ?? [-0.58,1,0.42]
            const radius = Math.hypot(key[0],key[2]) || 0.72
            change({keyDirection:[Math.sin(a)*radius,key[1],Math.cos(a)*radius]})
        }
        anchors.centerIn: parent
        modal: true
        width: Math.min(690, root.width - 36)
        height: Math.min(660, root.height - 30)
        standardButtons: Dialog.Apply | Dialog.Cancel
        property var draft: ({})
        function change(patch) { draft = Object.assign({}, draft, patch) }
        function unset(key) { const d = Object.assign({}, draft); delete d[key]; draft = d }
        // look.traceVolume edits keep the other grid fields.
        function volumeChange(patch) { change({traceVolume: Object.assign({}, draft.traceVolume ?? {}, patch)}) }
        function applyLook() {
            root.edit({look: draft})
            close()
            if (root.scene.objects.length && !root.busy) root.render()
        }
        onOpened: draft = Object.assign({}, root.scene.look ?? {})
        onApplied: applyLook()
        contentItem: ScrollView {
            id: lookScroll
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: lookScroll.availableWidth - 14
                spacing: 6
                RowLayout {
                    TextLabel { text: qsTr("Presets"); font.bold: true }
                    ActionButton {
                        text: qsTr("Clean")
                        onClicked: looks.draft = {}
                    }
                    ActionButton {
                        text: qsTr("Daylight")
                        onClicked: looks.draft = {environment:"overcast_outdoor.hdr", curve:"Reinhard",
                            fill:0.45, exposure:0.35, occlusion:0.65, shadows:0.4, fog:0.008, bloom:0.25}
                    }
                    ActionButton {
                        text: qsTr("Firelight")
                        objectName: "lookFirelight"
                        onClicked: looks.draft = {environment:"sunset_outdoor.hdr", curve:"ACES",
                            fill:0.55, exposure:0.18, warmth:0.52, saturation:1.13, bloom:0.85, fog:0.016,
                            aperture:1.3, occlusion:0.84, shadows:0.42}
                    }
                    ActionButton {
                        text: qsTr("Cinematic")
                        onClicked: looks.draft = {environment:"sunset_outdoor.hdr", curve:"ACES",
                            hdr:true, linearLight:true, ambientFill:true, contrast:1.08,
                            reflections:0.45, bounce:0.65, fill:0.24,
                            exposure:0.12, warmth:0.1, saturation:1.02, bloom:0.64, fog:0.009,
                            aperture:1.4, occlusion:0.8, shadows:0.62}
                    }
                }
                RowLayout {
                    TextLabel { text: qsTr("HDR environment") }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        readonly property var files: ["","studio_neutral.hdr","overcast_outdoor.hdr",
                                                       "indoor_window.hdr","sunset_outdoor.hdr","flat_grey.hdr"]
                        model: [qsTr("None"),qsTr("Studio"),qsTr("Overcast"),qsTr("Window"),qsTr("Sunset"),qsTr("Grey")]
                        currentIndex: files.indexOf(looks.draft.environment ?? "")
                        onActivated: i => looks.change({environment:files[i]})
                    }
                    CheckBox {
                        text: qsTr("Ambient fill")
                        enabled: !!looks.draft.environment
                        checked: looks.draft.ambientFill ?? false
                        onClicked: looks.change({ambientFill:checked})
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Reserve the light budget for scene lights and fire")
                    }
                }
                RowLayout {
                    TextLabel { text: qsTr("Renderer") }
                    ThemedComboBox {
                        id: renderMode
                        objectName: "cinematicTraceMode"
                        Layout.fillWidth: true
                        readonly property var modes: ["raster","reflections","path"]
                        model: [qsTr("Ogre"),qsTr("Ogre + ray reflections"),qsTr("Path tracing · experimental")]
                        currentIndex: modes.indexOf(looks.draft.tracing ?? "raster")
                        onActivated: i => looks.change(i===0 ? {tracing:"raster"} :
                            {tracing:modes[i],hdr:true,linearLight:true})
                    }
                }
                RowLayout {
                    visible: renderMode.currentIndex>0
                    TextLabel { text: qsTr("Trace device") }
                    ThemedComboBox {
                        objectName: "cinematicTraceDevice"
                        Layout.fillWidth: true
                        readonly property var devices: ["auto","cpu","metal","vulkan"]
                        model: [qsTr("Automatic"), qsTr("CPU"), qsTr("Metal (macOS)"), qsTr("Vulkan (experimental)")]
                        currentIndex: devices.indexOf(looks.draft.traceBackend ?? "auto")
                        onActivated: i => looks.change({traceBackend:devices[i]})
                    }
                }
                RowLayout {
                    visible: renderMode.currentIndex>0
                    TextLabel { text: qsTr("Denoise") }
                    ThemedComboBox {
                        objectName: "cinematicTraceDenoise"
                        Layout.fillWidth: true
                        readonly property var methods: ["filter","auto","atrous","oidn","off"]
                        model: [qsTr("Edge filter (default)"), qsTr("Best available"), qsTr("Wavelet (a-trous)"),
                                qsTr("Open Image Denoise"), qsTr("Off")]
                        currentIndex: methods.indexOf(looks.draft.traceDenoise ?? "filter")
                        onActivated: i => looks.change({traceDenoise:methods[i]})
                    }
                }
                RowLayout {
                    visible: renderMode.currentIndex>0
                    TextLabel { text: qsTr("Samples") }
                    SpinBox {
                        from: 1; to: 256; editable: true
                        value: looks.draft.raySamples ?? 4
                        onValueModified: looks.change({raySamples:value})
                    }
                    TextLabel { text: qsTr("Bounces") }
                    SpinBox {
                        from: 1; to: 8; editable: true
                        value: looks.draft.rayBounces ?? 2
                        onValueModified: looks.change({rayBounces:value})
                    }
                }
                RowLayout {
                    visible: renderMode.currentIndex>0
                    CheckBox {
                        text: qsTr("Normal maps")
                        checked: looks.draft.traceNormals ?? false
                        onClicked: looks.change({traceNormals:checked})
                    }
                    CheckBox {
                        text: qsTr("Sample emitters")
                        checked: looks.draft.sampleEmitters ?? false
                        onClicked: looks.change({sampleEmitters:checked})
                    }
                }
                RowLayout {
                    visible: renderMode.currentIndex===2
                    TextLabel { text: qsTr("Volume density") }
                    ValueSlider {
                        Layout.fillWidth: true
                        from: 0; to: 1; stepSize: .001
                        value: looks.draft.traceDensity ?? 0
                        onMoved: looks.change({traceDensity:value})
                    }
                    TextLabel { text: (looks.draft.traceDensity ?? 0).toFixed(3) }
                }
                RowLayout {
                    visible: renderMode.currentIndex===2
                    TextLabel { text: qsTr("Scatter steps") }
                    SpinBox {
                        objectName: "cinematicScatterSteps"
                        from: 1; to: 16; editable: true
                        value: looks.draft.traceScatterSteps ?? 1
                        onValueModified: looks.change({traceScatterSteps:value})
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Random-walk events inside actors with a Scatter distance. 1 = single scattering")
                    }
                    TextLabel { text: qsTr("Volume bounces") }
                    SpinBox {
                        objectName: "cinematicVolumeBounces"
                        from: 0; to: 8; editable: true
                        value: looks.draft.traceVolumeBounces ?? 0
                        onValueModified: looks.change({traceVolumeBounces:value})
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Light scattering events per path through fog and noise volumes. 0 = single scattering")
                    }
                }
                CheckBox {
                    objectName: "cinematicNoiseVolume"
                    visible: renderMode.currentIndex===2
                    text: qsTr("Noise volume (clouds, smoke) in a box")
                    checked: !!looks.draft.traceVolume
                    onClicked: checked ? looks.change({traceVolume:{min:[-2,0,-2], max:[2,3,2], density:1, coverage:.4, frequency:2, seed:1}})
                                       : looks.unset("traceVolume")
                }
                GridLayout {
                    visible: renderMode.currentIndex===2 && !!looks.draft.traceVolume
                    columns: 4
                    Repeater {
                        model: [["min",qsTr("Box min")],["max",qsTr("Box max")]]
                        delegate: RowLayout {
                            id: cornerRow
                            required property var modelData
                            Layout.columnSpan: 4
                            TextLabel { text: cornerRow.modelData[1]; Layout.preferredWidth: 64 }
                            Repeater {
                                model: 3
                                delegate: SpinBox {
                                    required property int index
                                    readonly property string key: cornerRow.modelData[0]
                                    from: -100000; to: 100000; stepSize: 10; editable: true
                                    Layout.preferredWidth: 96
                                    // Tenths of a scene unit.
                                    value: Math.round(((looks.draft.traceVolume ?? {})[key] ?? [0,0,0])[index]*10)
                                    validator: DoubleValidator { bottom: -10000; top: 10000; decimals: 1; locale: "C" }
                                    textFromValue: v => (v/10).toFixed(1)
                                    valueFromText: t => Math.round(parseFloat(t)*10)
                                    onValueModified: {
                                        const corner = (((looks.draft.traceVolume ?? {})[key]) ?? [0,0,0]).slice()
                                        corner[index] = value/10
                                        const patch = {}
                                        patch[key] = corner
                                        looks.volumeChange(patch)
                                    }
                                }
                            }
                        }
                    }
                    Repeater {
                        model: [["density",qsTr("Density"),0,20,1],["coverage",qsTr("Coverage"),0,0.9,0.4],
                                ["frequency",qsTr("Detail"),0.05,32,2]]
                        delegate: RowLayout {
                            required property var modelData
                            Layout.columnSpan: 4
                            TextLabel { text: modelData[1]; Layout.preferredWidth: 64 }
                            ValueSlider {
                                Layout.fillWidth: true
                                from: modelData[2]; to: modelData[3]
                                value: (looks.draft.traceVolume ?? {})[modelData[0]] ?? modelData[4]
                                onMoved: { const p = {}; p[modelData[0]] = value; looks.volumeChange(p) }
                            }
                            TextLabel { text: ((looks.draft.traceVolume ?? {})[modelData[0]] ?? modelData[4]).toFixed(2) }
                        }
                    }
                    TextLabel { text: qsTr("Seed") }
                    SpinBox {
                        from: 0; to: 99999; editable: true
                        value: (looks.draft.traceVolume ?? {}).seed ?? 1
                        onValueModified: looks.volumeChange({seed:value})
                    }
                }
                CheckBox {
                    visible: renderMode.currentIndex>0 && (looks.draft.raySamples ?? 4)>16
                    text: qsTr("Adaptive sampling")
                    checked: looks.draft.adaptiveSampling ?? false
                    onClicked: looks.change({adaptiveSampling:checked})
                }
                TextLabel {
                    visible: renderMode.currentIndex>0
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: renderMode.currentIndex===1 ?
                          qsTr("Set Ray reflection on each reflective actor. Start with one bounce.") :
                          qsTr("Unavailable devices fall back to CPU. Particle sprites and transparent materials are not traced.")
                }
                RowLayout {
                    CheckBox {
                        text: qsTr("Float HDR")
                        enabled: renderMode.currentIndex===0
                        checked: looks.draft.hdr ?? false
                        onClicked: looks.change({hdr:checked, linearLight:checked && !!looks.draft.linearLight,
                                                 contrast:checked ? looks.draft.contrast : 1, bounce:checked ? looks.draft.bounce : 0})
                    }
                    CheckBox {
                        text: qsTr("Linear light")
                        enabled: renderMode.currentIndex===0
                        checked: looks.draft.linearLight ?? false
                        onClicked: looks.change({linearLight:checked, hdr:checked || !!looks.draft.hdr, contrast:checked ? looks.draft.contrast : 1, bounce:checked ? looks.draft.bounce : 0})
                    }
                    TextLabel { text: qsTr("Tone curve") }
                    ThemedComboBox {
                        model: ["Off","ACES","AgX","Reinhard"]
                        currentIndex: model.indexOf(looks.draft.curve ?? "Off")
                        onActivated: looks.change({curve:currentText})
                    }
                }
                Repeater {
                    model: [
                        ["fill",qsTr("Environment fill"),0,2,0.5],
                        ["reflections",qsTr("PBR reflections"),0,2,1],
                        ["bounce",qsTr("Light bounce"),0,3,0],
                        ["shadows",qsTr("Soft shadows"),0,1,0],
                        ["occlusion",qsTr("Ambient occlusion"),0,1,0],
                        ["exposure",qsTr("Exposure (EV)"),-3,3,0],
                        ["contrast",qsTr("Contrast"),0.5,1.5,1],
                        ["saturation",qsTr("Saturation"),0,2,1],
                        ["warmth",qsTr("Warmth"),-1,1,0],
                        ["bloom",qsTr("Bloom"),0,3,0],
                        ["fog",qsTr("Fog density"),0,0.3,0],
                        ["aperture",qsTr("Focus blur"),0,4,0],
                        ["shutter",qsTr("Motion blur"),0,1,0]
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        enabled: ["contrast","bounce"].includes(modelData[0]) ? !!looks.draft.linearLight :
                                 !["fill","reflections"].includes(modelData[0]) || !!looks.draft.environment
                        TextLabel { text: modelData[1]; Layout.preferredWidth: 170 }
                        ValueSlider {
                            id: amount
                            Layout.fillWidth: true
                            from: modelData[2]; to: modelData[3]
                            stepSize: modelData[0] === "fog" ? 0.001 : 0.01
                            value: looks.draft[modelData[0]] ?? modelData[4]
                            onMoved: looks.change({[modelData[0]]:Number(value.toFixed(3))})
                        }
                        TextLabel {
                            Layout.preferredWidth: 58
                            text: amount.value.toFixed(modelData[0] === "fog" ? 3 : 2)
                        }
                    }
                }
                RowLayout {
                    enabled: (looks.draft.shadows ?? 0) > 0
                    TextLabel { text: qsTr("Shadow key angle"); Layout.preferredWidth: 170 }
                    ValueSlider {
                        id: keyAngle
                        Layout.fillWidth: true
                        from: -180; to: 180; stepSize: 1
                        readonly property var axis: looks.draft.keyDirection ?? [-0.58,1,0.42]
                        value: Math.atan2(axis[0],axis[2]) * 180 / Math.PI
                        onMoved: looks.setKey(value)
                    }
                    TextLabel { Layout.preferredWidth: 58; text: Math.round(keyAngle.value) + "°" }
                }
                RowLayout {
                    TextLabel { text: qsTr("Focus distance") }
                    SpinBox {
                        from: 0; to: 1000000; editable: true
                        value: Math.round((looks.draft.focus ?? 0)*100)
                        textFromValue: v => (v/100).toFixed(2)
                        valueFromText: text => Math.round(Number(text)*100)
                        validator: DoubleValidator { bottom: 0; top: 10000; decimals: 2; locale: "C" }
                        onValueModified: looks.change({focus:value/100})
                    }
                    TextLabel { text: qsTr("0 follows the camera target") }
                }
                CheckBox {
                    text: qsTr("Volumetric fire and smoke")
                    checked: looks.draft.volumes ?? false
                    onClicked: looks.change({volumes:checked})
                }
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Apply previews the current frame. Shadows add a pass per animated light. Motion blur uses three samples per frame.")
                }
            }
        }
    }
    function load(url) {
        const r = DccToolsController.loadScene(url)
        status.text = r.error
        if (r.error && !r.error.includes(": missing asset ")) return
        if (!Array.isArray(r.document?.objects) || !Array.isArray(r.document?.cameras)
                || r.document.version !== 1) return
        scene = r.document
        file = url
        history = []; future = []; selected = 0; dirty = false
        preview.source = ""
    }
    function save(url) {
        const message = DccToolsController.storeScene(url, scene)
        if (message) { status.text = message; return }
        file = url; dirty = false
        status.text = qsTr("Saved · %1").arg(url)
    }
    property int lamp: 0
    readonly property var lampKeys: scene.lightTracks?.[lamp]?.keys ?? []
    function setLampKeys(keys) {
        const tracks=(scene.lightTracks ?? []).slice()
        if (keys.length) tracks[lamp]={keys:keys}
        else tracks.splice(lamp,1)
        edit({lightTracks:tracks})
        lamp=Math.min(lamp,Math.max(0,tracks.length-1))
    }
    function retime(track,index,to) {
        const keys=track.keys.slice()
        if (keys[index].frame!==to) {
            if (track.field!=="events" && keys.some(k=>k.frame===to)) {
                status.text=qsTr("A key already occupies that frame")
                return
            }
            keys[index]=Object.assign({},keys[index],{frame:to})
            keys.sort((a,b)=>a.frame-b.frame)
            if (track.field==="path") {
                const list=JSON.parse(JSON.stringify(pathPad.keys))
                list[index].time=Number((to/fps.value).toFixed(6))
                pathPad.setKeys(list.sort((a,b)=>a.time-b.time))
            }
            else if (track.field==="keys") patch({keys:keys})
            else if (track.field==="latticeKeys") patch({lattice:Object.assign({},actor.lattice,{keys:keys})})
            else if (track.field==="headTurns") patch({headTurns:keys})
            else if (track.field==="lightTracks") setLampKeys(keys)
            else edit({[track.field]:keys})
        }
        frame.value=to
        render()
    }
    Dialogs.FileDialog {
        id: cageFile
        title: qsTr("Import an Editor lattice")
        nameFilters: [qsTr("Lattice files (*.json *.lattice)"),qsTr("All files (*)")]
        onAccepted: {
            const result=DccToolsController.loadLatticeGrid(selectedFile)
            cage.message=result.error ?? ""
            if (result.grid) cage.grid=result.grid
        }
    }
    Dialogs.FileDialog {
        id: latticePicker
        title: qsTr("Choose a grayscale lattice mask")
        nameFilters: [qsTr("Weight maps (*.png *.jpg *.jpeg *.bmp)")]
        onAccepted: cage.maskPath=selectedFile.toString()
    }
    Dialog {
        id: cage
        title: qsTr("Animated lattice · frame %1").arg(frame.value)
        anchors.centerIn: parent
        modal: true
        width: Math.min(root.width-28,500)
        standardButtons: Dialog.Cancel
        property string maskPath: ""
        property var grid: null
        property string message: ""
        readonly property var keys: root.actor.lattice?.keys ?? []
        onOpened: {
            const l=root.actor.lattice ?? {}
            const key=keys.find(k=>k.frame===frame.value)
            influence.value=key?.strength ?? l.strength ?? 0.7
            speed.value=l.frequency ?? 0.24
            phase.value=l.phase ?? 0
            maskPath=root.actor.latticeMask ?? ""
            grid=l.grid ?? null
            message=""
        }
        function applyKeys(list) {
            const settings=Object.assign({},root.actor.lattice ?? {},{
                strength:influence.value,frequency:speed.value,phase:phase.value,keys:list
            })
            if (grid) settings.grid=grid
            else delete settings.grid
            root.patch({lattice:settings,latticeMask:maskPath})
            close()
            root.render()
        }
        contentItem: ColumnLayout {
            TextLabel {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: cage.grid ? qsTr("Custom cage · mesh space") :
                      qsTr("Chest expansion · use a black mask over rigid armor and white over flexible areas.")
            }
            RowLayout {
                ActionButton { text: qsTr("Import cage…"); onClicked: cageFile.open() }
                ActionButton {
                    enabled: !!cage.grid
                    text: qsTr("Use chest preset")
                    onClicked: { cage.grid=null; cage.message="" }
                }
            }
            TextLabel { visible: !!cage.message; text: cage.message; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            GridLayout {
                columns: 3
                Layout.fillWidth: true
                TextLabel { text: qsTr("Strength") }
                ValueSlider { id: influence; Layout.fillWidth: true; from: 0; to: 1; stepSize: .01 }
                TextLabel { text: Math.round(influence.value*100)+"%" }
                TextLabel { text: qsTr("Breaths / sec") }
                ValueSlider { id: speed; Layout.fillWidth: true; from: 0; to: 5; stepSize: .01 }
                TextLabel { text: speed.value.toFixed(2) }
                TextLabel { text: qsTr("Phase") }
                ValueSlider { id: phase; Layout.fillWidth: true; from: 0; to: 360; stepSize: 1 }
                TextLabel { text: Math.round(phase.value)+"°" }
            }
            RowLayout {
                ActionButton { text: qsTr("Mask…"); onClicked: latticePicker.open() }
                TextLabel {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: cage.maskPath.split("/").pop() || qsTr("No mask")
                }
                ActionButton { text: qsTr("Clear"); enabled: !!cage.maskPath; onClicked: cage.maskPath="" }
            }
            TextLabel {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: cage.keys.length ? qsTr("Keyframes override breathing. Remove all keys to resume the cycle.") :
                                        qsTr("Apply for a breathing cycle, or set two strength keys to animate manually.")
            }
            RowLayout {
                ActionButton { text: qsTr("Apply"); onClicked: cage.applyKeys(cage.keys) }
                ActionButton {
                    text: qsTr("Key strength")
                    onClicked: cage.applyKeys(root.atFrame(cage.keys,{strength:influence.value}))
                }
                ActionButton {
                    text: qsTr("Delete key")
                    enabled: cage.keys.some(k=>k.frame===frame.value)
                    onClicked: cage.applyKeys(root.atFrame(cage.keys,null))
                }
            }
            ActionButton {
                text: qsTr("Remove lattice")
                enabled: !!root.actor.lattice
                onClicked: {
                    const item=Object.assign({},root.actor)
                    delete item.lattice
                    delete item.latticeMask
                    root.edit({objects:root.scene.objects.map((o,i)=>i===root.selected ? item : o)})
                    cage.close()
                    root.render()
                }
            }
        }
    }
    Dialog {
        id: headEditor
        title: qsTr("Head turn · frame %1").arg(frame.value)
        anchors.centerIn: parent
        modal: true
        width: Math.min(root.width-32,420)
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            const keys=root.actor.headTurns ?? []
            const a=keys.filter(k=>k.frame<=frame.value).pop() ?? keys[0]
            const b=keys.find(k=>k.frame>=frame.value) ?? a
            const u=a && b.frame!==a.frame ? (frame.value-a.frame)/(b.frame-a.frame) : 0
            function sample(field) {
                const start=a?.[field] ?? 0
                return Math.round(start+((b?.[field] ?? 0)-start)*u*u*(3-2*u))
            }
            yawAngle.value=sample("yaw")
            pitchAngle.value=sample("pitch")
            rollAngle.value=sample("roll")
            spineAngle.value=sample("twist")
            breath.value=root.actor.breathing ?? 0
        }
        onAccepted: {
            root.patch({headTurns:root.atFrame(root.actor.headTurns,{
                yaw:yawAngle.value,pitch:pitchAngle.value,roll:rollAngle.value,twist:spineAngle.value
            }),breathing:breath.value})
            root.render()
        }
        contentItem: GridLayout {
            columns: 2
            TextLabel {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Angles in degrees relative to the animation. Requires a Head bone.")
            }
            TextLabel { text: qsTr("Turn (yaw)") }
            SpinBox { id: yawAngle; from: -180; to: 180; editable: true }
            TextLabel { text: qsTr("Nod (pitch)") }
            SpinBox { id: pitchAngle; from: -180; to: 180; editable: true }
            TextLabel { text: qsTr("Tilt (roll)") }
            SpinBox { id: rollAngle; from: -180; to: 180; editable: true }
            TextLabel { text: qsTr("Spine twist") }
            SpinBox { id: spineAngle; from: -180; to: 180; editable: true }
            TextLabel { text: qsTr("Breathing (whole shot)") }
            ValueSlider {
                id: breath
                from: 0; to: 5; stepSize: 0.1
                ToolTip.visible: pressed || hovered
                ToolTip.text: value.toFixed(1)+"°"
            }
        }
    }
    Dialog {
        id: lampEditor
        title: qsTr("Directional light · frame %1").arg(frame.value)
        anchors.centerIn: parent
        modal: true
        width: Math.min(root.width-32,430)
        standardButtons: Dialog.Close
        function refreshFields() {
            const key=root.lampKeys.filter(k=>k.frame<=frame.value).pop() ?? root.lampKeys[0]
            sun.text=(key?.direction ?? [-0.6,1,0.4]).join(",")
            intensity.text=(key?.color ?? [0.7,0.55,0.4]).join(",")
            warning.text=""
        }
        onOpened: refreshFields()
        contentItem: ColumnLayout {
            ThemedComboBox {
                Layout.fillWidth: true
                model: (root.scene.lightTracks ?? []).map((k,i)=>qsTr("Light %1").arg(i+1))
                    .concat((root.scene.lightTracks?.length ?? 0)<4 ? [qsTr("New light")] : [])
                currentIndex: root.lamp
                onActivated: i=>{root.lamp=i; lampEditor.refreshFields()}
            }
            TextLabel { text: qsTr("Direction to light · X, Y above horizon, Z") }
            Field { id: sun; Layout.fillWidth: true }
            TextLabel { text: qsTr("RGB intensity · 0 to 32 per channel") }
            Field { id: intensity; Layout.fillWidth: true }
            TextLabel { id: warning; Layout.fillWidth: true; wrapMode: Text.Wrap }
            RowLayout {
                ActionButton {
                    text: qsTr("Key light")
                    onClicked: {
                        const d=sun.text.split(",").map(Number), c=intensity.text.split(",").map(Number)
                        if (d.length!==3 || c.length!==3 || !d.concat(c).every(x=>Number.isFinite(x)&&Math.abs(x)<=32)
                                || d[1]<=0 || c.some(x=>x<0)) {
                            warning.text=qsTr("Check direction and intensity.")
                            return
                        }
                        root.setLampKeys(root.atFrame(root.lampKeys,{direction:d,color:c}))
                        lampEditor.close()
                        root.render()
                    }
                }
                ActionButton {
                    text: qsTr("Remove key")
                    enabled: root.lampKeys.some(k=>k.frame===frame.value)
                    onClicked: { root.setLampKeys(root.atFrame(root.lampKeys,null)); lampEditor.close() }
                }
            }
        }
    }
    function edit(change) {
        const next = JSON.parse(JSON.stringify(Object.assign({}, scene, change)))
        if (JSON.stringify(next) === JSON.stringify(scene)) return
        history = history.slice(-99).concat([scene])
        future = []; scene = next; dirty = true
    }
    function patch(change) {
        edit({objects:scene.objects.map((o,i) => i === selected ? Object.assign({},o,change) : o)})
    }
    function lens(change) {
        edit({cameras:scene.cameras.map(c => c.id === scene.camera ? Object.assign({},c,change) : c)})
    }
    function atFrame(list, value) {
        const items = (list ?? []).filter(k => k.frame !== frame.value)
        if (value) items.push(Object.assign({frame:frame.value},value))
        return items.sort((a,b)=>a.frame-b.frame)
    }
    property bool playing: false
    property var queued: []
    property bool buffering: false
    property var playbackCache: ({})
    property string cacheKey: ""
    function playFrom(first) {
        const key=JSON.stringify([file.toString(),scene])
        if (cacheKey!==key) { cacheKey=key; playbackCache={} }
        if (playbackCache[first]) {
            let i=first
            while (playbackCache[i]) {
                queued.push({number:i,source:playbackCache[i]})
                ++i
            }
        } else buffer(first)
    }
    function stopPlayback() {
        playing=false
        queued=[]
        if (buffering) DccToolsController.stopPreview(previewSession)
    }
    onSceneChanged: {
        if (playing) stopPlayback()
        lamp=Math.min(lamp, Math.max(0,(scene.lightTracks?.length ?? 0)-1))
    }
    onVisibleChanged: if (!visible) {
        stopPlayback()
        // Also end a single traced frame: the worker outlives the window otherwise.
        DccToolsController.stopPreview(previewSession)
    }
    function buffer(first) {
        const count = Math.min(120, frame.to-first+1)
        const draft = Object.assign({},scene,{_previewCount:count,_previewSession:previewSession,quality:"standard"})
        // Match the worker's bounded disk cache and avoid replaying stale paths.
        if (Object.keys(playbackCache).length+count>240) playbackCache={}
        busy = buffering = true
        status.text = qsTr("Buffering preview…")
        DccToolsController.previewScene(file,draft,first,fps.value,function(url,error,current) {
            if (current !== undefined) {
                if (root.playing) {
                    root.playbackCache[current]=url
                    root.queued.push({number:current,source:url})
                }
                return root.playing
            }
            root.busy = root.buffering = false
            status.text = root.playing ? error : ""
            if (error) root.stopPlayback()
            else if (root.playing && count===1) root.queued.push({number:first,source:url})
        })
    }
    Timer {
        interval: Math.max(1,Math.round(1000/fps.value))
        running: root.playing
        repeat: true
        onTriggered: {
            if (root.queued.length) {
                const next = root.queued.shift()
                frame.value = next.number
                preview.source = next.source
                status.text = qsTr("Preview · %1 / %2").arg(frame.value+1).arg(frame.to+1)
            } else if (!root.buffering) {
                if (frame.value>=frame.to) root.stopPlayback()
                else root.playFrom(frame.value+1)
            }
        }
    }
    function render() {
        cacheKey=""
        stopPlayback()
        // A newer request supersedes a running frame: stop it instead of waiting.
        if (busy) { pendingPreview=true; DccToolsController.stopPreview(previewSession); return }
        pendingPreview=false
        const requested=frame.value
        busy = true; status.text = qsTr("Rendering frame %1…").arg(requested)
        DccToolsController.previewScene(file, Object.assign({},scene,{_previewSession:previewSession}), frame.value, fps.value, function(url,error) {
            root.busy = false
            if (root.pendingPreview || requested!==frame.value) return
            status.text = error
            if (!error) preview.source = url
        })
    }
    Dialogs.FileDialog {
        id: languageModel
        nameFilters: ["Local language model (*.gguf)"]
        onAccepted: {
            direction.waiting = true
            direction.message = qsTr("Planning locally…")
            proposal.text = ""
            DccToolsController.proposeDirection(selectedFile, brief.text, {
                actors:root.scene.objects.filter(o=>!o.parent && o.id!==root.actor.id).map(o=>({
                    id:o.id, position:o.position ?? [0,0,0], clips:DccToolsController.sceneClips(root.file,o.asset)
                })), cameras:root.scene.cameras.map(c=>c.id),
                actor:root.actor.id, position:root.actor.position ?? [0,0,0],
                clips:direction.clips, clip:root.actor.clip ?? "", offset:root.actor.offset ?? 0,
                frames:root.scene.frames ?? 120, fps:fps.value, durationSeconds:(root.scene.frames ?? 120)/fps.value, path:root.camera.path
            },function(result,error) {
                direction.waiting = false
                direction.message = error || qsTr("Review the proposal before applying.")
                proposal.text = result
            })
        }
    }
    Dialog {
        id: direction
        objectName: "directionReview"
        title: qsTr("Local direction")
        modal: true; anchors.centerIn: parent; width: 560
        property bool waiting: false
        property string message
        readonly property var clips: DccToolsController.sceneClips(root.file, root.actor.asset ?? "")
        closePolicy: waiting ? Popup.NoAutoClose : Popup.CloseOnEscape
        function apply() {
            try {
                const d = JSON.parse(proposal.text)
                if (!Array.isArray(d.position) || d.position.length!==3 || !d.position.every(Number.isFinite)
                        || !Number.isFinite(d.offset) || Math.abs(d.offset)>3600
                        || !Number.isInteger(d.frames) || d.frames<1 || d.frames>10000
                        || typeof d.path!=="string" || !d.path.trim()
                        || (d.clip!=="" && !clips.includes(d.clip)))
                    throw Error(qsTr("Check position, offset, clip name, frames and camera path."))
                const objects = root.scene.objects.map((o,i)=>i!==root.selected ? o :
                    Object.assign({},o,{position:d.position,clip:d.clip,offset:d.offset}))
                const cameras = root.scene.cameras.map(c=>c.id!==root.scene.camera ? c :
                    Object.assign({},c,{path:d.path}))
                const next = {objects:objects,cameras:cameras,frames:d.frames}
                const changed = new Set([root.actor.id])
                for (const a of d.actors ?? []) {
                    const o=objects.find(o=>o.id===a.id && !o.parent)
                    if (!o || changed.has(a.id) || !Array.isArray(a.position) || a.position.length!==3
                            || !a.position.every(Number.isFinite) || !Number.isFinite(a.offset) || Math.abs(a.offset)>3600
                            || (a.clip!=="" && !DccToolsController.sceneClips(root.file,o.asset).includes(a.clip)))
                        throw Error(qsTr("Invalid actor or animation"))
                    objects[objects.indexOf(o)]=Object.assign({},o,{position:a.position,clip:a.clip,offset:a.offset})
                    changed.add(a.id)
                }
                for (const name of ["cuts","events"]) {
                    if (d[name]===undefined) continue
                    if (!Array.isArray(d[name])) throw Error(qsTr("Invalid track"))
                    const track=(root.scene[name]??[]).slice()
                    for (const k of d[name]) {
                        if (!Number.isInteger(k.frame) || k.frame<0 || k.frame>=d.frames)
                            throw Error(qsTr("Key outside proposed duration"))
                        if (name==="cuts" && track.some(v=>v.frame===k.frame))
                            throw Error(qsTr("A cut already exists at this frame"))
                        track.push(name==="cuts" ? {frame:k.frame,camera:k.camera} :
                            {frame:k.frame,type:k.type,position:k.position,emitter:k.emitter ?? undefined,seed:k.frame})
                    }
                    next[name]=track.sort((a,b)=>a.frame-b.frame)
                }
                const error = DccToolsController.checkDirection(Object.assign({},root.scene,next))
                if (error) throw Error(error)
                root.edit(next)
                close()
            } catch(e) { message = e.toString() }
        }
        contentItem: ColumnLayout {
            TextLabel { text: qsTr("Actor %1 · Camera %2").arg(root.actor.id ?? "").arg(root.scene.camera) }
            Field { id: brief; Layout.fillWidth: true; enabled: !direction.waiting; placeholderText: qsTr("Describe staging, timing and camera movement") }
            ActionButton { text: qsTr("Propose with GGUF…"); enabled: !!brief.text.trim() && !direction.waiting; onClicked: languageModel.open() }
            ScrollView {
                Layout.fillWidth: true; Layout.preferredHeight: 220
                TextArea { id: proposal; objectName: "directionProposal"; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap; enabled: !direction.waiting }
            }
            TextLabel { Layout.fillWidth: true; text: direction.message; wrapMode: Text.Wrap }
            RowLayout {
                ActionButton { text: qsTr("Discard"); enabled: !direction.waiting; onClicked: direction.close() }
                ActionButton { text: qsTr("Apply to unsaved scene"); enabled: !!proposal.text && !direction.waiting; onClicked: direction.apply() }
            }
        }
    }
    Dialogs.FileDialog {
        id: openFile
        nameFilters: ["QtMesh scene (*.qmscene)"]
        onAccepted: root.load(selectedFile)
    }
    Dialogs.FileDialog {
        id: destination
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "qmscene"
        nameFilters: ["QtMesh scene (*.qmscene)"]
        onAccepted: root.save(selectedFile)
    }
    Dialogs.FileDialog {
        id: heightPicker
        title: qsTr("Choose grayscale height map")
        nameFilters: [qsTr("Height maps (*.png *.jpg *.jpeg *.bmp)")]
        onAccepted: root.patch({heightMap:selectedFile.toString(), displacement:root.actor.displacement || 0.01})
    }
    Dialogs.FileDialog {
        id: asset
        property bool replace: false
        nameFilters: ["Models (*.glb *.gltf *.mesh *.obj *.fbx)"]
        onAccepted: {
            if (replace) root.patch({asset:selectedFile.toString()})
            else {
                let i = root.scene.objects.length + 1
                while (root.scene.objects.some(o => o.id === "Object"+i)) ++i
                root.edit({objects:root.scene.objects.concat([{asset:selectedFile.toString(),id:"Object"+i}])})
                root.selected = root.scene.objects.length-1
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 10; spacing: 8
        RowLayout {
            spacing: 6
            Heading { text: "QtMesh Cinematic"; Layout.fillWidth: false; Layout.leftMargin: 4; Layout.rightMargin: 6; Layout.topMargin: 0 }
            ActionButton { text: qsTr("Open…"); enabled: !root.dirty; onClicked: openFile.open() }
            ActionButton { text: qsTr("Save"); onClicked: root.file.toString() ? root.save(root.file) : destination.open() }
            ActionButton {
                text: qsTr("Undo"); enabled: !!root.history.length
                onClicked: {
                    root.future = root.future.concat([root.scene])
                    root.scene = root.history[root.history.length-1]
                    root.history = root.history.slice(0,-1); root.dirty = true; root.selected = 0
                }
            }
            ActionButton {
                text: qsTr("Redo"); enabled: !!root.future.length
                onClicked: {
                    root.history = root.history.concat([root.scene])
                    root.scene = root.future[root.future.length-1]
                    root.future = root.future.slice(0,-1); root.dirty = true; root.selected = 0
                }
            }
            ActionButton {
                text: qsTr("Direct…")
                enabled: !!root.actor.id
                onClicked: { proposal.text = ""; direction.message = ""; direction.open() }
            }
            Item { Layout.fillWidth: true }
            TextLabel { text: qsTr("Frames") }
            SpinBox { from: 1; to: 10000; editable: true; value: root.scene.frames ?? 120; onValueModified: root.edit({frames:value}) }
            TextLabel { text: qsTr("fps") }
            SpinBox { id: fps; from: 1; to: 240; editable: true; value: root.scene.fps ?? 24; onValueModified: root.edit({fps:value}) }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8
            Side {
                Layout.preferredWidth: 286; Layout.fillHeight: true
                Heading { text: qsTr("Actors") }
                RowLayout {
                    ActionButton { text: qsTr("Add model…"); onClicked: { asset.replace = false; asset.open() } }
                    ActionButton { text: qsTr("Relink…"); enabled: !!root.actor.id; onClicked: { asset.replace = true; asset.open() } }
                }
                ListView {
                    Layout.fillWidth: true; Layout.preferredHeight: Math.max(64, Math.min(150, contentHeight)); clip: true
                    model: root.scene.objects
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        highlighted: index === root.selected
                        text: modelData.id + " · " + modelData.asset.split("/").pop()
                        implicitHeight: 28
                        font.pixelSize: 12
                        contentItem: TextLabel { text: parent.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
                        background: Rectangle {
                            radius: 4
                            color: parent.highlighted ? colors.base : parent.hovered ? colors.light : "transparent"
                            border.color: parent.highlighted ? colors.accent : "transparent"
                        }
                        onClicked: root.selected = index
                    }
                }
                Heading { text: root.actor.id ? qsTr("Actor · %1").arg(root.actor.id) : qsTr("Actor") }
                GridLayout {
                    Layout.fillWidth: true; columnSpacing: 8; rowSpacing: 6
                    columns: 2; enabled: !!root.actor.id
                    TextLabel { text: qsTr("Material") }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        readonly property var modes: ["original","albedo","packedPbr","packedPbrNormal"]
                        model: [qsTr("Original"),qsTr("Lit base color"),qsTr("Packed PBR"),qsTr("Packed PBR + normals")]
                        currentIndex: modes.indexOf(root.actor.surfaceMode ?? "original")
                        onActivated: i => root.patch({surfaceMode:modes[i]})
                    }
                    TextLabel {
                        visible: reflectionLevel.visible
                        text: qsTr("Reflections")
                    }
                    ValueSlider {
                        id: reflectionLevel
                        visible: (root.actor.surfaceMode ?? "").startsWith("packedPbr")
                        Layout.fillWidth: true
                        from: 0; to: 2; stepSize: 0.01
                        value: root.actor.reflections ?? root.scene.look?.reflections ?? 1
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: qsTr("HDR reflections · %1 · double-click to inherit").arg(value.toFixed(2))
                        TapHandler { onDoubleTapped: root.patch({reflections:undefined}) }
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.reflections ?? root.scene.look?.reflections ?? 1))
                            root.patch({reflections:value})
                        onMoved: if (!pressed) root.patch({reflections:value})
                    }
                    TextLabel {
                        visible: rayControl0.visible
                        text: qsTr("Ray reflection")
                    }
                    ValueSlider {
                        id: rayControl0
                        visible: (root.scene.look?.tracing ?? "raster")!=="raster"
                        Layout.fillWidth: true
                        from: 0; to: 1; stepSize: .01
                        value: root.actor.rayReflection ?? 0
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: value.toFixed(2)
                        onMoved: if (!pressed) root.patch({rayReflection:value})
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.rayReflection ?? 0))
                            root.patch({rayReflection:value})
                    }
                    TextLabel {
                        visible: rayControl1.visible
                        text: qsTr("Ray roughness")
                    }
                    ValueSlider {
                        id: rayControl1
                        visible: (root.scene.look?.tracing ?? "raster")!=="raster"
                        Layout.fillWidth: true
                        from: 0; to: 1; stepSize: .01
                        value: root.actor.rayRoughness ?? .15
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: value.toFixed(2)
                        onMoved: if (!pressed) root.patch({rayRoughness:value})
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.rayRoughness ?? .15))
                            root.patch({rayRoughness:value})
                    }
                    TextLabel {
                        visible: rayControl2.visible
                        text: qsTr("Ray emission")
                    }
                    ValueSlider {
                        id: rayControl2
                        visible: (root.scene.look?.tracing ?? "raster")!=="raster"
                        Layout.fillWidth: true
                        from: 0; to: 64; stepSize: .1
                        value: root.actor.rayEmission ?? 1
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: value.toFixed(2)
                        onMoved: if (!pressed) root.patch({rayEmission:value})
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.rayEmission ?? 1))
                            root.patch({rayEmission:value})
                    }
                    TextLabel {
                        visible: scatter.visible
                        text: qsTr("Scatter distance")
                    }
                    ValueSlider {
                        id: scatter
                        visible: root.scene.look?.tracing==="path"
                        Layout.fillWidth: true
                        from: 0; to: 1; stepSize: .001
                        value: root.actor.scatterDistance ?? 0
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: qsTr("Closed meshes only · %1 scene units").arg(value.toFixed(3))
                        onMoved: if (!pressed) root.patch({scatterDistance:value})
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.scatterDistance ?? 0))
                            root.patch({scatterDistance:value})
                    }
                    TextLabel { text: qsTr("Surface polish") }
                    ValueSlider {
                        Layout.fillWidth: true
                        from: 0; to: 1; stepSize: 0.01
                        enabled: (root.actor.surfaceMode ?? "original") === "original"
                        value: root.actor.polish ?? 0
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: qsTr("Legacy material highlights · 0 keeps the original · %1%").arg(Math.round(value*100))
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.polish ?? 0))
                            root.patch({polish:value})
                        onMoved: if (!pressed) root.patch({polish:value})
                    }
                    ActionButton { text: qsTr("Height map…"); onClicked: heightPicker.open() }
                    RowLayout {
                        Layout.fillWidth: true
                        TextLabel {
                            Layout.fillWidth: true
                            elide: Text.ElideMiddle
                            text: root.actor.heightMap?.split("/").pop() || qsTr("None")
                        }
                        ActionButton {
                            visible: !!root.actor.heightMap
                            text: qsTr("Clear")
                            onClicked: root.patch({heightMap:"", displacement:0})
                        }
                    }
                    TextLabel { text: qsTr("Displacement") }
                    ValueSlider {
                        Layout.fillWidth: true
                        enabled: !!root.actor.heightMap
                        from: -0.1; to: 0.1; stepSize: 0.001
                        value: root.actor.displacement ?? 0
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: qsTr("%1% of mesh height · black stays fixed").arg((value*100).toFixed(1))
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.displacement ?? 0))
                            root.patch({displacement:value})
                        onMoved: if (!pressed) root.patch({displacement:value})
                    }
                    TextLabel { text: qsTr("Deformation") }
                    ActionButton {
                        objectName: "cinematicLattice"
                        text: root.actor.lattice ? qsTr("Edit lattice…") : qsTr("Animate lattice…")
                        enabled: !(root.actor.bannerWind>0) && !root.playing
                        onClicked: cage.open()
                    }
                    TextLabel { text: qsTr("Banner wind") }
                    ValueSlider {
                        Layout.fillWidth: true
                        from: 0; to: 2; stepSize: 0.05
                        enabled: !root.actor.clip && !root.actor.lattice
                        value: root.actor.bannerWind ?? 0
                        ToolTip.visible: hovered || pressed
                        ToolTip.text: qsTr("Static upright banners · pins top and center pole · %1%").arg(Math.round(value*100))
                        onPressedChanged: if (!pressed && enabled && value !== (root.actor.bannerWind ?? 0))
                            root.patch({bannerWind:value})
                        onMoved: if (!pressed) root.patch({bannerWind:value})
                    }
                    TextLabel { text: qsTr("Clip") }
                    ComboBox {
                        Layout.fillWidth: true
                        editable: true
                        implicitHeight: 28
                        background: Rectangle {
                            implicitWidth: 120
                            radius: 5
                            color: colors.base
                            border.color: parent.activeFocus || parent.hovered ? colors.accent : colors.mid
                        }
                        model: [""].concat(DccToolsController.sceneClips(root.file,root.actor.asset ?? ""))
                        currentIndex: model.indexOf(root.actor.clip ?? "")
                        editText: root.actor.clip ?? ""
                        onActivated: root.patch({clip:currentText, bannerWind:0})
                        onAccepted: root.patch({clip:editText, bannerWind:0})
                    }
                    TextLabel { text: qsTr("Blend to") }
                    Field { Layout.fillWidth: true; text: root.actor.blendClip ?? ""; placeholderText: qsTr("Second clip"); onEditingFinished: root.patch({blendClip:text}) }
                    TextLabel { text: qsTr("Start (s)") }
                    Field { Layout.fillWidth: true; text: root.actor.blendStart ?? 0; validator: DoubleValidator {} onEditingFinished: root.patch({blendStart:Number(text)}) }
                    TextLabel { text: qsTr("Blend (s)") }
                    Field {
                        Layout.fillWidth: true
                        text: root.actor.blendSeconds ?? 0.3
                        validator: DoubleValidator { bottom: 0.001; top: 3600; locale: "C" }
                        onEditingFinished: if (acceptableInput) root.patch({blendSeconds:Number(text)})
                    }
                    TextLabel { text: qsTr("Parent") }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        model: ["—"].concat(root.scene.objects.slice(0,root.selected).map(o=>o.id))
                        currentIndex: Math.max(0,model.indexOf(root.actor.parent))
                        onActivated: i => root.patch({parent:i ? currentText : undefined, bone:undefined})
                    }
                    TextLabel { text: qsTr("Bone") }
                    Field { Layout.fillWidth: true; enabled: !!root.actor.parent; text: root.actor.bone ?? ""; onEditingFinished: root.patch({bone:text || undefined}) }
                    TextLabel { text: qsTr("Offset (s)") }
                    Field { Layout.fillWidth: true; text: root.actor.offset ?? 0; validator: DoubleValidator {} onEditingFinished: root.patch({offset:Number(text)}) }
                }
                Heading { text: qsTr("Animation") }
                RowLayout {
                    ActionButton {
                        text: qsTr("Key head turn…")
                        enabled: !!root.actor.id && !root.playing
                        onClicked: headEditor.open()
                    }
                    ActionButton {
                        text: qsTr("Delete turn")
                        enabled: (root.actor.headTurns ?? []).some(k=>k.frame===frame.value)
                        onClicked: {
                            root.patch({headTurns:root.atFrame(root.actor.headTurns,null)})
                            root.render()
                        }
                    }
                }
                CheckBox { enabled: !!root.actor.id; text: qsTr("Loop clip"); checked: root.actor.loop ?? true; onClicked: root.patch({loop:checked}) }
                CheckBox { enabled: !!root.actor.id; text: qsTr("Spark collider"); checked: root.actor.collider ?? false; onClicked: root.patch({collider:checked}) }
                RowLayout {
                    ActionButton {
                        text: qsTr("Key transform")
                        enabled: !!root.actor.id
                        onClicked: root.patch({keys:root.atFrame(root.actor.keys,{
                            position:root.actor.position ?? [0,0,0],rotation:root.actor.rotation ?? [0,0,0],
                            scale:root.actor.scale ?? [1,1,1]})})
                    }
                    ActionButton {
                        text: qsTr("Delete key")
                        enabled: (root.actor.keys ?? []).some(k=>k.frame===frame.value)
                        onClicked: root.patch({keys:root.atFrame(root.actor.keys,null)})
                    }
                }
                Repeater {
                    model: ["position","rotation","scale"]
                    delegate: RowLayout {
                        required property string modelData
                        Layout.fillWidth: true
                        TextLabel { text: modelData; Layout.preferredWidth: 68 }
                        Field {
                            enabled: !!root.actor.id
                            Layout.fillWidth: true
                            text: (root.actor[modelData] ?? (modelData==="scale" ? [1,1,1] : [0,0,0])).join(", ")
                            onEditingFinished: {
                                const values = text.split(",").map(Number)
                                if (values.length===3 && values.every(Number.isFinite)) root.patch({[modelData]:values})
                                else status.text = qsTr("Enter three comma-separated numbers")
                            }
                        }
                    }
                }
            }
            Panel {
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumWidth: 300
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 10; spacing: 7
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Heading { text: qsTr("Preview"); Layout.topMargin: 0 }
                        CheckBox { id: guides; text: qsTr("Thirds") }
                        CheckBox {
                            text: qsTr("Fine AA")
                            checked: root.scene.quality === "fine"
                            onClicked: root.edit({quality:checked ? "fine":"standard"})
                        }
                        ActionButton { text: qsTr("Look…"); enabled: !root.busy; onClicked: looks.open() }
                    }
                    Rectangle {
                        Layout.fillHeight: true; Layout.fillWidth: true; color: "#14181d"; radius: 4; clip: true
                        Image { id: preview; objectName:"cinematicImage"; anchors.fill: parent; fillMode: Image.PreserveAspectFit; cache: false }
                        Item {
                            anchors.centerIn: parent
                            visible: guides.checked && preview.status === Image.Ready
                            width: preview.paintedWidth; height: preview.paintedHeight
                            Repeater {
                                model: 4
                                Rectangle {
                                    required property int index
                                    color: "#88ffffff"
                                    x: index<2 ? parent.width*(index+1)/3 : 0
                                    y: index<2 ? 0 : parent.height*(index-1)/3
                                    width: index<2 ? 1 : parent.width
                                    height: index<2 ? parent.height : 1
                                }
                            }
                        }
                        Rectangle {
                            id: pathPad
                            clip: true
                            visible: showPath.checked
                            anchors.fill: parent
                            color: "#da111921"
                            property real span: 12
                            readonly property var keys: (root.camera.path ?? "").split(";").map(k=>{
                                const pair=k.split(":"), parts=(pair[1]??"").split(">")
                                return {time:Number(pair[0]),p:parts[0].split(",").map(Number),target:(parts[1]??"").split(",").map(Number)}
                            })
                            readonly property bool valid: keys.every(k=>Number.isFinite(k.time) && k.p.length===3 &&
                                    k.target.length===3 && k.p.concat(k.target).every(Number.isFinite))
                            function coord(x) { return x*Math.min(width,height)/span }
                            function setKeys(items) {
                                root.lens({path:items.map(k=>k.time+":"+k.p.join(",")+">"+k.target.join(",")).join(";")})
                            }
                            Canvas {
                                id: plan
                                anchors.fill: parent
                                Connections {
                                    target: pathPad
                                    function onKeysChanged() { plan.requestPaint() }
                                    function onSpanChanged() { plan.requestPaint() }
                                }
                                onPaint: {
                                    const c=getContext("2d")
                                    c.clearRect(0,0,width,height)
                                    if (!pathPad.valid) return
                                    c.lineWidth=2
                                    for (const field of ["p","target"]) {
                                        c.strokeStyle=field==="p" ? "#58b6ff" : "#ffa83b"
                                        c.beginPath()
                                        pathPad.keys.forEach((k,i)=>{
                                            const x=width/2+pathPad.coord(k[field][0]), y=height/2+pathPad.coord(k[field][2])
                                            if (!i) c.moveTo(x,y)
                                            else c.lineTo(x,y)
                                        })
                                        c.stroke()
                                    }
                                }
                            }
                            Repeater {
                                model: pathPad.valid ? pathPad.keys.length*2 : 0
                                delegate: Rectangle {
                                    id: handle
                                    required property int index
                                    readonly property int key: Math.floor(index/2)
                                    readonly property string field: index%2 ? "target" : "p"
                                    readonly property var point: pathPad.keys[key]?.[field] ?? [0,0,0]
                                    property point shift: Qt.point(0,0)
                                    x: pathPad.width/2+pathPad.coord(point[0])-7+shift.x
                                    y: pathPad.height/2+pathPad.coord(point[2])-7+shift.y
                                    width: 14; height: 14; radius: 7
                                    color: index%2 ? "#ffa83b" : "#58b6ff"
                                    border.color: "white"
                                    MouseArea {
                                        anchors.fill: parent
                                        property point start
                                        onPressed: mouse=>{ start=mapToItem(pathPad,mouse.x,mouse.y) }
                                        onPositionChanged: mouse=>{
                                            if (!pressed) return
                                            const now=mapToItem(pathPad,mouse.x,mouse.y)
                                            handle.shift=Qt.point(now.x-start.x,now.y-start.y)
                                        }
                                        onCanceled: handle.shift=Qt.point(0,0)
                                        onReleased: {
                                            const list=JSON.parse(JSON.stringify(pathPad.keys))
                                            const p=list[handle.key][handle.field]
                                            p[0]=Number((p[0]+handle.shift.x/pathPad.coord(1)).toFixed(3))
                                            p[2]=Number((p[2]+handle.shift.y/pathPad.coord(1)).toFixed(3))
                                            frame.value=Math.round(list[handle.key].time*fps.value)
                                            handle.shift=Qt.point(0,0)
                                            pathPad.setKeys(list)
                                        }
                                    }
                                }
                            }
                            RowLayout {
                                anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter
                                ActionButton {
                                    text: qsTr("Key here")
                                    enabled: pathPad.valid && !pathPad.keys.some(k=>Math.round(k.time*fps.value)===frame.value)
                                    onClicked: {
                                        const list=JSON.parse(JSON.stringify(pathPad.keys))
                                        const t=frame.value/fps.value
                                        const near=list.reduce((a,b)=>Math.abs(a.time-t)<Math.abs(b.time-t)?a:b)
                                        list.push({time:Number(t.toFixed(6)),p:near.p,target:near.target})
                                        pathPad.setKeys(list.sort((a,b)=>a.time-b.time))
                                    }
                                }
                                ActionButton {
                                    text: qsTr("Remove")
                                    enabled: pathPad.valid && pathPad.keys.length>1 &&
                                             pathPad.keys.some(k=>Math.round(k.time*fps.value)===frame.value)
                                    onClicked: {
                                        const list=pathPad.keys.slice()
                                        list.splice(list.findIndex(k=>Math.round(k.time*fps.value)===frame.value),1)
                                        pathPad.setKeys(list)
                                    }
                                }
                                TextLabel { text: pathPad.valid ? qsTr("Blue camera / orange target") : qsTr("Check the path format"); color:"white" }
                                ActionButton { text:"−"; onClicked:pathPad.span=Math.min(10000,pathPad.span*2) }
                                ActionButton { text:"+"; onClicked:pathPad.span=Math.max(1,pathPad.span/2) }
                            }
                        }
                        TextLabel { anchors.centerIn: parent; visible: !showPath.checked && !preview.source.toString(); text: qsTr("Add models and preview a frame"); color: "#cad4de" }
                    }
                }
            }
            Side {
                Layout.preferredWidth: 286; Layout.fillHeight: true
                Heading { text: qsTr("Camera") }
                RowLayout {
                    Layout.fillWidth: true
                    ThemedComboBox {
                        Layout.fillWidth: true
                        model: root.scene.cameras.map(c=>c.id)
                        currentIndex: model.indexOf(root.scene.camera)
                        onActivated: root.edit({camera:currentText})
                    }
                    ActionButton {
                        text: qsTr("Add camera")
                        onClicked: {
                            let i = root.scene.cameras.length+1
                            while (root.scene.cameras.some(c=>c.id==="Camera"+i)) ++i
                            const c = Object.assign({},root.camera,{id:"Camera"+i})
                            root.edit({cameras:root.scene.cameras.concat([c]),camera:c.id})
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextLabel { text: qsTr("FOV") }
                    SpinBox { from: 2; to: 160; value: root.camera.fov ?? 45; onValueModified: root.lens({fov:value}) }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        model: [qsTr("Smooth"),qsTr("Linear"),qsTr("Spline")]
                        currentIndex: root.camera.spline ? 2 : root.camera.linear ? 1 : 0
                        onActivated: i => root.lens({linear:i===1, spline:i===2})
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ThemedComboBox {
                        Layout.fillWidth: true
                        model: [qsTr("No tracking")].concat(root.scene.objects.map(o=>o.id))
                        currentIndex: Math.max(0,model.indexOf(root.camera.track))
                        onActivated: i => root.lens({track:i ? currentText : undefined})
                    }
                }
                Field {
                    Layout.fillWidth: true
                    text: root.camera.path ?? ""
                    placeholderText: qsTr("Seconds:x,y,z>target x,y,z · separate keys with ;")
                    onEditingFinished: root.lens({path:text})
                }
                RowLayout {
                    Layout.fillWidth: true
                    CheckBox { id: showPath; text: qsTr("Path map") }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton {
                        text: qsTr("Cut here")
                        onClicked: root.edit({cuts:root.atFrame(root.scene.cuts,{camera:root.scene.camera})})
                    }
                    ActionButton {
                        text: qsTr("Remove cut")
                        enabled: (root.scene.cuts ?? []).some(k=>k.frame===frame.value)
                        onClicked: root.edit({cuts:root.atFrame(root.scene.cuts,null)})
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextLabel { text: qsTr("Orbit °/s") }
                    SpinBox {
                        editable: true; from: -360; to: 360; value: root.camera.orbit ?? 0
                        onValueModified: root.lens({orbit:value})
                    }
                }
                Heading { text: qsTr("Lighting") }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton { text: qsTr("Light keys…"); onClicked: lampEditor.open() }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton {
                        text: qsTr("Copy Editor lights")
                        onClicked: root.edit({lights:DccToolsController.cinematicLights()})
                    }
                    ActionButton {
                        text: qsTr("Studio lights")
                        enabled: !!root.scene.lights
                        onClicked: root.edit({lights:undefined})
                    }
                }
                Heading { text: qsTr("Effects") }
                GridLayout {
                    id: effects
                    Layout.fillWidth: true; columns: 2; columnSpacing: 6; rowSpacing: 6
                    readonly property var hits: (root.scene.events ?? []).filter(k=>k.frame===frame.value)
                    readonly property var hit: hits[effectKey.currentIndex] ?? null
                    function update(value) {
                        const list=(root.scene.events ?? []).slice()
                        const i=list.indexOf(hit)
                        if (i>=0) {
                            if (value) list[i]=Object.assign({},hit,value)
                            else list.splice(i,1)
                        } else if (value) list.push(value)
                        root.edit({events:list.sort((a,b)=>a.frame-b.frame)})
                    }
                    ThemedComboBox {
                        id: effectKey
                        visible: effects.hits.length>0
                        Layout.fillWidth: true
                        model: effects.hits.map((k,i)=>String(i+1)).concat(["+"])
                        onModelChanged: currentIndex=0
                    }
                    ThemedComboBox {
                        id: preset
                        model: ["impact","sparks","smoke","fire","dust","embers","emberField","magic","trail"]
                        currentIndex: model.indexOf(effects.hit?.type ?? "impact")
                    }
                    ThemedComboBox {
                        id: emitter
                        model: [qsTr("World")].concat(root.scene.objects.map(o=>o.id))
                        currentIndex: Math.max(0,model.indexOf(effects.hit?.emitter))
                    }
                    Field {
                        id: impact
                        Layout.fillWidth: true
                        placeholderText: qsTr("x,y,z")
                        text: effects.hit?.position.join(",") ?? ""
                    }
                    ActionButton {
                        text: qsTr("Set FX")
                        onClicked: {
                            const xyz = impact.text.split(",").map(Number)
                            if (xyz.length===3 && xyz.every(Number.isFinite))
                                effects.update({frame:frame.value,type:preset.currentText,
                                    emitter:emitter.currentIndex ? emitter.currentText : undefined,
                                    position:xyz,seed:effects.hit?.seed ?? frame.value+effects.hits.length})
                            else status.text = qsTr("Enter a position as x,y,z")
                        }
                    }
                    ActionButton {
                        text: qsTr("Clear FX")
                        enabled: !!effects.hit
                        onClicked: effects.update(null)
                    }
                }
            }
        }
        Panel {
            Layout.fillWidth: true
            implicitHeight: timeline.implicitHeight + 20
            ColumnLayout {
                id: timeline
                anchors.fill: parent; anchors.margins: 10; spacing: 4
                Heading {
                    Layout.topMargin: 0
                    text: qsTr("Timeline  ·  %1 frames  ·  %2 fps").arg(root.scene.frames ?? 120).arg(fps.value)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Repeater {
                        model: [
                            {name:root.actor.id ?? qsTr("Transform"),field:"keys",keys:root.actor.keys ?? [],tint:"#57c78d"},
                            {name:qsTr("Lattice"),field:"latticeKeys",keys:root.actor.lattice?.keys ?? [],tint:"#6adadb"},
                            {name:qsTr("Head turn"),field:"headTurns",keys:root.actor.headTurns ?? [],tint:"#d5a6ff"},
                            {name:qsTr("Camera"),field:"path",keys:pathPad.valid ? pathPad.keys.map(k=>({frame:Math.round(k.time*fps.value)})) : [],tint:"#76e3ef"},
                            {name:qsTr("Cuts"),field:"cuts",keys:root.scene.cuts ?? [],tint:"#58b6ff"},
                            {name:qsTr("Effects"),field:"events",keys:root.scene.events ?? [],tint:"#ffa83b"},
                            {name:qsTr("Light %1").arg(root.lamp+1),field:"lightTracks",keys:root.lampKeys,tint:"#dec0fc"}
                        ]
                        delegate: RowLayout {
                            id: track
                            required property var modelData
                            Layout.fillWidth: true
                            TextLabel { Layout.preferredWidth: 80; elide: Text.ElideRight; text: track.modelData.name }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 18
                                color: "#1c242d"
                                radius: 3
                                Rectangle {
                                    x: 6+(parent.width-12)*frame.value/Math.max(1,frame.to)
                                    width: 1; height: parent.height; color: "#aac8de"
                                }
                                Repeater {
                                    model: track.modelData.keys
                                    delegate: Item {
                                        id: marker
                                        required property var modelData
                                        required property int index
                                        width: 12; height: 18
                                        visible: modelData.frame <= frame.to
                                        property real dragOffset: 0
                                        x: Math.max(0,Math.min(parent.width-width,
                                            (parent.width-width)*modelData.frame/Math.max(1,frame.to)+dragOffset))
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 8; height: 8; rotation: 45
                                            color: track.modelData.tint
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.SizeHorCursor
                                            property real origin
                                            onPressed: mouse => { root.stopPlayback(); origin=mapToItem(marker.parent,mouse.x,0).x }
                                            onPositionChanged: mouse => {
                                                if (pressed) marker.dragOffset=mapToItem(marker.parent,mouse.x,0).x-origin
                                            }
                                            onCanceled: marker.dragOffset=0
                                            onReleased: {
                                                const to=Math.round(marker.x*frame.to/Math.max(1,marker.parent.width-marker.width))
                                                marker.dragOffset=0
                                                root.retime(track.modelData,marker.index,to)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                RowLayout {
                    ValueSlider {
                        Layout.fillWidth: true; from: 0; to: frame.to; stepSize: 1; value: frame.value
                        onMoved: { root.stopPlayback(); frame.value = Math.round(value) }
                        onPressedChanged: if (!pressed) root.render()
                    }
                    SpinBox { id: frame; objectName:"cinematicFrame"; editable:true; from:0; to: (root.scene.frames ?? 120)-1 }
                    ActionButton {
                        objectName: "cinematicPlay"
                        text: root.playing ? qsTr("Stop") : qsTr("Play")
                        enabled: root.playing || !root.busy
                        onClicked: {
                            if (root.playing) { root.stopPlayback(); return }
                            root.playing=true
                            root.playFrom(frame.value===frame.to ? 0 : frame.value)
                        }
                    }
                    ActionButton { text: qsTr("Preview"); enabled: !root.busy; onClicked: root.render() }
                }
            }
        }
        Caption { id: status; Layout.fillWidth: true; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight }
    }
}
