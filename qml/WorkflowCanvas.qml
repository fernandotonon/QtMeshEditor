import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "qrc:/menus"

Rectangle {
    id: root
    EditorPalette {
        id: theme
    }
    readonly property bool dark: theme.window.hslLightness < .5
    readonly property color accent: theme.accent
    readonly property color surface: theme.base
    readonly property color background: theme.window
    readonly property color recessed: theme.window
    readonly property color hoverSurface: theme.light
    readonly property color outline: theme.mid
    readonly property color ink: theme.windowText
    readonly property color muted: theme.placeholderText
    readonly property color danger: theme.errorText
    color: background
    property var selection: []
    property string selected: ""
    property string sourcePort: ""
    property string feedback: ""
    Dialog {
        id: taskDialog
        title: "Rodin task ID"
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Close
        contentItem: TextField {
            id: taskIdField
            readOnly: true
            selectByMouse: true
            Accessible.name: "Rodin task ID"
        }
        onOpened: { taskIdField.forceActiveFocus(); taskIdField.selectAll() }
    }
    property var registry: workflow.operationList
    readonly property var cards: workflow.cards()
    readonly property var pendingSource: sourcePort ? workflow.nodes.find(n => n.id === sourcePort) : null
    onPendingSourceChanged: if (!pendingSource && sourcePort) sourcePort = ""
    readonly property var pendingOperation: pendingSource ? operationFor(pendingSource.op) : null
    property bool showMore: false
    property var current: workflow.nodes.find(n => n.id === selected)
    property bool sceneSelected: !!current && current.op === "Import scene"
    property bool audioSelected: !!current && current.op === "Import audio"
    property bool imageSelected: !!current && current.op === "Import image"
    readonly property real cardWidth: 248
    readonly property real cardHeight: 186
    readonly property int firstPin: 53
    readonly property int secondPin: 73

    function operationFor(name) {
        return registry.find(op => op.name === name);
    }

    function acceptsSource(op) {
        if (!pendingOperation)
            return true;
        if (pendingOperation.output === "File") {
            if (pendingOperation.name === "Import audio")
                return op.name === "Lip sync";
            return pendingOperation.category === "Quality" && op.name === "Compare statistics";
        }
        return op.input === pendingOperation.output || op.secondary === pendingOperation.output;
    }

    function libraryRows(search) {
        const term = search.trim().toLowerCase();
        const rows = [];
        let section = "";
        let more = false;
        for (const entry of cards) {
            const mode = entry.modes.find(m => {
                const op = operationFor(m.name);
                if (!op.available || !acceptsSource(op))
                    return false;
                const aliases = op.name === "Generate image" ? "create image" : "";
                return [entry.title, m.name, m.label, op.category, aliases].some(
                    label => label.toLowerCase().includes(term));
            });
            if (!mode)
                continue;
            if (!term && !entry.section && !pendingOperation) {
                if (!more)
                    rows.push({ toggle: true, title: showMore ? "−  Fewer tools" : "+  More tools" });
                more = true;
                if (!showMore)
                    continue;
            } else if (!term && section !== entry.section) {
                section = entry.section;
                rows.push({ heading: true, title: section || "More tools" });
            }
            const specific = mode.label && (mode.name !== entry.modes[0].name
                                         || term && !entry.title.toLowerCase().includes(term));
            rows.push({ title: entry.title, name: mode.name, detail: specific ? mode.label : "" });
        }
        return rows;
    }

    // The host may stage a prompt. Running it is a separate user decision.
    function stageImage(prompt) {
        sourcePort = ""
        const before = selected
        addCard("Generate image")
        if (selected && selected !== before) {
            workflow.edit(selected, prompt)
            Qt.callLater(root.fit)
        }
    }

    function addCard(name) {
        const nodes = workflow.nodes;
        const anchor = pendingSource || nodes[nodes.length - 1];
        const x = anchor ? anchor.x + cardWidth + 52 : 20;
        let y = anchor ? anchor.y : 20;
        while (nodes.some(n => Math.abs(n.x - x) < cardWidth && Math.abs(n.y - y) < cardHeight))
            y += cardHeight + 30;
        const id = workflow.add(name, x, y, pendingSource ? pendingSource.id : "");
        if (!id)
            return;
        sourcePort = "";
        feedback = "";
        selected = id;
        selection = [id];
        query.clear();
        fit();
        if (name === "Import scene" || name === "Import mesh" || name === "Import audio")
            browse(id);
    }

    function portColor(type) {
        const colors = dark ? { Image: "#e7aa75", Mesh: "#69dfaf", Material: "#c3a5ff",
                            Skeleton: "#a7ce7a", Animation: "#f0a7ce", File: "#87baff" }
                            : { Image: "#a65a22", Mesh: "#127450", Material: "#7955b4",
                            Skeleton: "#588029", Animation: "#a3467a", File: "#3269aa" };
        return colors[type] || muted;
    }

    function selectNode(node, extend) {
        if (extend)
            selection = selection.includes(node.id) ? selection.filter(id => id !== node.id)
                                                   : selection.concat([node.id]);
        else if (!selection.includes(node.id))
            selection = node.group ? workflow.nodes.filter(n => n.group === node.group).map(n => n.id)
                                   : [node.id];
        selected = selection.includes(node.id) ? node.id : (selection[0] || "");
    }

    function connectInput(id, second) {
        if (!sourcePort) {
            feedback = "Select an output pin first";
            return;
        }
        feedback = workflow.link(sourcePort, id, second) ? "" : "These pins cannot be connected";
        sourcePort = "";
    }

    function parameterLabel(op) {
        switch (op) {
        case "Optimize": return "Reduction fraction";
        case "Bake VAT": return "Animation clip";
        case "Memory budget": return "GPU memory budget";
        default: return "Prompt";
        }
    }
    function browse(id) {
        selected = id;
        selection = [id];
        canvasChooseInput.trigger();
    }
    component ActionButton: AbstractButton {
        id: action
        property bool primary: false
        property bool flatStyle: false
        property bool danger: false
        property bool alignLeft: false
        property string accessibleLabel: text
        Accessible.name: accessibleLabel
        implicitWidth: contentItem.implicitWidth + 22
        implicitHeight: 30
        opacity: enabled ? 1 : 0.42
        hoverEnabled: true
        contentItem: Text {
            text: action.text
            color: action.primary ? theme.highlightedText : action.danger ? root.danger : root.ink
            font.pixelSize: 12
            font.weight: action.primary ? Font.DemiBold : Font.Medium
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: action.alignLeft ? Text.AlignLeft : Text.AlignHCenter
            leftPadding: action.alignLeft ? 8 : 0
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 7
            color: action.primary ? (action.hovered ? Qt.lighter(theme.highlight, 1.12) : theme.highlight) : action.hovered || action.checked ? root.hoverSurface : action.flatStyle ? "transparent" : root.recessed
            border.width: action.activeFocus || (!action.flatStyle && !action.primary) ? 1 : 0
            border.color: action.activeFocus ? root.accent : root.outline
        }
    }
    component Port: AbstractButton {
        id: port
        width: 20
        height: 20
        property color pinColor: root.accent
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 11
                height: 11
                radius: width / 2
                color: port.highlight || port.hovered ? port.pinColor : root.surface
                border.color: port.pinColor
                border.width: 2
            }
        }
        property bool highlight: false
        ToolTip.visible: hovered
        ToolTip.text: text
        Accessible.name: text
    }
    property bool sourceSelected: !!current && (current.op.startsWith("Import") || current.op === "Manual edit checkpoint")
    property string meshArtifact: current && (root.registry.find(op => op.name === current.op).output === "Mesh"
                                              || (current.artifact || "").endsWith(".glb")) ? current.artifact || "" : ""

    component CardChoice: ThemedComboBox {
        font.pixelSize: 12
    }

    component CardField: TextField {
        implicitHeight: 31
        leftPadding: 9
        rightPadding: 9
        selectByMouse: true
        color: root.ink
        placeholderTextColor: root.muted
        font.pixelSize: 12
        background: Rectangle {
            radius: 7
            color: root.recessed
            border.color: parent.activeFocus ? root.accent : root.outline
        }
    }

    readonly property url previewImageUrl: preview.thumbnail

    function openPreview(title, thumbnail) {
        preview.title = title;
        preview.thumbnail = thumbnail;
        preview.open();
    }

    Popup {
        id: preview
        property string title
        property url thumbnail
        objectName: "canvasThumbnailPreview"
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 52, 820)
        height: Math.min(root.height - 52, 680)
        padding: 16
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            radius: 14
            color: root.surface
            border.color: root.outline
        }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: preview.title
                    elide: Text.ElideRight
                    color: root.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                ActionButton {
                    objectName: "canvasSaveThumbnail"
                    text: "Save image…"
                    enabled: expandedImage.status === Image.Ready
                    onClicked: canvasSaveThumbnail.trigger()
                }
                ActionButton { text: "Close"; onClicked: preview.close() }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 9
                color: root.recessed
                Image {
                    id: expandedImage
                    anchors.fill: parent
                    anchors.margins: 8
                    source: preview.visible ? preview.thumbnail : ""
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    anchors.centerIn: parent
                    visible: expandedImage.status === Image.Error
                    color: root.muted
                    text: "Preview could not be loaded"
                }
            }
        }
    }
    property real zoom: 1
    property real panX: 20
    property real panY: 30
    function fit() {
        let nodes = workflow.nodes;
        if (!nodes.length || field.width <= 0 || field.height <= 0)
            return;
        let left = Math.min(...nodes.map(n => n.x)), top = Math.min(...nodes.map(n => n.y));
        zoom = Math.min(1, field.width / (Math.max(...nodes.map(n => n.x)) + root.cardWidth + 16 - left), field.height / (Math.max(...nodes.map(n => n.y)) + root.cardHeight + 16 - top));
        panX = 8 - left * zoom;
        panY = 8 - top * zoom;
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 10
        Rectangle {
            Layout.preferredWidth: 196
            Layout.minimumWidth: 166
            Layout.fillHeight: true
            color: root.surface
            radius: 12
            border.color: root.outline

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 9
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: root.pendingSource ? "Next step" : "Node library"
                        color: root.ink
                        font.weight: Font.DemiBold
                        font.pixelSize: 17
                    }
                    ActionButton {
                        visible: !!root.pendingSource
                        flatStyle: true
                        text: "×"
                        accessibleLabel: "Cancel connection"
                        onClicked: root.sourcePort = ""
                    }
                }
                CardField {
                    id: query
                    objectName: "canvasSearch"
                    placeholderText: "Search all tools…"
                    Layout.fillWidth: true
                }
                ListView {
                    id: library
                    objectName: "canvasLibrary"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: root.libraryRows(query.text)
                    ScrollBar.vertical: ScrollBar {}
                    function revealTools() {
                        if (root.showMore)
                            positionViewAtIndex(model.findIndex(row => row.toggle), ListView.Beginning);
                        else
                            positionViewAtBeginning();
                    }
                    delegate: ActionButton {
                        required property var modelData
                        objectName: modelData.toggle ? "canvasMore" : "canvasAdd_" + (modelData.name || "")
                        width: library.width - 5
                        height: modelData.heading ? 22 : modelData.detail ? 43 : 25
                        text: modelData.title
                        flatStyle: true
                        enabled: !modelData.heading && (modelData.toggle || !workflow.busy)
                        opacity: enabled || modelData.heading ? 1 : 0.42
                        contentItem: Column {
                            leftPadding: 7
                            topPadding: modelData.heading ? 6 : 5
                            Text {
                                width: parent.width - 10
                                text: modelData.title
                                font.pixelSize: modelData.heading ? 11 : 12
                                font.weight: modelData.heading || modelData.toggle ? Font.DemiBold : Font.Medium
                                color: modelData.heading ? root.muted : modelData.toggle ? root.accent : root.ink
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: !!modelData.detail
                                text: modelData.detail || ""
                                color: root.muted
                                font.pixelSize: 11
                            }
                        }
                        onClicked: {
                            if (modelData.toggle) {
                                root.showMore = !root.showMore;
                                Qt.callLater(library.revealTools);
                            } else {
                                root.addCard(modelData.name);
                            }
                        }
                    }
                    Label {
                        visible: !library.count
                        width: parent.width
                        padding: 8
                        wrapMode: Text.WordWrap
                        text: query.text.trim() ? "No matching tools" : "No compatible next steps"
                        color: root.muted
                    }
                }
                ActionButton {
                    Layout.fillWidth: true
                    text: "Plan with agent…"
                    onClicked: canvasPlanner.trigger()
                }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton { text: "Undo"; Layout.fillWidth: true; enabled: !workflow.busy; onClicked: workflow.undo() }
                    ActionButton { text: "Redo"; Layout.fillWidth: true; enabled: !workflow.busy; onClicked: workflow.redo() }
                }
                ActionButton {
                    primary: !workflow.busy
                    danger: workflow.busy
                    Layout.fillWidth: true
                    text: workflow.cancelling ? "Cancelling…" : workflow.busy ? "Cancel workflow" : "Run workflow"
                    enabled: !workflow.cancelling
                    onClicked: workflow.busy ? workflow.cancel() : workflow.run("", false)
                }
            }
        }
        Rectangle {
            id: field
            Layout.preferredWidth: 700
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.background
            clip: true
            HoverHandler {
                id: pointer
                onPointChanged: if (root.sourcePort) wires.requestPaint()
                onHoveredChanged: wires.requestPaint()
            }
            MouseArea {
                anchors.fill: parent
                property point start
                onPressed: mouse => {
                    start = Qt.point(mouse.x - root.panX, mouse.y - root.panY);
                    root.sourcePort = "";
                    root.feedback = "";
                    root.selected = "";
                    root.selection = [];
                }
                onPositionChanged: mouse => {
                    if (pressed) {
                        root.panX = mouse.x - start.x;
                        root.panY = mouse.y - start.y;
                    }
                }
                onWheel: wheel => {
                    let z = Math.max(.15, Math.min(4, root.zoom * Math.pow(1.15, wheel.angleDelta.y / 120)));
                    root.panX = wheel.x - (wheel.x - root.panX) * z / root.zoom;
                    root.panY = wheel.y - (wheel.y - root.panY) * z / root.zoom;
                    root.zoom = z;
                }
            }
            Canvas {
                id: wires
                anchors.fill: parent
                Connections {
                    target: workflow
                    function onChanged() {
                        wires.requestPaint();
                    }
                }
                Connections {
                    target: root
                    function onSourcePortChanged() {
                        wires.requestPaint();
                    }
                    function onDarkChanged() {
                        wires.requestPaint();
                    }
                    function onZoomChanged() {
                        wires.requestPaint();
                    }
                    function onPanXChanged() {
                        wires.requestPaint();
                    }
                    function onPanYChanged() {
                        wires.requestPaint();
                    }
                }
                onPaint: {
                    let c = getContext("2d");
                    c.reset();
                    const step = 24 * Math.max(.5, root.zoom);
                    c.fillStyle = root.outline;
                    c.globalAlpha = .75;
                    for (let x = root.panX % step; x < width; x += step)
                        for (let y = root.panY % step; y < height; y += step)
                            c.fillRect(x, y, 1.25, 1.25);
                    c.globalAlpha = 1;
                    c.translate(root.panX, root.panY);
                    c.scale(root.zoom, root.zoom);
                    c.lineWidth = 2.4;
                    let nodes = workflow.nodes;
                    let positions = {};
                    for (let n of nodes)
                        positions[n.id] = n;
                    for (let i = 0; i < nodeItems.count; ++i) {
                        let item = nodeItems.itemAt(i);
                        if (item)
                            positions[item.modelData.id] = item;
                    }
                    for (let node of nodes) {
                        for (let port of ["parent", "second"]) {
                            let n = positions[node.id], p = positions[node[port]];
                            let offset = port === "parent" ? root.firstPin : root.secondPin;
                            if (!p)
                                continue;
                            c.beginPath();
                            const source = nodes.find(entry => entry.id === node[port]);
                            const descriptor = root.registry.find(op => op.name === source.op);
                            c.strokeStyle = root.portColor(descriptor.output);
                            const turn = Math.max(32, Math.min(120, Math.abs(n.x - p.x - root.cardWidth) * .5));
                            c.moveTo(p.x + root.cardWidth, p.y + root.firstPin);
                            c.bezierCurveTo(p.x + root.cardWidth + turn, p.y + root.firstPin,
                                            n.x - turn, n.y + offset, n.x, n.y + offset);
                            c.stroke();
                        }
                    }
                    const pending = positions[root.sourcePort];
                    if (pending && pointer.hovered) {
                        const originX = pending.x + root.cardWidth;
                        const originY = pending.y + root.firstPin;
                        const endX = (pointer.point.position.x - root.panX) / root.zoom;
                        const endY = (pointer.point.position.y - root.panY) / root.zoom;
                        const turn = Math.min(120, Math.max(30, Math.abs(endX - originX) * .45));
                        const source = nodes.find(node => node.id === root.sourcePort);
                        c.strokeStyle = root.portColor(root.registry.find(op => op.name === source.op).output);
                        c.globalAlpha = .72;
                        c.beginPath();
                        c.moveTo(originX, originY);
                        c.bezierCurveTo(originX + turn, originY, endX - turn, endY, endX, endY);
                        c.stroke();
                    }
                }
            }
            Item {
                x: root.panX
                y: root.panY
                scale: root.zoom
                transformOrigin: Item.TopLeft
                Repeater {
                    id: nodeItems
                    model: workflow.nodes
                    Rectangle {
                        id: card
                        objectName: "canvasNode_" + modelData.id
                        onXChanged: wires.requestPaint()
                        onYChanged: wires.requestPaint()
                        required property var modelData
                        x: modelData.x
                        y: modelData.y
                        width: root.cardWidth
                        height: root.cardHeight
                        radius: 11
                        color: root.surface
                        border.width: selectedCard ? 2 : 1
                        border.color: selectedCard ? root.accent : root.outline
                        z: selectedCard ? 1 : 0
                        readonly property bool selectedCard: root.selection.includes(modelData.id)
                        readonly property var operation: root.operationFor(modelData.op)
                        readonly property var entry: root.cards.find(c => c.modes.some(m => m.name === modelData.op))
                        readonly property var modes: entry.modes.filter(m => m.name === modelData.op || root.operationFor(m.name).available)
                        readonly property bool modePicker: modes.length > 1
                        readonly property var parameter: operation.parameters.value
                        readonly property bool running: modelData.status === "Running"
                        readonly property bool hasError: !!modelData.status && !running && modelData.status !== "Ready"
                        readonly property bool editableFile: !!parameter && parameter.type === "file"
                        readonly property bool editableText: !!parameter && (parameter.type === "text" || parameter.type === "number")
                        readonly property string fileName: modelData.value ? modelData.value.split(/[/\\]/).pop() : ""
                        readonly property string thumbnail: {
                            const node = modelData;
                            return node.thumbnail || (node.op === "Import image" ? workflow.thumbnail(node.id) : "");
                        }
                        readonly property color outputColor: root.portColor(operation.output)

                        MouseArea {
                            anchors.fill: parent
                            drag.target: workflow.busy ? null : card
                            onPressed: mouse => root.selectNode(card.modelData, !!(mouse.modifiers & Qt.ShiftModifier))
                            onReleased: {
                                const dx = card.x - card.modelData.x, dy = card.y - card.modelData.y;
                                if (dx || dy)
                                    workflow.translate(root.selection, dx, dy);
                            }
                        }

                        Rectangle {
                            x: 5
                            y: 5
                            width: parent.width - 10
                            height: 35
                            radius: 7
                            color: Qt.tint(root.recessed, Qt.rgba(card.outputColor.r, card.outputColor.g, card.outputColor.b, .12))
                        }
                        RowLayout {
                            x: 13
                            y: 7
                            width: parent.width - 23
                            height: 31
                            spacing: 8
                            Rectangle { implicitWidth: 4; implicitHeight: 15; radius: 2; color: card.outputColor }
                            Label {
                                Layout.fillWidth: true
                                text: card.modelData.clipName ? card.entry.title + " · " + card.modelData.clipName : card.entry.title
                                color: root.ink
                                font.weight: Font.DemiBold
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                            ActionButton {
                                text: "⋯"
                                flatStyle: true
                                implicitWidth: 29
                                implicitHeight: 27
                                accessibleLabel: "Node actions"
                                onClicked: {
                                    root.selectNode(card.modelData, false);
                                    nodeMenu.open();
                                }
                                ThemedMenu {
                                    id: nodeMenu
                                    y: parent.height
                                    ThemedMenuItem {
                                        text: "Batch inputs…"
                                        enabled: !workflow.busy && card.modelData.op.startsWith("Import")
                                        onTriggered: canvasBatch.trigger()
                                    }
                                    ThemedMenuSeparator {}
                                    ThemedMenuItem {
                                        text: "Disconnect input"
                                        enabled: !workflow.busy && !!card.modelData.parent
                                        onTriggered: workflow.unlink(card.modelData.id)
                                    }
                                    ThemedMenuItem {
                                        text: "Disconnect second input"
                                        enabled: !workflow.busy && !!card.modelData.second
                                        onTriggered: workflow.unlink(card.modelData.id, true)
                                    }
                                    ThemedMenuItem {
                                        text: "Group selection"
                                        enabled: !workflow.busy && root.selection.length > 1
                                        onTriggered: workflow.group(root.selection, true)
                                    }
                                    ThemedMenuItem {
                                        text: "Ungroup"
                                        enabled: !workflow.busy && !!card.modelData.group
                                        onTriggered: workflow.group(workflow.nodes.filter(n => n.group === card.modelData.group).map(n => n.id), false)
                                    }
                                    ThemedMenuSeparator {}
                                    ThemedMenuItem {
                                        text: "Remove node"
                                        enabled: !workflow.busy
                                        onTriggered: workflow.remove(card.modelData.id)
                                    }
                                }
                            }
                        }

                        Label {
                            x: 13; y: root.firstPin - height / 2
                            text: card.operation.input || ""
                            color: root.portColor(card.operation.input)
                            font.pixelSize: 11
                        }
                        Label {
                            x: 13; y: root.secondPin - height / 2
                            text: card.operation.secondary ? card.operation.secondary + " 2" : ""
                            color: root.portColor(card.operation.secondary)
                            font.pixelSize: 11
                        }
                        Label {
                            anchors.right: parent.right
                            anchors.rightMargin: 13
                            y: root.firstPin - height / 2
                            text: card.operation.output
                            color: card.outputColor
                            font.pixelSize: 11
                        }

                        CardChoice {
                            objectName: "canvasMode_" + card.modelData.id
                            visible: card.modePicker
                            enabled: !workflow.busy
                            x: 12
                            y: card.parameter || card.thumbnail ? 62 : 90
                            width: parent.width - 24
                            height: 27
                            Accessible.name: card.entry.title === "Export model" ? "Export format" : card.entry.title + " mode"
                            model: card.modes.map(m => m.label)
                            currentIndex: card.modes.findIndex(m => m.name === card.modelData.op)
                            onActivated: index => workflow.changeMode(card.modelData.id, card.modes[index].name)
                        }
                        RowLayout {
                            x: 12
                            y: card.modePicker ? 91 : 87
                            width: parent.width - 24
                            height: card.modePicker ? 52 : 58
                            spacing: 9
                            AbstractButton {
                                id: thumbnailButton
                                objectName: "canvasThumbnail_" + card.modelData.id
                                Layout.preferredWidth: 58
                                Layout.fillHeight: true
                                visible: !!card.thumbnail
                                hoverEnabled: true
                                Accessible.name: "Expand preview of " + card.modelData.op
                                ToolTip.visible: hovered
                                ToolTip.text: "Expand preview"
                                background: Rectangle {
                                    radius: 7
                                    color: root.recessed
                                    border.color: thumbnailButton.hovered ? root.accent : root.outline
                                }
                                contentItem: Image {
                                    source: card.thumbnail
                                    sourceSize.width: 160
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                }
                                onClicked: root.openPreview(card.modelData.op + " preview", card.thumbnail)
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: card.editableFile ? card.fileName || "Source file"
                                        : card.editableText ? root.parameterLabel(card.modelData.op) : "Backend"
                                    visible: !!card.parameter
                                    font.pixelSize: 10
                                    color: root.muted
                                    elide: Text.ElideMiddle
                                }
                                ActionButton {
                                    Layout.fillWidth: true
                                    visible: card.editableFile
                                    text: card.fileName ? "Change file…" : "Choose file…"
                                    enabled: !workflow.busy
                                    onClicked: root.browse(card.modelData.id)
                                }
                                CardField {
                                    objectName: "canvasParameter_" + card.modelData.id
                                    Layout.fillWidth: true
                                    visible: card.editableText
                                    enabled: !workflow.busy
                                    Accessible.name: root.parameterLabel(card.modelData.op)
                                    text: card.editableText ? card.modelData.value || "" : ""
                                    onEditingFinished: {
                                        if (text !== (card.modelData.value || ""))
                                            workflow.edit(card.modelData.id, text);
                                    }
                                }
                                CardChoice {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 31
                                    visible: !!card.parameter && card.parameter.type === "enum"
                                    enabled: !workflow.busy
                                    Accessible.name: "Generation backend"
                                    model: visible ? card.parameter.choices : []
                                    currentIndex: model.indexOf(card.modelData.value || "auto")
                                    displayText: currentText === "rodin" ? qsTr("Rodin (cloud)")
                                                 : currentIndex < 0 && card.modelData.value === "meshy"
                                                 ? "Meshy (key required)" : currentText
                                    onActivated: workflow.edit(card.modelData.id, currentText)
                                }
                                Item { Layout.fillWidth: true; visible: !card.parameter }
                            }
                        }

                        Rectangle { x: 12; y: 146; width: parent.width - 24; height: 1; color: root.outline }
                        RowLayout {
                            x: 12
                            y: 150
                            width: parent.width - 24
                            height: 30
                            spacing: 6
                            Label {
                                Layout.fillWidth: true
                                text: card.running && workflow.cancelling ? "Cancelling…"
                                    : card.modelData.stage ? card.modelData.stage + " " + card.modelData.progress + "%"
                                    : card.modelData.status || "Pending"
                                color: card.hasError ? root.danger : root.muted
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                HoverHandler { id: statusHover }
                                ToolTip.visible: statusHover.hovered && (truncated || !!card.modelData.meshyTaskId || !!card.modelData.rodinTaskId)
                                ToolTip.text: card.modelData.rodinTaskId
                                    ? text + "\nRodin task: " + card.modelData.rodinTaskId
                                    : card.modelData.meshyTaskId
                                    ? text + "\nMeshy task: " + card.modelData.meshyTaskId : text
                            }
                            Button {
                                visible: !!card.modelData.rodinTaskId
                                text: "ID"
                                Accessible.name: "Show and copy Rodin task ID"
                                onClicked: {
                                    taskIdField.text = card.modelData.rodinTaskId
                                    taskDialog.open()
                                }
                            }
                            ActionButton {
                                visible: !!card.modelData.artifact && (card.operation.output === "Mesh" || card.modelData.artifact.endsWith(".glb"))
                                text: "Edit"
                                accessibleLabel: "Open mesh in editor"
                                onClicked: {
                                    root.selected = card.modelData.id;
                                    canvasOpenArtifact.trigger();
                                }
                            }
                            ActionButton {
                                objectName: "canvasRun_" + card.modelData.id
                                primary: !card.running && card.operation.category === "Generation"
                                danger: card.running
                                text: card.running ? "Cancel" : card.modelData.artifact ? "Rerun" : "Run"
                                enabled: card.running ? !workflow.cancelling : !workflow.busy
                                onClicked: card.running ? workflow.cancel() : workflow.run(card.modelData.id, true)
                            }
                        }
                        ProgressBar {
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 9
                            anchors.rightMargin: 9
                            anchors.bottomMargin: 3
                            height: 3
                            visible: card.running
                            indeterminate: visible && (workflow.cancelling || card.modelData.progress === undefined)
                            value: (card.modelData.progress || 0) / 100
                        }
                        Port {
                            x: -width / 2
                            y: root.firstPin - height / 2
                            visible: !!card.operation.input
                            enabled: !workflow.busy
                            highlight: !!card.modelData.parent
                            pinColor: root.portColor(card.operation.input)
                            text: "Connect " + card.operation.input + " input"
                            onClicked: root.connectInput(card.modelData.id, false)
                        }
                        Port {
                            x: -width / 2
                            y: root.secondPin - height / 2
                            visible: !!card.operation.secondary
                            enabled: !workflow.busy
                            highlight: !!card.modelData.second
                            pinColor: root.portColor(card.operation.secondary)
                            text: "Connect second " + card.operation.secondary + " input"
                            onClicked: root.connectInput(card.modelData.id, true)
                        }
                        Port {
                            x: parent.width - width / 2
                            y: root.firstPin - height / 2
                            enabled: !workflow.busy
                            objectName: "canvasOutput_" + card.modelData.id
                            text: card.operation.output + " output"
                            pinColor: card.outputColor
                            highlight: root.sourcePort === card.modelData.id
                            onClicked: {
                                query.clear();
                                root.sourcePort = highlight ? "" : card.modelData.id;
                                root.feedback = "";
                            }
                        }
                    }
                }
            }
            Rectangle {
                id: mini
                visible: workflow.nodes.length > 1
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 10
                anchors.bottomMargin: 62
                width: 128
                height: 76
                radius: 5
                color: root.surface
                border.color: root.outline
                clip: true
                property var bounds: {
                    let nodes = workflow.nodes;
                    if (!nodes.length)
                        return {
                            x: 0,
                            y: 0,
                            scale: 1
                        };
                    let x = Math.min(...nodes.map(n => n.x)), y = Math.min(...nodes.map(n => n.y));
                    return {
                        x: x,
                        y: y,
                        scale: Math.min((width - 8) / (Math.max(...nodes.map(n => n.x)) + root.cardWidth - x), (height - 8) / (Math.max(...nodes.map(n => n.y)) + root.cardHeight - y))
                    };
                }
                Repeater {
                    model: workflow.nodes
                    Rectangle {
                        x: 4 + (modelData.x - mini.bounds.x) * mini.bounds.scale
                        y: 4 + (modelData.y - mini.bounds.y) * mini.bounds.scale
                        width: root.cardWidth * mini.bounds.scale
                        height: root.cardHeight * mini.bounds.scale
                        radius: 2
                        color: modelData.id === root.selected ? root.accent : root.outline
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: mouse => {
                        root.panX = field.width / 2 - root.zoom * (mini.bounds.x + (mouse.x - 4) / mini.bounds.scale);
                        root.panY = field.height / 2 - root.zoom * (mini.bounds.y + (mouse.y - 4) / mini.bounds.scale);
                    }
                }
            }
            Column {
                anchors.centerIn: parent
                visible: workflow.nodes.length === 0
                spacing: 7
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Build a workflow"
                    color: root.ink
                    font.pixelSize: 24
                    font.weight: Font.DemiBold
                }
                Label {
                    text: "Add an operation from the library or start with a template."
                    color: root.muted
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 61
                visible: !!text
                text: root.feedback || (root.pendingSource ? "Choose a next step or select an input pin" : "")
                color: root.ink
                padding: 8
                background: Rectangle { color: root.surface; radius: 7; border.color: root.outline }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                width: viewActions.implicitWidth + 12
                height: viewActions.implicitHeight + 10
                color: root.surface
                border.color: root.outline
                radius: 8
                Row {
                    id: viewActions
                    anchors.centerIn: parent
                    spacing: 4

                    ActionButton {
                        text: "−"
                        onClicked: root.zoom = Math.max(.15, root.zoom / 1.2)
                    }
                    ActionButton {
                        text: "+"
                        onClicked: root.zoom = Math.min(4, root.zoom * 1.2)
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Math.round(root.zoom * 100) + "%"
                        color: root.muted
                        leftPadding: 4
                        rightPadding: 4
                    }
                    ActionButton {
                        text: "Fit to content"
                        onClicked: root.fit()
                    }
                    ActionButton {
                        text: "Auto layout"
                        enabled: !workflow.busy
                        onClicked: {
                            workflow.autoLayout(root.cardWidth + 54, root.cardHeight + 30);
                            root.fit();
                        }
                    }
                }
            }
        }
    }
}
