import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

Rectangle {
    id: root
    color: colors.window
    EditorPalette { id: colors }
    objectName: "studioView"
    readonly property var session: studioSession
    readonly property var doc: session.project
    readonly property bool opened: !!session.file
    readonly property var shots: doc.shots ?? []
    property int current: 0
    property int person: 0
    property string language: "en-US"
    readonly property var shot: shots[current] ?? null
    readonly property var cast: doc.characters ?? []
    readonly property var character: cast[person] ?? null
    readonly property var line: shot?.lines[language] ?? ({})
    readonly property var takes: shot?.takes ?? []
    property int review: -1
    readonly property var take: takes[review] ?? null
    readonly property var latest: doc.exports?.[doc.exports.length - 1] ?? null
    readonly property var generation: shot?.generation ?? ({})
    readonly property string backend: generation.provider ?? ""
    readonly property bool cinematic: backend === "qtmesh.cinematic"
    readonly property bool sceneSource: /\.qmscene$/i.test(shot?.source ?? "")
    readonly property bool cycles: backend === "blender.cycles"
    readonly property bool blendScene: /\.blend$/i.test(shot?.source ?? "")
    readonly property bool blendInput: /\.(blend|glb|gltf|obj)$/i.test(shot?.source ?? "")
    readonly property var blender: generation.blender ?? ({})
    readonly property bool neural: !!backend && !cycles && !cinematic && !backend.startsWith("ffmpeg.")
    function editBlender(patch) { generationEdit({blender: Object.assign({}, blender, patch)}) }
    readonly property bool imageCondition: backend.endsWith(".i2v")
    readonly property bool meshSource: /\.(glb|gltf|mesh|obj)$/i.test(shot?.source ?? "")
    readonly property bool clipSource: /\.(mov|mp4|mkv)$/i.test(shot?.source ?? "")
    readonly property var profile: studioModels.models.find(m => backend === m.id + ".t2v" || backend === m.id + ".i2v")
    readonly property bool wan: profile?.id === "wan2.2-5b"
    readonly property var presets: studioModels.presets(profile?.id ?? "", doc.settings?.width ?? 0, doc.settings?.height ?? 0)
    readonly property int selectedSize: generation.size ?? (generation.large !== undefined
        ? (generation.large ? 640 : 384) : profile?.defaultSize ?? 384)
    readonly property int sizeIndex: presets.findIndex(p => p.size === selectedSize)
    readonly property int steps: generation.steps ?? presets[sizeIndex]?.steps ?? 12
    function generationEdit(patch) { edit({generation: Object.assign({}, generation, patch)}) }
    property string preview: ""
    function playMovie(file) {
        preview = file
        Qt.callLater(() => {
            if (player.item) player.item.play()
            else session.reveal(file)
        })
    }
    readonly property string movie: preview || take?.file || ""
    readonly property var formats: ["640 × 360", "1280 × 720", "1920 × 1080", "720 × 1280", "720 × 720"]
    readonly property var deliveries: [
        [qsTr("Steam trailer"), 1920, 1080, 30], [qsTr("YouTube"), 1920, 1080, 30],
        [qsTr("YouTube Shorts"), 1080, 1920, 30], [qsTr("Instagram Reels"), 1080, 1920, 30],
        [qsTr("TikTok"), 1080, 1920, 30], [qsTr("Education"), 1280, 720, 30],
        [qsTr("Square"), 1080, 1080, 30]
    ]
    readonly property var motions: ["Fit", "Push in", "Pull out"]
    readonly property var locales: ["en-US", "pt-BR", "de", "ru", "fr", "pl", "tr", "es", "it"]
    readonly property var audioPacks: studioModels.audioPacks
    readonly property bool hasWhisper: audioPacks.some(pack => pack.id === "whisper" && pack.installed)
    readonly property var voiceChoices: opened && audioPacks.length ? session.voices(language) : []
    readonly property var narrator: doc.tracks ? session.narrator(language) : ({})
    readonly property int narratorIndex: voiceChoices.findIndex(v => v.provider === narrator.provider && v.voice === narrator.voice)
    function editTracks(patch) {
        session.edit("", 0, {tracks: Object.assign({}, doc.tracks, patch)})
    }
    // Multitrack audio (docs/studio/audio.md): project-level tracks mixed on export.
    function editAudio(patch) {
        session.edit("", 0, {audio: Object.assign({}, doc.audio ?? {}, patch)})
    }
    function editAudioTrack(index, patch) {
        let tracks = (doc.audio?.tracks ?? []).slice()
        if (patch === null) tracks.splice(index, 1)
        else tracks[index] = Object.assign({}, tracks[index], patch)
        editAudio({tracks: tracks})
    }
    function editAudioClip(index, patch) {
        let clips = (doc.audio?.tracks?.[index]?.clips ?? [{}]).slice()
        clips[0] = Object.assign({}, clips[0], patch)
        editAudioTrack(index, {clips: clips})
    }
    function addAudioTrack(file) {
        let tracks = (doc.audio?.tracks ?? []).slice()
        let n = tracks.length + 1
        while (tracks.some(t => t.id === "track " + n)) ++n
        tracks.push({id: "track " + n, kind: "music", volume: 1, clips: [{file: file, start: 0}]})
        editAudio({tracks: tracks})
    }
    function editNarrator(patch) {
        voicePlayer.item?.stop()
        let narrators = Object.assign({}, doc.tracks.narrators)
        narrators[language] = Object.assign({}, narrator, patch)
        editTracks({narrators: narrators})
    }
    onLanguageChanged: voicePlayer.item?.stop()
    Loader {
        id: voicePlayer
        active: root.opened && root.visible && studioPreviewAvailable
        source: "VoicePreview.qml"
        onLoaded: item.failed.connect(file => root.session.openSample(file))
    }
    function edit(patch) { session.edit("shots", current, patch) }
    function editPerson(patch) { session.edit("characters", person, patch) }
    function editLine(patch) {
        let lines = Object.assign({}, shot.lines)
        lines[language] = Object.assign({}, line, patch)
        edit({lines: lines})
    }
    function select(i) {
        voicePlayer.item?.stop()
        root.forceActiveFocus()
        current = Math.max(0, Math.min(i, shots.length - 1))
        preview = ""
        review = takes.findIndex(t => t.id === shot?.selected)
        if (review < 0) review = takes.length - 1
    }
    function arrange(action) { select(session.arrange(action, current)) }
    function assignSource(url, origin) {
        let patch = {source: session.reference(url), selected: "", trim: 0,
              motion: /\.(mov|mp4|mkv)$/i.test(url.toString()) || shot.motion === "Orbit" ? "Fit" : shot.motion,
              canvas: origin ? {node:origin.node, operation:origin.operation, version:origin.version} : {}}
        if (root.blender.action && patch.source !== shot.source)
            patch.generation = Object.assign({}, generation, {blender: Object.assign({}, blender, {action: ""})})
        if (/\.qmscene$/i.test(patch.source))
            patch.generation = patch.source === shot.source && root.cinematic ? root.generation :
                               {provider: "qtmesh.cinematic", firstFrame: 0}
        else if (root.cinematic) patch.generation = {}
        edit(patch)
        review = -1
        preview = ""
    }
    readonly property string projectPath: session.file
    onProjectPathChanged: if (projectPath) Qt.callLater(() => {
        root.person = 0
        root.select(0)
        root.language = root.doc.languages[0]
    })
    function thumb(s) {
        const take = s?.takes.find(t => t.id === s.selected) ?? s?.takes.filter(t => t.source === s.source).pop()
        const file = take?.thumbnail || s?.source || ""
        return /\.(png|jpg|jpeg|webp)$/i.test(file) ? session.url(file) : ""
    }
    function duration() { return shots.reduce((sum,s) => sum + s.seconds, 0) }
    function shotCaption(s) {
        if (!s) return ""
        const source = s.generation?.provider ?? ""
        const model = studioModels.models.find(m => source.startsWith(m.id + "."))
        return [names(s), source === "qtmesh.cinematic" ? "QtMesh Cinematic" : source === "blender.cycles" ? "Blender Cycles" : model?.title || s.motion].filter(Boolean).join("  ·  ")
    }
    function names(s) { return cast.filter(c => s.characterIds.includes(c.id)).map(c => c.name).join(", ") }
    function openProject(url, create) {
        if (session.open(url, create)) { person = 0; select(0); language = doc.languages[0] }
    }
    Connections {
        target: root.session
        function onDraftReady(rows, source, target) {
            reviewDraft.rows = rows
            reviewDraft.sourceLanguage = source
            reviewDraft.targetLanguage = target
            reviewDraft.open()
        }
        function onVoiceReady(file) {
            if (!root.visible) return
            if (voicePlayer.item) voicePlayer.item.play(file)
            else root.session.openSample(file)
        }
        function onChanged() {
            if (root.pendingTake && root.pendingTake !== root.takeIdentity()) root.pendingTake = ""
            if (root.current >= root.shots.length) root.select(0)
            if (root.person >= root.cast.length) root.person = 0
            if (root.session.busy) return
            if (root.review >= root.takes.length) root.select(root.current)
        }
        property int generating: -1
        function onProgress() {
            if (root.session.busy) {
                voicePlayer.item?.stop()
                generating = root.session.activeShot
                return
            }
            if (generating === root.current && root.session.status === "Complete") {
                root.preview = ""
                root.review = root.takes.length - 1
            }
            generating = -1
        }
    }

    Popup {
        id: reviewDraft
        property var rows: []
        property string sourceLanguage: ""
        property string targetLanguage: ""
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 660)
        height: Math.min(root.height - 32, 510)
        modal: true
        padding: 16
        background: Panel {}
        ColumnLayout {
            anchors.fill: parent
            Heading {
                text: reviewDraft.targetLanguage
                    ? qsTr("Review translation · %1 → %2").arg(reviewDraft.sourceLanguage).arg(reviewDraft.targetLanguage)
                    : qsTr("Review storyboard · %1").arg(reviewDraft.sourceLanguage)
            }
            Caption {
                text: reviewDraft.targetLanguage
                    ? qsTr("Applying replaces the target narration, dialogue and subtitles. Approved video takes stay unchanged.")
                    : qsTr("Append these shots as editable drafts. No images or video will be generated.")
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 14
                model: reviewDraft.rows
                ScrollBar.vertical: ScrollBar {}
                delegate: ColumnLayout {
                    required property int index
                    required property var modelData
                    width: ListView.view.width - 16
                    readonly property var original: root.shots[index]?.lines?.[reviewDraft.sourceLanguage]
                    Heading {
                        wrapMode: Text.Wrap
                        text: (index+1) + "   " + (reviewDraft.targetLanguage ? root.shots[index]?.description ?? ""
                            : modelData.description + "   ·   " + modelData.seconds + "s")
                    }
                    Caption {
                        wrapMode: Text.Wrap
                        text: reviewDraft.targetLanguage ? (original?.narration ?? "") : modelData.prompt ?? ""
                    }
                    Caption { wrapMode: Text.Wrap; text: qsTr("Narration  ·  ") + modelData.narration }
                    Caption {
                        visible: !!modelData.dialogue
                        wrapMode: Text.Wrap
                        text: qsTr("Dialogue  ·  ") + (modelData.dialogue ?? "")
                    }
                    Caption {
                        visible: !!reviewDraft.targetLanguage
                        wrapMode: Text.Wrap
                        text: qsTr("Subtitle  ·  ") + (modelData.subtitle ?? "")
                    }
                }
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Discard"); onClicked: reviewDraft.close() }
                ActionButton {
                    active: true
                    text: reviewDraft.targetLanguage ? qsTr("Apply translation") : qsTr("Append shots")
                    onClicked: {
                        const start = root.shots.length
                        if (root.session.applyDraft()) {
                            root.language = reviewDraft.targetLanguage || reviewDraft.sourceLanguage
                            if (!reviewDraft.targetLanguage) root.select(start)
                        }
                        reviewDraft.close()
                    }
                }
            }
        }
    }
    Dialog {
        id: transcriptReview
        property string requested
        readonly property string target: JSON.stringify([session.file, root.shot?.id, root.language, root.line])
        title: qsTr("Review Whisper subtitle")
        anchors.centerIn: parent
        width: Math.min(460, root.width - 32)
        height: 260
        modal: true
        standardButtons: Dialog.Apply | Dialog.Cancel
        background: Panel {}
        contentItem: ScrollView {
            Notes { id: draft; width: parent.width }
        }
        onApplied: {
            if (requested === target && draft.text.trim()) {
                studioModels.recordAction("subtitle.apply")
                root.editLine({subtitle: draft.text.trim()})
            }
            close()
        }
        Connections {
            target: studioModels
            function onTranscript(text) {
                if (transcriptReview.requested !== transcriptReview.target) return
                draft.text = text
                transcriptReview.open()
            }
        }
    }
    property string pendingTake: ""
    function takeIdentity() {
        return JSON.stringify([session.file, current, shot, doc.settings])
    }
    VideoInstallDialog {
        id: installDialog
        onAccepted: {
            if (studioModels.downloading || packageInfo.id !== root.profile?.id) return
            root.pendingTake = generateAfter ? root.takeIdentity() : ""
            studioModels.install(packageInfo.id)
        }
    }
    Connections {
        target: studioModels
        function onInstallFinished(id) {
            const resume = root.pendingTake
            root.pendingTake = ""
            if (id && resume && root.visible && !session.busy && root.profile?.id === id
                    && resume === root.takeIdentity()) session.start(root.current, [])
        }
    }
    onVisibleChanged: if (!visible) pendingTake = ""
    onCurrentChanged: pendingTake = ""
    Popup {
        id: jobs
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 600)
        height: Math.min(root.height - 32, 360)
        modal: true
        padding: 16
        background: Panel {}
        ColumnLayout {
            anchors.fill: parent
            RowLayout {
                Heading { text: qsTr("Generation history") }
                ActionButton { text: qsTr("Close"); onClicked: jobs.close() }
            }
            Caption { text: session.status; wrapMode: Text.WrapAnywhere }
            ListView {
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                spacing: 6
                model: (doc.jobs ?? []).slice().reverse()
                delegate: Label {
                    required property var modelData
                    width: ListView.view.width
                    color: modelData.status === "Complete" ? colors.readyText : colors.pendingText
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: modelData.started + "    " + (modelData.shotIndex < 0 ? modelData.languages.join(", ") : qsTr("Shot ") + (modelData.shotIndex + 1))
                          + "    " + modelData.status + (modelData.error ? "\n" + modelData.error : "")
                }
            }
        }
    }
    Dialogs.FileDialog {
        id: createDialog
        title: qsTr("Create a Studio project")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "qtstudio"
        nameFilters: ["QtMesh Studio (*.qtstudio)"]
        onAccepted: root.openProject(selectedFile, true)
    }
    Dialogs.FileDialog {
        id: openDialog
        nameFilters: ["QtMesh Studio (*.qtstudio)"]
        onAccepted: root.openProject(selectedFile, false)
    }
    Dialogs.FileDialog {
        id: soundtrack
        property string field
        function pick(key) { field = key; open() }
        title: field === "recording" ? qsTr("Recorded speech") : field === "sample" ? qsTr("Narrator sample")
             : field === "effects" ? qsTr("Sound effects") : field === "audioTrack" ? qsTr("Audio track") : qsTr("Music")
        nameFilters: ["Audio (*.wav *.mp3 *.m4a *.aac *.flac *.ogg)"]
        onAccepted: {
            const file = root.session.reference(selectedFile)
            if (field === "recording") root.editLine({recording: file})
            else if (field === "sample") root.editNarrator({sample: file, sampleText: ""})
            else if (field === "audioTrack") root.addAudioTrack(file)
            else root.editTracks({[field]: file})
        }
    }
    Dialogs.FileDialog {
        id: asset
        property string field
        function choose(kind) { field = kind; open() }
        nameFilters: field === "scene" ? ["QtMesh scenes (*.qmscene)"]
                   : field === "blender" ? ["Blender scenes and models (*.blend *.glb *.gltf *.obj)"]
                   : field === "condition" ? ["References (*.png *.jpg *.jpeg *.webp *.glb *.gltf *.mesh *.obj)"]
                   : field === "image" ? ["Images (*.png *.jpg *.jpeg *.webp)"]
                   : field === "mesh" ? ["3D assets (*.glb *.gltf *.mesh *.obj)"]
                   : ["Local media (*.qmscene *.png *.jpg *.jpeg *.webp *.mp4 *.mov *.mkv *.glb *.gltf *.mesh *.obj)"]
        onAccepted: {
            if (field === "scene" || field === "source" || field === "condition" || field === "blender") root.assignSource(selectedFile)
            else root.editPerson({[field]: root.session.reference(selectedFile)})
        }
    }

    component ActionButton: EditorButton {
        focusPolicy: Qt.StrongFocus
        accent: true
    }
    component Caption: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: colors.text
        elide: Text.ElideRight
        font.pixelSize: 12
    }
    component Heading: Caption {
        font.bold: true
        font.pixelSize: 14
        Layout.topMargin: 4
    }
    component Field: TextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: 29
        selectByMouse: true
        color: colors.text
        placeholderTextColor: colors.placeholderText
        background: Rectangle { color: colors.base; radius: 4; border.color: parent.activeFocus ? colors.accent : colors.mid }
    }
    component Notes: TextArea {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.minimumHeight: 62
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        color: colors.text
        placeholderTextColor: colors.placeholderText
        selectByMouse: true
        background: Rectangle { color: colors.base; radius: 4; border.color: parent.activeFocus ? colors.accent : colors.mid }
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

    readonly property Component headerTools: Component {
        RowLayout {
            spacing: 6
            Heading {
                objectName: "studioTitle"
                text: "QtMesh Studio"
                Layout.fillWidth: false
                Layout.leftMargin: 4
                Layout.rightMargin: 6
                Layout.topMargin: 0
            }
            ActionButton {
                objectName: "studioNew"
                text: qsTr("New")
                enabled: !root.session.busy
                onClicked: createDialog.open()
            }
            ActionButton {
                objectName: "studioOpen"
                text: qsTr("Open")
                enabled: !root.session.busy
                onClicked: openDialog.open()
            }
            ThemedComboBox {
                id: recentPicker
                objectName: "studioRecent"
                Connections {
                    target: recentPicker.popup
                    function onAboutToShow() { root.session.recentProjectsChanged() }
                }
                Layout.preferredWidth: 94
                model: root.session.recentProjects
                textRole: "label"
                displayText: qsTr("Recent")
                popup.width: Math.min(480, root.width)
                enabled: count > 0 && !root.session.busy
                onActivated: i => {
                    if (!model[i]) return
                    studioModels.recordAction("recent.open")
                    root.openProject(model[i].url, false)
                }
            }
            ActionButton {
                objectName: "studioUndo"
                text: qsTr("Undo")
                enabled: root.opened && root.session.canUndo && !root.session.busy
                onClicked: { root.session.undo(false); root.select(root.current) }
            }
            ActionButton {
                objectName: "studioRedo"
                text: qsTr("Redo")
                enabled: root.opened && root.session.canRedo && !root.session.busy
                onClicked: { root.session.undo(true); root.select(root.current) }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Caption { visible: !session.busy; text: session.status; color: colors.text; ToolTip.visible: statusHover.hovered; ToolTip.text: text; HoverHandler { id: statusHover } }
            ColumnLayout {
                visible: session.busy
                Layout.fillWidth: true
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true
                    Caption {
                        Layout.minimumWidth: 0
                        text: (session.activeShot >= 0 ? qsTr("Shot %1  ·  ").arg(session.activeShot + 1) : "") + session.status
                        ToolTip.visible: jobHover.hovered
                        ToolTip.text: text
                        HoverHandler { id: jobHover }
                    }
                    Label {
                        color: colors.text
                        font.pixelSize: 12
                        text: (session.stageFraction < 0 ? "" : Math.floor(100 * session.stageFraction) + "%   ")
                            + Math.floor(elapsed.seconds / 60) + ":" + String(elapsed.seconds % 60).padStart(2, "0")
                    }
                }
                Timer {
                    id: elapsed
                    property int seconds: 0
                    property double startTime
                    running: session.busy
                    interval: 1000
                    repeat: true
                    onRunningChanged: if (running) { seconds = 0; startTime = Date.now() }
                    onTriggered: seconds = Math.floor((Date.now() - startTime) / 1000)
                }
                ProgressBar {
                    objectName: "studioJobProgress"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 60
                    implicitHeight: 6
                    indeterminate: session.stageFraction < 0
                    value: Math.max(0, session.stageFraction)
                    palette.midlight: colors.base
                    palette.dark: colors.accent
                    Accessible.name: session.status
                }
            }
            ActionButton { text: qsTr("Cancel"); visible: session.busy; onClicked: session.cancel() }
            ActionButton {
                text: qsTr("Export MP4")
                visible: opened && !session.busy
                // Shots excluded from the export need no approved take.
                enabled: !!shot && shots.every(s => s.enabled === false || s.selected !== "")
                onClicked: session.start(-1, [language])
            }
            ActionButton {
                objectName: "studioExportAll"
                text: qsTr("Export all")
                visible: opened && !session.busy
                enabled: !!shot && shots.every(s => s.enabled === false || s.selected !== "")
                onClicked: session.start(-1, doc.languages)
            }
        }
        Panel {
            visible: !opened
            Layout.fillHeight: true
            Layout.fillWidth: true
            ColumnLayout {
                anchors.centerIn: parent
                spacing: 14
                Label { text: qsTr("Create a storyboard"); color: colors.text; font.pixelSize: 26; font.bold: true }
                Label { text: qsTr("Start with a still, a 3D asset or a clip. Add narration and subtitles in each language."); color: colors.text }
                Row {
                    spacing: 8
                    ActionButton { text: qsTr("New project"); active: true; onClicked: createDialog.open() }
                    ActionButton { text: qsTr("Open project"); onClicked: openDialog.open() }
                }
                Caption { text: qsTr("Offline editing   •   FFmpeg for video   •   Local narration") }
            }
        }
        SplitView {
            visible: opened
            Layout.fillWidth: true
            Layout.fillHeight: true
            handle: Rectangle { implicitWidth: 7; color: SplitHandle.hovered ? colors.mid : "transparent" }
            Side {
                SplitView.preferredWidth: Math.min(260, root.width * .23)
                SplitView.minimumWidth: 168
                enabled: !session.busy
                Heading { text: qsTr("Project") }
                Field { text: doc.title ?? ""; placeholderText: qsTr("Title"); onEditingFinished: session.edit("", 0, {title: text}) }
                Notes {
                    text: doc.story ?? ""
                    placeholderText: qsTr("Campaign, lore and story arc")
                    onEditingFinished: session.edit("", 0, {story: text})
                }
                ActionButton {
                    objectName: "studioWriter"
                    Layout.fillWidth: true
                    text: writer.visible ? qsTr("Hide local writer") : qsTr("Local writer…")
                    onClicked: {
                        writer.visible = !writer.visible
                        if (writer.visible) writer.models = studioModels.writers()
                    }
                }
                ColumnLayout {
                    id: writer
                    visible: false
                    Layout.fillWidth: true
                    property var models: []
                    Caption {
                        text: modelsText.count === 0 ? qsTr("Add a local GGUF language model in AI settings.")
                            : qsTr("Local model · %1").arg(root.language)
                        wrapMode: Text.Wrap
                    }
                    ThemedComboBox {
                        id: modelsText
                        Layout.fillWidth: true
                        model: writer.models
                        textRole: "title"
                    }
                    RowLayout {
                        Caption { text: qsTr("New shots") }
                        SpinBox { id: draftCount; from: 1; to: 12; value: 4 }
                    }
                    ActionButton {
                        Layout.fillWidth: true
                        text: qsTr("Draft storyboard")
                        enabled: modelsText.currentIndex >= 0 && !!root.doc.story?.trim()
                        onClicked: session.propose(writer.models[modelsText.currentIndex].url, root.language, "", draftCount.value)
                    }
                    ThemedComboBox {
                        id: translateTo
                        Layout.fillWidth: true
                        model: root.locales.filter(l => l !== root.language)
                        displayText: qsTr("Translate to %1").arg(currentText)
                    }
                    ActionButton {
                        Layout.fillWidth: true
                        text: qsTr("Propose translation")
                        enabled: modelsText.currentIndex >= 0 && root.shots.length > 0 && root.shots.length <= 12 &&
                                 root.shots.some(s => s.lines[root.language]?.narration || s.lines[root.language]?.subtitle || s.lines[root.language]?.dialogue)
                        onClicked: session.propose(writer.models[modelsText.currentIndex].url, root.language, translateTo.currentText, 0)
                    }
                    Caption {
                        visible: root.shots.length > 12
                        wrapMode: Text.Wrap
                        text: qsTr("Translation supports up to 12 shots at a time.")
                    }
                }
                RowLayout {
                    Heading { text: qsTr("Characters") }
                    ActionButton { text: "+"; hint: qsTr("Add character"); onClicked: person = session.arrange("character", person) }
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    visible: !!character
                    model: cast.map(c => c.name)
                    currentIndex: person
                    onActivated: i => person = i
                }
                Field { visible: !!character; text: character?.name ?? ""; onEditingFinished: editPerson({name:text}) }
                Notes {
                    visible: !!character
                    text: character?.description ?? ""
                    placeholderText: qsTr("Biography and role")
                    onEditingFinished: editPerson({description:text})
                }
                Image {
                    visible: !!character?.image
                    Layout.fillWidth: true
                    Layout.preferredHeight: 92
                    source: visible ? session.url(character.image) : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
                ActionButton { visible: !!character; text: qsTr("Reference image…"); onClicked: asset.choose("image") }
                ActionButton { visible: !!character; text: qsTr("Link 3D asset…"); onClicked: asset.choose("mesh") }
                Caption { visible: !!character?.mesh; text: character?.mesh ?? ""; elide: Text.ElideMiddle }
                Heading { text: qsTr("Output") }
                ThemedComboBox {
                    Layout.fillWidth: true
                    model: root.deliveries.map(p => p[0] + " · " + p[1] + " × " + p[2])
                    displayText: qsTr("Choose export preset…")
                    onActivated: i => {
                        const p = root.deliveries[i]
                        session.edit("", 0, {settings: Object.assign({}, doc.settings, {width:p[1],height:p[2],fps:p[3]})})
                    }
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    model: formats
                    displayText: root.opened ? doc.settings.width + " × " + doc.settings.height : ""
                    currentIndex: formats.indexOf(doc.settings?.width + " × " + doc.settings?.height)
                    onActivated: i => {
                        const size = formats[i].split(" × ")
                        session.edit("", 0, {settings: Object.assign({}, doc.settings, {width: +size[0], height: +size[1]})})
                    }
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    model: [24, 25, 30, 60]
                    displayText: (doc.settings?.fps ?? 24) + " fps"
                    onActivated: i => session.edit("", 0, {settings: Object.assign({}, doc.settings, {fps: model[i]})})
                }
                CheckBox {
                    text: qsTr("Speech"); checked: doc.tracks?.speech ?? false
                    onClicked: session.edit("", 0, {tracks: Object.assign({}, doc.tracks, {speech: checked})})
                }
                RowLayout {
                    Caption { text: qsTr("Voice %") }
                    SpinBox {
                        from: 0; to: 200; value: doc.tracks?.volume ?? 100
                        editable: true
                        onValueModified: session.edit("", 0, {tracks: Object.assign({}, doc.tracks, {volume: value})})
                    }
                }
                Heading { text: qsTr("Music and effects") }
                RowLayout {
                    ActionButton { text: doc.tracks?.soundtrack ? qsTr("Replace…") : qsTr("Add music…"); onClicked: soundtrack.pick("soundtrack") }
                    ActionButton { visible: !!doc.tracks?.soundtrack; text: qsTr("Remove"); onClicked: root.editTracks({soundtrack:""}) }
                }
                Caption { visible: !!doc.tracks?.soundtrack; text: doc.tracks?.soundtrack ?? ""; elide: Text.ElideMiddle }
                RowLayout {
                    visible: !!doc.tracks?.soundtrack
                    Caption { text: qsTr("Music %") }
                    SpinBox {
                        from: 0; to: 200; value: doc.tracks?.soundtrackVolume ?? 60
                        editable: true
                        onValueModified: root.editTracks({soundtrackVolume: value})
                    }
                }
                CheckBox {
                    visible: !!doc.tracks?.soundtrack
                    text: qsTr("Lower music during speech")
                    checked: doc.tracks?.duck ?? false
                    onClicked: root.editTracks({duck: checked})
                }
                RowLayout {
                    ActionButton {
                        text: doc.tracks?.effects ? qsTr("Replace FX…") : qsTr("Add effects…")
                        onClicked: soundtrack.pick("effects")
                    }
                    ActionButton { visible: !!doc.tracks?.effects; text: qsTr("Remove"); onClicked: root.editTracks({effects:""}) }
                }
                Caption { visible: !!doc.tracks?.effects; text: doc.tracks?.effects ?? ""; elide: Text.ElideMiddle }
                RowLayout {
                    visible: !!doc.tracks?.effects
                    Caption { text: qsTr("Effects %") }
                    SpinBox {
                        from: 0; to: 200; value: doc.tracks?.effectsVolume ?? 60
                        editable: true
                        onValueModified: root.editTracks({effectsVolume:value})
                    }
                }
                CheckBox {
                    text: qsTr("Subtitles"); checked: doc.tracks?.subtitles ?? false
                    onClicked: session.edit("", 0, {tracks: Object.assign({}, doc.tracks, {subtitles: checked})})
                }
                Heading { text: qsTr("Audio tracks") }
                Repeater {
                    model: doc.audio?.tracks ?? []
                    delegate: ColumnLayout {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 2
                        readonly property var clip: modelData.clips?.[0] ?? {}
                        RowLayout {
                            Caption { text: modelData.id; Layout.fillWidth: true; elide: Text.ElideRight }
                            ThemedComboBox {
                                readonly property var kinds: ["music", "ambience", "effects", "dialogue", "foley"]
                                model: [qsTr("Music"), qsTr("Ambience"), qsTr("Effects"), qsTr("Dialogue"), qsTr("Foley")]
                                currentIndex: Math.max(0, kinds.indexOf(modelData.kind ?? "effects")) // the export's default kind
                                onActivated: i => root.editAudioTrack(index, {kind: kinds[i]})
                            }
                            ActionButton { text: qsTr("Remove"); onClicked: root.editAudioTrack(index, null) }
                        }
                        Caption { text: clip.file ?? ""; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        RowLayout {
                            Caption { text: qsTr("Vol %") }
                            SpinBox {
                                from: 0; to: 400; editable: true; value: Math.round((modelData.volume ?? 1) * 100)
                                onValueModified: root.editAudioTrack(index, {volume: value / 100})
                            }
                            Caption { text: qsTr("Pan") }
                            SpinBox {
                                from: -100; to: 100; editable: true; value: Math.round((modelData.pan ?? 0) * 100)
                                onValueModified: root.editAudioTrack(index, {pan: value / 100})
                            }
                        }
                        RowLayout {
                            Caption { text: qsTr("Start s") }
                            SpinBox {
                                from: 0; to: 36000; stepSize: 5; editable: true; value: Math.round((clip.start ?? 0) * 10)
                                textFromValue: v => (v / 10).toFixed(1)
                                valueFromText: t => Math.round(parseFloat(t) * 10)
                                onValueModified: root.editAudioClip(index, {start: value / 10})
                            }
                            Caption { text: qsTr("Fade s") }
                            SpinBox {
                                from: 0; to: 600; stepSize: 5; editable: true; value: Math.round((clip.fadeOut ?? 0) * 10)
                                textFromValue: v => (v / 10).toFixed(1)
                                valueFromText: t => Math.round(parseFloat(t) * 10)
                                onValueModified: root.editAudioClip(index, {fadeIn: value / 10, fadeOut: value / 10})
                            }
                        }
                        RowLayout {
                            CheckBox { text: qsTr("Mute"); checked: modelData.mute ?? false
                                       onClicked: root.editAudioTrack(index, {mute: checked}) }
                            CheckBox { text: qsTr("Solo"); checked: modelData.solo ?? false
                                       onClicked: root.editAudioTrack(index, {solo: checked}) }
                            CheckBox { text: qsTr("Duck"); checked: modelData.duck ?? (modelData.kind === "music" || modelData.kind === "ambience")
                                       onClicked: root.editAudioTrack(index, {duck: checked}) }
                            CheckBox { text: qsTr("Loop"); checked: clip.loop ?? false
                                       onClicked: root.editAudioClip(index, {loop: checked}) }
                        }
                    }
                }
                ActionButton { text: qsTr("Add audio track…"); onClicked: soundtrack.pick("audioTrack") }
                RowLayout {
                    CheckBox {
                        text: qsTr("Normalize to")
                        // Only the audio timeline normalizes; a project without one exports as recorded.
                        checked: !!doc.audio && (doc.audio.master?.normalize ?? true)
                        onClicked: root.editAudio({master: Object.assign({}, doc.audio?.master ?? {}, {normalize: checked})})
                    }
                    SpinBox {
                        from: -24; to: -10; editable: true; value: doc.audio?.master?.loudness ?? -16
                        onValueModified: root.editAudio({master: Object.assign({}, doc.audio?.master ?? {}, {loudness: value})})
                    }
                    Caption { text: qsTr("LUFS") }
                }
                Heading { text: qsTr("Encoding") }
                RowLayout {
                    Caption { text: qsTr("Quality (CRF)") }
                    SpinBox {
                        from: 12; to: 30; editable: true; value: doc.settings?.crf ?? 17
                        onValueModified: session.edit("", 0, {settings: Object.assign({}, doc.settings, {crf: value})})
                    }
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    readonly property var presets: ["veryfast", "fast", "medium", "slow"]
                    model: [qsTr("Fast encode"), qsTr("Balanced"), qsTr("Medium"), qsTr("Smallest file (slow)")]
                    currentIndex: Math.max(0, presets.indexOf(doc.settings?.preset ?? "veryfast"))
                    onActivated: i => session.edit("", 0, {settings: Object.assign({}, doc.settings, {preset: presets[i]})})
                }
            }

            ColumnLayout {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 225
                spacing: 6
                RowLayout {
                    Heading { text: preview ? qsTr("Export") : movie ? qsTr("Take preview") : qsTr("Storyboard") }
                    ActionButton { visible: !!preview; text: qsTr("Back"); onClicked: root.preview = "" }
                    ActionButton { text: qsTr("+ Shot"); enabled: !session.busy; onClicked: arrange("add") }
                    ActionButton { text: qsTr("Folder"); hint: qsTr("Show the media folder"); visible: !!movie; onClicked: session.reveal(movie) }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 70
                    color: "#111317"
                    radius: 5
                    Image {
                        anchors.fill: parent
                        asynchronous: true
                        id: poster
                        source: thumb(shot)
                        fillMode: Image.PreserveAspectFit
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: !movie && !poster.source.toString()
                        text: !shot ? qsTr("Add a shot") : shot.source ? qsTr("Generate a take to preview") : qsTr("Choose a source on the right")
                        color: "#c7cbd5"
                    }
                    ActionButton {
                        visible: !!root.movie && (!studioPreviewAvailable || player.status === Loader.Error)
                        anchors.centerIn: parent
                        text: qsTr("Open media folder")
                        onClicked: session.reveal(root.movie)
                    }
                    Loader {
                        id: player
                        anchors.fill: parent
                        active: !!movie && root.visible && studioPreviewAvailable
                        source: "StudioPlayer.qml"
                        onLoaded: {
                            item.media = Qt.binding(() => root.session.url(root.movie))
                            item.startMs = Qt.binding(() => root.preview ? 0 : 1000 * (root.take?.clipIn ?? 0))
                            item.lengthMs = Qt.binding(() => root.preview || !root.take?.derivedFrom ? 0 : root.take.seconds * 1000)
                        }
                    }
                }
                ListView {
                    id: cards
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.height < 570 ? 102 : 150
                    orientation: ListView.Horizontal
                    spacing: 6
                    clip: true
                    model: shots.length
                    currentIndex: root.current
                    ScrollBar.horizontal: ScrollBar {}
                    delegate: Panel {
                        required property int index
                        readonly property var s: shots[index]
                        width: 170
                        height: cards.height - 7
                        border.color: index === root.current ? colors.accent : colors.mid
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 7
                            spacing: 2
                            Image { Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0; source: thumb(s); fillMode: Image.PreserveAspectFit; asynchronous: true }
                            Caption { text: (index+1) + "   " + (s?.description ?? ""); font.bold: true }
                            Caption { visible: cards.height > 115; text: root.shotCaption(s) }
                            Caption {
                                text: s ? s.seconds + "s  ·  " + s.takes.length + (s.takes.length === 1 ? qsTr(" take  ·  ") : qsTr(" takes  ·  ")) + (s.selected ? qsTr("Approved") : qsTr("Draft")) : ""
                                color: s?.selected ? colors.readyText : colors.pendingText
                            }
                        }
                        TapHandler { onTapped: select(index) }
                    }
                }
            }

            Side {
                SplitView.preferredWidth: Math.min(314, root.width * .29)
                SplitView.minimumWidth: 214
                enabled: !!shot && !session.busy
                Heading { text: qsTr("Shot ") + (current + 1) }
                Field { text: shot?.description ?? ""; placeholderText: qsTr("Scene description"); onEditingFinished: root.edit({description:text}) }
                RowLayout {
                    ActionButton { text: "←"; hint: qsTr("Move earlier"); enabled: current > 0; onClicked: arrange("left") }
                    ActionButton { text: "→"; hint: qsTr("Move later"); enabled: current + 1 < shots.length; onClicked: arrange("right") }
                    ActionButton { text: qsTr("Copy"); onClicked: arrange("duplicate") }
                    ActionButton { text: qsTr("Delete"); onClicked: arrange("delete") }
                }
                Repeater {
                    model: cast.length
                    delegate: CheckBox {
                        required property int index
                        readonly property var c: cast[index]
                        text: c?.name ?? ""
                        checked: !!shot?.characterIds.includes(c?.id)
                        onClicked: root.edit({characterIds: checked ? shot.characterIds.concat(c.id) : shot.characterIds.filter(id => id !== c.id)})
                    }
                }
                Heading { text: qsTr("Video generator") }
                ThemedComboBox {
                    id: generatorPicker
                    objectName: "studioGenerator"
                    Layout.fillWidth: true
                    readonly property bool showBlender: studioModels.hasBlender || root.cycles
                    readonly property int blenderIndex: studioModels.models.length + 1
                    readonly property int cinematicIndex: blenderIndex + (showBlender ? 1 : 0)
                    model: [qsTr("FFmpeg • motion or trim")].concat(studioModels.models.map(m => m.title))
                            .concat(showBlender ? ["Blender Cycles"] : []).concat(["QtMesh Cinematic (Ogre3D)"])
                    Binding on currentIndex {
                        delayed: true
                        value: root.cinematic ? generatorPicker.cinematicIndex : root.cycles ? studioModels.models.length + 1
                             : root.neural ? studioModels.models.findIndex(m => m.id === root.profile?.id) + 1 : 0
                    }
                    onActivated: i => {
                        if (i === cinematicIndex) { root.generationEdit({provider:"qtmesh.cinematic"}); return }
                        if (i === blenderIndex) { root.generationEdit({provider:"blender.cycles"}); return }
                        const id = i ? studioModels.models[i - 1].id : ""
                        const withImage = !!shot.source && !root.clipSource && !root.blendScene
                        const patch = {provider: id ? id + (withImage ? ".i2v" : ".t2v") : ""}
                        if (id && id !== root.profile?.id) {
                            patch.size = studioModels.models[i - 1].defaultSize
                            patch.steps = studioModels.models[i - 1].defaultSteps
                        }
                        root.generationEdit(patch)
                    }
                }
                Caption {
                    visible: root.neural
                    text: !root.profile ? qsTr("Unknown model") : !root.profile.runtime ? qsTr("Video runtime missing")
                        : root.profile.available ? qsTr("Local files ready  •  ") + root.profile.license
                        : qsTr("Missing files  •  ") + root.profile.license
                    color: root.profile?.available ? colors.readyText : colors.pendingText
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    visible: root.neural
                    ActionButton { text: qsTr("Model folder"); enabled: !!root.profile; onClicked: studioModels.folder(root.profile.id) }
                    ActionButton { text: qsTr("Refresh"); onClicked: studioModels.refresh() }
                }
                Caption {
                    visible: root.neural && !!root.profile?.missing.length
                    text: (root.profile?.missing ?? []).join("\n")
                    wrapMode: Text.WrapAnywhere
                }
                ActionButton {
                    visible: !!root.profile?.missing.length && !studioModels.downloading
                    text: qsTr("Download • %1…").arg(root.profile?.downloadSize ?? "")
                    onClicked: installDialog.request(root.profile, false)
                }
                Caption {
                    visible: !!studioModels.status
                    text: studioModels.status
                    wrapMode: Text.WrapAnywhere
                }
                ActionButton {
                    visible: studioModels.downloading
                    text: qsTr("Cancel download")
                    onClicked: studioModels.cancel()
                }
                ThemedComboBox {
                    objectName: "studioCondition"
                    Layout.fillWidth: true
                    visible: root.neural
                    model: [qsTr("Text to video"), qsTr("Image to video")]
                    currentIndex: root.imageCondition ? 1 : 0
                    onActivated: i => root.generationEdit({provider: root.profile.id + (i ? ".i2v" : ".t2v")})
                }
                Notes {
                    id: videoPrompt
                    objectName: "studioVideoPrompt"
                    visible: root.neural
                    placeholderText: qsTr("Describe the scene, action and camera movement")
                    text: shot?.prompt ?? ""
                    onEditingFinished: root.edit({prompt: text})
                    // An uncommitted edit during an install means a different take than the one requested.
                    onTextChanged: if (root.pendingTake && text !== (shot?.prompt ?? "")) root.pendingTake = ""
                }
                Caption {
                    visible: root.neural
                    text: root.imageCondition ? qsTr("Describe what moves in the image. Keep dialogue in the narration track.")
                        : qsTr("Describe one visible action, the setting and the camera.")
                    wrapMode: Text.Wrap
                }
                ActionButton {
                    visible: !root.neural || root.imageCondition
                    text: root.cinematic ? qsTr("Open scene…") : root.cycles ? qsTr("Blender scene or model…") : root.neural ? qsTr("Reference image or mesh…") : qsTr("Image, clip or mesh…")
                    onClicked: asset.choose(root.cinematic ? "scene" : root.cycles ? "blender" : root.neural ? "condition" : "source")
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    objectName: "studioCanvasSource"
                    visible: count > 0 && (!root.neural || root.imageCondition)
                    model: root.cycles ? session.assets.filter(asset => asset.blender) : session.assets
                    textRole: "label"
                    displayText: root.cycles ? qsTr("Use Canvas model…") : qsTr("Use Canvas asset…")
                    onActivated: i => root.assignSource(model[i].url, model[i])
                }
                Caption {
                    visible: !root.neural || root.imageCondition
                    text: root.imageCondition && root.clipSource ? qsTr("Select an image or mesh") : shot?.source || qsTr("No source")
                    elide: Text.ElideMiddle
                }
                ColumnLayout {
                    visible: root.cycles
                    Layout.fillWidth: true
                    spacing: 6
                    Caption {
                        text: !studioModels.hasBlender ? qsTr("Blender unavailable. Install it locally and refresh.")
                            : !root.blendInput ? qsTr("Choose a trusted .blend scene or a GLB, glTF or OBJ model.")
                            : root.blendScene ? qsTr("Uses the scene camera, animation and lighting. Embedded scripts are disabled.")
                            : qsTr("Studio frames the model and adds a camera and lights.")
                        wrapMode: Text.Wrap
                    }
                    ActionButton { visible: !studioModels.hasBlender; text: qsTr("Refresh"); onClicked: studioModels.refresh() }
                    ThemedComboBox {
                        objectName: "studioCameraMove"
                        Layout.fillWidth: true
                        visible: !root.blendScene
                        readonly property var keys: ["still", "arc", "orbit", "push", "pull"]
                        model: [qsTr("Static camera"), qsTr("Camera arc"), qsTr("Full orbit"), qsTr("Dolly in"), qsTr("Dolly out")]
                        currentIndex: keys.indexOf(root.blender.move ?? "arc")
                        onActivated: i => root.editBlender({move: keys[i]})
                    }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        visible: !root.blendScene
                        readonly property var keys: ["studio", "fire", "moon"]
                        model: [qsTr("Studio lights"), qsTr("Firelight"), qsTr("Moonlight")]
                        currentIndex: keys.indexOf(root.blender.lighting ?? "studio")
                        onActivated: i => root.editBlender({lighting: keys[i]})
                    }
                    ThemedComboBox {
                        id: clipPicker
                        objectName: "studioAnimation"
                        Layout.fillWidth: true
                        readonly property var names: root.cycles && root.shot?.source
                            ? root.session.animationNames(root.shot.source) : []
                        visible: names.length > 0
                        model: [qsTr("Default animation")].concat(names)
                        currentIndex: root.blender.action ? names.indexOf(root.blender.action) + 1 : 0
                        onActivated: i => root.editBlender({action: i ? names[i - 1] : ""})
                    }
                    Field {
                        visible: !clipPicker.visible && /\.(glb|gltf)$/i.test(root.shot?.source ?? "")
                        placeholderText: qsTr("Animation name (optional)")
                        text: root.blender.action ?? ""
                        onEditingFinished: root.editBlender({action: text.trim()})
                    }
                    RowLayout {
                        Caption { text: qsTr("Start offset (frames)") }
                        SpinBox { from: 0; to: 100000; editable: true; value: root.blender.offset ?? 0
                            onValueModified: root.editBlender({offset:value}) }
                    }
                    ThemedComboBox {
                        Layout.fillWidth: true
                        readonly property var counts: [4, 8, 16, 32, 64]
                        model: counts.map(n => qsTr("%1 samples per pixel").arg(n))
                        currentIndex: counts.indexOf(root.blender.samples ?? 8)
                        onActivated: i => root.editBlender({samples: counts[i]})
                    }
                    CheckBox { text: qsTr("Force CPU rendering"); checked: root.blender.cpu ?? false
                        onClicked: root.editBlender({cpu:checked}) }
                }
                Field {
                    id: imagePrompt
                    visible: !root.cinematic && !root.neural && !root.cycles && session.canPlanImage
                    placeholderText: qsTr("Optional AI image prompt")
                    text: shot?.prompt ?? ""
                    onEditingFinished: root.edit({prompt: text})
                }
                ActionButton {
                    text: qsTr("Stage in Canvas")
                    objectName: "studioStage"
                    visible: !root.cinematic && !root.neural && !root.cycles && session.canPlanImage
                    enabled: !!imagePrompt.text.trim()
                    hint: qsTr("Add a Generate image node for review. Run it in Canvas, then choose its output here.")
                    onClicked: session.stageImage(imagePrompt.text)
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    visible: !root.cinematic && !root.neural && !root.cycles
                    model: root.clipSource ? ["Fit"] : root.meshSource ? root.motions.concat("Orbit") : root.motions
                    currentIndex: model.indexOf(shot?.motion)
                    onActivated: i => root.edit({motion: model[i], selected: ""})
                }
                CheckBox {
                    objectName: "studioShotEnabled"
                    text: qsTr("Include in export")
                    checked: shot?.enabled ?? true
                    onClicked: root.edit({enabled: checked})
                }
                RowLayout {
                    visible: root.meshSource && (!root.neural || root.imageCondition)
                    Caption { text: qsTr("Elevation °") }
                    SpinBox {
                        from: 0; to: 85; editable: true; value: shot?.camera?.elevation ?? 12
                        onValueModified: root.edit({camera:Object.assign({}, shot.camera, {elevation:value}), selected:""})
                    }
                }
                RowLayout {
                    visible: root.meshSource && (root.imageCondition || (!root.neural && (root.cycles || shot?.motion !== "Orbit")))
                    Caption { text: qsTr("Azimuth °") }
                    SpinBox {
                        from: 0; to: 359; editable: true; value: shot?.camera?.azimuth ?? 25
                        onValueModified: root.edit({camera:Object.assign({}, shot.camera, {azimuth:value}), selected:""})
                    }
                }
                RowLayout {
                    Caption { text: qsTr("Seconds") }
                    SpinBox { from: 1; to: 60; value: shot?.seconds ?? 5; editable: true; onValueModified: root.edit({seconds:value, selected:""}) }
                }
                RowLayout {
                    visible: !root.cinematic && !root.neural && !root.cycles && root.clipSource
                    Caption { text: qsTr("Trim start") }
                    SpinBox { from: 0; to: 86400; value: shot?.trim ?? 0; editable: true; onValueModified: root.edit({trim:value, selected:""}) }
                }
                Caption {
                    visible: root.neural
                    text: shot?.seconds > 6 ? qsTr("Reduce this shot to 1–6 seconds.") : qsTr("Try 1–2 seconds first. Longer clips use more memory.")
                    wrapMode: Text.Wrap
                    color: colors.pendingText
                }
                ThemedComboBox {
                    objectName: "studioResolution"
                    visible: root.neural
                    Layout.fillWidth: true
                    model: root.presets.map((p,i) => [qsTr("Draft"), qsTr("Medium"), qsTr("Detail")][i]
                                            + "  ·  " + p.width + " × " + p.height)
                    currentIndex: root.sizeIndex
                    onActivated: i => root.generationEdit({size: root.presets[i].size, steps: root.presets[i].steps})
                }
                Caption {
                    visible: root.neural
                    color: root.sizeIndex === 0 || root.steps < 16 ? colors.pendingText : colors.text
                    text: qsTr("%1 steps  ·  ").arg(root.steps)
                        + (root.sizeIndex === 0 || root.steps < 16 ? qsTr("Quick test only. Fine detail may be lost.")
                            : root.sizeIndex === 2 ? qsTr("Slow, high memory use. Try 1 second first. For more detail, export at 720p or higher.")
                            : qsTr("Medium resolution."))
                    wrapMode: Text.Wrap
                }
                CheckBox {
                    visible: root.wan && root.imageCondition
                    text: qsTr("Return to first frame")
                    checked: root.generation.anchor ?? false
                    onClicked: root.generationEdit({anchor: checked})
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Guide the ending with the same reference. Useful for subtle motion in a fixed shot.")
                }
                ActionButton {
                    id: advanced
                    visible: root.neural
                    checkable: true
                    text: checked ? qsTr("▾ Advanced") : qsTr("▸ Advanced")
                }
                ColumnLayout {
                    visible: root.neural && advanced.checked
                    CheckBox {
                        visible: root.wan && !shot?.negativePrompt?.trim()
                        text: qsTr("Anti-blur negative prompt")
                        checked: root.generation.avoidArtifacts ?? true
                        onClicked: root.generationEdit({avoidArtifacts: checked})
                    }
                    Notes {
                        text: shot?.negativePrompt ?? ""
                        placeholderText: qsTr("Negative prompt")
                        onEditingFinished: root.edit({negativePrompt: text})
                        onTextChanged: if (root.pendingTake && text !== (shot?.negativePrompt ?? "")) root.pendingTake = ""
                    }
                    RowLayout {
                        Caption { text: qsTr("Steps") }
                        SpinBox {
                            from: 1; to: 50; editable: true
                            value: root.steps
                            onValueModified: root.generationEdit({steps:value})
                        }
                    }
                    RowLayout {
                        Caption { text: qsTr("Seed") }
                        Field {
                            text: String(root.generation.seed ?? 42)
                            validator: IntValidator { bottom: 0; top: 2147483647 }
                            onEditingFinished: if (acceptableInput) root.generationEdit({seed:Number(text)})
                        }
                    }
                    CheckBox {
                        visible: root.wan
                        text: qsTr("Load weights on demand")
                        checked: root.generation.lowMemory ?? true
                        onClicked: root.generationEdit({lowMemory: checked})
                    }
                    CheckBox {
                        visible: root.wan
                        text: qsTr("CPU VAE (Wan)")
                        checked: root.generation.cpuVae ?? (Qt.platform.os === "osx")
                        onClicked: root.generationEdit({cpuVae: checked})
                    }
                }
                ActionButton {
                    visible: root.cinematic
                    text: root.sceneSource ? qsTr("Edit scene…") : qsTr("New scene…")
                    onClicked: {
                        studioModels.recordAction("scene.edit")
                        cinematicEditor.editScene(root.sceneSource ? session.url(shot.source) : "")
                    }
                }
                CheckBox {
                    visible: root.cinematic
                    text: qsTr("Export conditioning passes")
                    checked: root.generation.conditioning ?? false
                    onClicked: {
                        studioModels.recordAction("scene.conditioning")
                        root.generationEdit({conditioning:checked})
                    }
                }
                Caption {
                    visible: root.cinematic && !!root.generation.conditioning
                    text: qsTr("Save depth, normals, instance masks, poses and cameras. Adds one render per object per frame.")
                    wrapMode: Text.Wrap
                }
                ActionButton {
                    visible: root.take?.renderer === "qtmesh.cinematic" && (root.take?.generation?.frames ?? "").endsWith(".mp4.frames")
                    text: qsTr("Open take frames…")
                    onClicked: {
                        studioModels.recordAction("scene.frames")
                        Qt.openUrlExternally(session.url(root.take.generation.frames))
                    }
                }
                Caption {
                    visible: root.cinematic
                    text: qsTr("Camera ID and first frame · duration follows the shot")
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    visible: root.cinematic
                    TextField {
                        Layout.fillWidth: true
                        placeholderText: qsTr("Scene camera")
                        text: root.generation.sceneCamera ?? ""
                        onEditingFinished: root.generationEdit({sceneCamera: text.trim()})
                    }
                    SpinBox {
                        from: 0; to: 10000000; editable: true
                        value: root.generation.firstFrame ?? 0
                        onValueModified: root.generationEdit({firstFrame: value})
                    }
                }
                ActionButton {
                    text: qsTr("Generate take")
                    objectName: "studioGenerate"
                    active: true
                    enabled: root.cinematic ? root.sceneSource : root.cycles ? studioModels.hasBlender && root.blendInput
                                         : root.neural ? !!root.profile?.runtime && (root.profile.available || !studioModels.downloading) && !!videoPrompt.text.trim() && shot?.seconds <= 6
                                          && (!root.imageCondition || (!!shot.source && !root.clipSource && !root.blendScene))
                                         : !!shot?.source && !root.blendScene
                    onClicked: {
                        if (root.neural && shot.prompt !== videoPrompt.text) root.edit({prompt:videoPrompt.text})
                        if (root.neural && root.profile.missing.length)
                            installDialog.request(root.profile, true)
                        else session.start(current, [])
                    }
                }
                ThemedComboBox {
                    Layout.fillWidth: true
                    visible: takes.length > 0
                    model: takes.map((t, i) => qsTr("Take ") + (i+1) + (shot.selected === t.id ? "   ✓" : ""))
                    currentIndex: review
                    onActivated: i => { review = i; preview = "" }
                }
                ActionButton {
                    visible: !!take
                    objectName: "studioApprove"
                    text: take && take.id === shot.selected ? qsTr("Approved") : qsTr("Approve take")
                    enabled: !!take && take.id !== shot.selected && take.seconds === shot.seconds
                    onClicked: root.edit({selected:take.id})
                }
                Caption {
                    visible: !!take
                    wrapMode: Text.WrapAnywhere
                    text: take ? take.provider + "  ·  " + take.motion + "  ·  " + take.seconds + "s\n" + take.created + (take.generation?.steps ? "\nSeed " + take.generation.seed + "  ·  " + take.generation.steps + " steps" + (take.generation.width ? "  ·  " + take.generation.width + " × " + take.generation.height : "") : "") : ""
                }
                Caption {
                    visible: takes.length > 0 && !shot?.selected
                    text: qsTr("Approve a take for each shot to export.")
                    color: colors.pendingText
                    wrapMode: Text.Wrap
                }
                Heading { text: qsTr("Edit cut") }
                RowLayout {
                    visible: !!shot?.selected && shot?.seconds > 1
                    SpinBox { id: splitPoint; from: 1; to: Math.max(1, (shot?.seconds ?? 1)-1); editable: true }
                    ActionButton {
                        text: qsTr("Split at %1 s").arg(splitPoint.value)
                        hint: qsTr("Keep the speech on the first part. Both parts reuse the approved take.")
                        onClicked: if (session.split(root.current, splitPoint.value)) root.select(root.current + 1)
                    }
                }
                RowLayout {
                    CheckBox { text: qsTr("Fade in"); checked: shot?.fadeIn ?? false; onClicked: root.edit({fadeIn:checked}) }
                    CheckBox { text: qsTr("Fade out"); checked: shot?.fadeOut ?? false; onClicked: root.edit({fadeOut:checked}) }
                }
                Heading { text: qsTr("Language") }
                ThemedComboBox {
                    Layout.fillWidth: true
                    model: locales
                    currentIndex: locales.indexOf(language)
                    onActivated: i => {
                        language = locales[i]
                        if (!doc.languages.includes(language)) session.edit("",0,{languages:doc.languages.concat(language)})
                    }
                }
                Heading { text: qsTr("Narrator · %1").arg(root.language) }
                ThemedComboBox {
                    objectName: "studioNarrator"
                    Layout.fillWidth: true
                    model: root.voiceChoices.map(v => v.label)
                    // ComboBox resets its index when switching to a new locale's model.
                    Binding on currentIndex { value: root.narratorIndex; delayed: true }
                    displayText: root.voiceChoices[root.narratorIndex]?.label ?? qsTr("Voice unavailable")
                    onActivated: i => {
                        const choice = root.voiceChoices[i]
                        root.editNarrator({provider: choice.provider, voice: choice.voice})
                    }
                }
                ColumnLayout {
                    id: narratorSample
                    objectName: "studioNarratorSample"
                    Layout.fillWidth: true
                    visible: root.narrator.provider === "qwen3-tts-1.7b-base"
                    readonly property bool canCreate: root.audioPacks.some(p => p.id === "qwen3-tts-1.7b" && p.installed)
                    Caption {
                        wrapMode: Text.Wrap
                        text: root.narrator.sample
                            ? qsTr("Every line is spoken in the voice of this sample: ") + root.narrator.sample
                            : qsTr("Every line is spoken in the voice of one sample. Create one or use a recording.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ThemedComboBox {
                            id: sampleSpeaker
                            Layout.fillWidth: true
                            model: ["Ryan", "Aiden", "Eric", "Dylan", "Uncle_Fu", "Serena", "Vivian", "Ono_Anna", "Sohee"]
                            Binding on currentIndex { value: Math.max(0, sampleSpeaker.model.indexOf(root.narrator.sampleSpeaker ?? "Ryan")); delayed: true }
                        }
                        ActionButton {
                            text: qsTr("Play sample")
                            enabled: !!root.narrator.sample && !!voicePlayer.item
                            onClicked: {
                                studioModels.recordAction("narrator.sample_play")
                                voicePlayer.item.play(root.session.url(root.narrator.sample))
                            }
                        }
                    }
                    Notes {
                        id: sampleDirection
                        text: root.narrator.sampleDirection ?? qsTr("Expressive epic fantasy narrator. Warm, deep and resonant, with natural, varied intonation and a sense of drama.")
                        placeholderText: qsTr("Describe the narrator, e.g. warm, deep storyteller with varied intonation")
                    }
                    ActionButton {
                        objectName: "studioCreateNarratorSample"
                        Layout.fillWidth: true
                        text: qsTr("Create sample")
                        enabled: !root.session.busy && narratorSample.canCreate
                        onClicked: {
                            studioModels.recordAction("narrator.sample")
                            root.session.createNarratorSample(root.language, sampleSpeaker.currentText, sampleDirection.text)
                        }
                    }
                    Caption {
                        visible: !narratorSample.canCreate
                        wrapMode: Text.Wrap
                        text: qsTr("Creating a sample needs the Qwen3-TTS 1.7B pack. You can still use your own recording.")
                    }
                    ActionButton {
                        Layout.fillWidth: true
                        text: qsTr("Use a recording…")
                        onClicked: {
                            studioModels.recordAction("narrator.sample_recording")
                            soundtrack.pick("sample")
                        }
                    }
                    Notes {
                        text: root.narrator.sampleText ?? ""
                        placeholderText: qsTr("Exact words spoken in the sample")
                        onEditingFinished: root.editNarrator({sampleText: text})
                    }
                }
                RowLayout {
                    Caption { text: qsTr("Speed %") }
                    SpinBox {
                        objectName: "studioVoiceSpeed"
                        from: 70; to: 140; stepSize: 5; editable: true
                        value: root.narrator.speed ?? 100
                        onValueModified: root.editNarrator({speed: value})
                    }
                }
                Notes {
                    id: narration
                    text: line.narration ?? ""
                    placeholderText: qsTr("Narration")
                    onEditingFinished: editLine({narration:text})
                }
                Notes {
                    id: direction
                    objectName: "studioNarrationDirection"
                    text: root.line.direction ?? ""
                    placeholderText: qsTr("Delivery, e.g. slow and grave, low voice, a heavy pause before the last words")
                    onEditingFinished: root.editLine({direction:text})
                }
                Caption {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: root.narrator.provider === "qwen3-tts-1.7b"
                        ? qsTr("Add [pause 0.6] in the narration for a silence of that many seconds.")
                        : qsTr("Add [pause 0.6] in the narration for a silence of that many seconds. Delivery directions need the Qwen3-TTS 1.7B voices.")
                }
                ActionButton {
                    objectName: "studioVoicePreview"
                    Layout.fillWidth: true
                    text: voicePlayer.item?.playing ? qsTr("Stop preview") : qsTr("Preview voice")
                    enabled: !session.busy && root.narratorIndex >= 0 && narration.text.trim().length > 0
                    onClicked: {
                        if (voicePlayer.item?.playing) { voicePlayer.item.stop(); return }
                        if (player.item?.playing) player.item.toggle()
                        session.previewVoice(language, narration.text, "", direction.text)
                    }
                }
                Caption {
                    visible: !doc.tracks?.speech
                    text: qsTr("Enable Speech under Output to include narration.")
                    wrapMode: Text.Wrap
                }
                Heading { text: qsTr("Dialogue") }
                ThemedComboBox {
                    id: speaker
                    Layout.fillWidth: true
                    model: [qsTr("Use narrator")].concat(root.cast.map(c => c.name))
                    readonly property int personIndex: root.cast.findIndex(c => c.id === root.line.speaker)
                    Binding on currentIndex { value: speaker.personIndex + 1; delayed: true }
                    onActivated: i => root.editLine({speaker: root.cast[i-1]?.id ?? ""})
                }
                ThemedComboBox {
                    id: characterVoice
                    objectName: "studioCharacterVoice"
                    Layout.fillWidth: true
                    visible: speaker.personIndex >= 0
                    readonly property var personData: root.cast[speaker.personIndex]
                    readonly property var saved: personData?.voices?.[root.language]
                    // The cloned voice needs the narrator's sample, so it is offered only once one exists.
                    readonly property var choices: root.voiceChoices.filter(v =>
                        v.provider !== "qwen3-tts-1.7b-base" || !!root.narrator.sample)
                    readonly property int choice: saved ? choices.findIndex(v =>
                        v.voice === saved.voice && v.provider === saved.provider) + 1 : 0
                    model: [qsTr("Match narrator")].concat(choices.map(v => v.label))
                    // An effect-only entry ({"effect": "radio"}) still uses the narrator's voice.
                    displayText: saved?.voice && choice === 0 ? qsTr("Voice unavailable") : model[choice]
                    Binding on currentIndex { value: characterVoice.choice; delayed: true }
                    onActivated: i => {
                        let voices = Object.assign({}, personData.voices)
                        const v = characterVoice.choices[i-1]
                        const effect = voices[root.language]?.effect
                        if (v) voices[root.language] = effect ? {provider:v.provider, voice:v.voice, effect:effect}
                                                              : {provider:v.provider, voice:v.voice}
                        else if (effect) voices[root.language] = {effect: effect}
                        else delete voices[root.language]
                        session.edit("characters", speaker.personIndex, {voices: voices})
                    }
                }
                ThemedComboBox {
                    id: voiceEffect
                    objectName: "studioVoiceEffect"
                    Layout.fillWidth: true
                    visible: speaker.personIndex >= 0
                    readonly property var ids: ["", "network", "radio", "helmet"]
                    model: [qsTr("No voice effect"), qsTr("Network (synthetic)"), qsTr("Radio"), qsTr("Helmet")]
                    readonly property int choice: Math.max(0, ids.indexOf((characterVoice.saved?.effect ?? "") === "none"
                                                                          ? "" : characterVoice.saved?.effect ?? ""))
                    Binding on currentIndex { value: voiceEffect.choice; delayed: true }
                    onActivated: i => {
                        let voices = Object.assign({}, characterVoice.personData.voices)
                        let v = Object.assign({}, voices[root.language] ?? {})
                        // "none" is stored explicitly so a narrator effect is not inherited.
                        v.effect = ids[i] || "none"
                        if (Object.keys(v).length) voices[root.language] = v
                        else delete voices[root.language]
                        session.edit("characters", speaker.personIndex, {voices: voices})
                    }
                }
                Notes {
                    id: dialogue
                    text: line.dialogue ?? ""
                    placeholderText: qsTr("Spoken after narration")
                    onEditingFinished: root.editLine({dialogue:text})
                }
                Notes {
                    id: dialogueDirection
                    text: root.line.dialogueDirection ?? ""
                    placeholderText: qsTr("Dialogue delivery, e.g. gruff and impatient")
                    onEditingFinished: root.editLine({dialogueDirection:text})
                }
                ActionButton {
                    text: qsTr("Preview dialogue")
                    enabled: !!dialogue.text.trim()
                    onClicked: {
                        if (player.item?.playing) player.item.toggle()
                        session.previewVoice(language, dialogue.text, line.speaker ?? "", dialogueDirection.text)
                    }
                }
                RowLayout {
                    Caption { text: qsTr("Speech delay (ms)") }
                    SpinBox {
                        from: 0; to: (root.shot?.seconds ?? 1) * 1000; stepSize: 100; editable: true
                        value: line.delayMs ?? 0
                        onValueModified: root.editLine({delayMs:value})
                    }
                }
                ActionButton {
                    text: line.recording ? qsTr("Replace recording…") : qsTr("Use recorded speech…")
                    onClicked: soundtrack.pick("recording")
                }
                Caption {
                    visible: !!line.recording
                    wrapMode: Text.WrapAnywhere
                    text: qsTr("Replaces both voices on export · ") + (line.recording ?? "")
                }
                ActionButton {
                    visible: !!line.recording
                    text: qsTr("Remove recording")
                    onClicked: root.editLine({recording:""})
                }
                ActionButton {
                    visible: !!line.recording && root.hasWhisper
                    enabled: !studioModels.downloading
                    text: qsTr("Draft subtitle with Whisper…")
                    onClicked: {
                        transcriptReview.requested = transcriptReview.target
                        studioModels.transcribe(session.url(line.recording), root.language)
                    }
                }
                Caption {
                    visible: !!line.recording
                    text: root.hasWhisper ? studioModels.status : qsTr("Install Whisper Tiny in QtMesh Models for local subtitles")
                    wrapMode: Text.Wrap
                }
                Notes { text: line.subtitle ?? ""; placeholderText: qsTr("Subtitle or use speech text"); onEditingFinished: editLine({subtitle:text}) }
            }
        }
        Panel {
            visible: opened
            Layout.fillWidth: true
            Layout.preferredHeight: 113
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 3
                RowLayout {
                    Heading { text: qsTr("Timeline   ·   ") + duration() + "s   ·   " + language; Layout.topMargin: 0 }
                    ActionButton {
                        text: qsTr("Jobs") + " (" + (doc.jobs?.length ?? 0) + ")"
                        compact: true
                        onClicked: jobs.open()
                    }
                    Repeater {
                        model: latest?.movies ?? []
                        delegate: ActionButton {
                            required property var modelData
                            objectName: "studioExport_" + modelData.language
                            text: "▶ " + modelData.language
                            compact: true
                            onClicked: root.playMovie(modelData.file)
                        }
                    }
                }
                RowLayout {
                    Column {
                        spacing: 2
                        Repeater {
                            model: [qsTr("Picture"),qsTr("Speech"),qsTr("Subtitles")]
                            delegate: Label { required property string modelData; height: 20; width: 68; text: modelData; color: colors.text; font.pixelSize: 12 }
                        }
                    }
                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: strip.width
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.horizontal: ScrollBar {}
                        Row {
                            id: strip
                            spacing: 2
                            Repeater {
                                model: shots.length
                                delegate: Column {
                                    id: segment
                                    required property int index
                                    readonly property var s: shots[index]
                                    readonly property var l: s?.lines[language]
                                    width: Math.max(68, (s?.seconds ?? 1) * 31)
                                    spacing: 2
                                    Repeater {
                                        model: [segment.s?.description || "", segment.l?.narration || "", segment.l?.subtitle || segment.l?.narration || ""]
                                        delegate: Rectangle {
                                            required property string modelData
                                            required property int index
                                            width: segment.width
                                            height: 20
                                            radius: 3
                                            color: [colors.light, colors.readyFill, colors.pendingFill][index]
                                            opacity: index === 1 && !doc.tracks.speech || index === 2 && !doc.tracks.subtitles ? 0.35 : 1
                                            border.color: segment.index === root.current ? colors.accent : "transparent"
                                            Text {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                text: modelData; textFormat: Text.PlainText
                                                elide: Text.ElideRight; font.pixelSize: 11
                                                verticalAlignment: Text.AlignVCenter
                                                color: [colors.text, colors.readyText, colors.pendingText][index]
                                            }
                                        }
                                    }
                                    TapHandler { onTapped: select(segment.index) }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
