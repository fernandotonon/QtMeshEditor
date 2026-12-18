import QtQuick
import QtQuick.Window
import QtQuick.Controls
import PropertiesPanel 1.0

/**
 * Detached, full-size texture editor window. Mirrors the texture-paint
 * 2D preview in the right inspector — same data URI, same paint pipeline
 * via TexturePaintController.beginStrokeUV/updateStrokeUV/endStrokeUV.
 * Live-syncs with the 3D viewport: paints on the detached canvas update
 * the in-engine texture in real time, and strokes done on the 3D mesh
 * update this canvas at the next preview refresh.
 *
 * Slice 3 of the paint-image-editing-tools epic.
 */
Window {
    id: editorWindow
    title: TexturePaintController.currentTextureName.length > 0
        ? ("Texture Editor — " + TexturePaintController.currentTextureName)
        : "Texture Editor"
    width: 720
    height: 760
    minimumWidth: 480
    minimumHeight: 520
    SystemPalette { id: colors }
    color: colors.window
    flags: Qt.Window | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint

    // Mirror everything we need from TexturePaintController. The whole
    // window is invisible when no paint session is active — the
    // "Open Editor Window" button only enables once the session exists.
    // Full-resolution preview source. Bound to fullResPreviewUrl
    // which returns `image://paintbuffer/current?v=N` — the version
    // number invalidates QML's Image cache on each refresh and the
    // paintbuffer image provider hands back a QImage view of the
    // live buffer (no PNG encode, no base64). Roughly 100x cheaper
    // than re-encoding the buffer to a data URI every stroke.
    property string previewUri: TexturePaintController.fullResPreviewUrl
    property string maskOverlayUri: TexturePaintController.maskOverlayDataUri
    property bool   hasSession: TexturePaintController.hasActiveSession
    property bool   hasMask: TexturePaintController.hasSelectionMask
    property int    maskCount: TexturePaintController.selectedPixelCount
    // #1017: last inpaint outcome (blank until the button is used).
    property string inpaintStatus: ""
    property real   hoverU: -1
    property real   hoverV: -1

    Connections {
        target: TexturePaintController
        function onPreviewChanged() {
            // Inspector thumbnail update — irrelevant for the editor
            // window itself, but keep the binding warm for the
            // mask / UV overlays that still read other URI props.
        }
        function onFullResPreviewChanged() {
            editorWindow.previewUri = TexturePaintController.fullResPreviewUrl
        }
        function onSmartSelectChanged() {
            editorWindow.maskOverlayUri = TexturePaintController.maskOverlayDataUri
            editorWindow.hasMask = TexturePaintController.hasSelectionMask
            editorWindow.maskCount = TexturePaintController.selectedPixelCount
        }
        function onSessionChanged() {
            editorWindow.hasSession = TexturePaintController.hasActiveSession
            // When the session is torn down (mesh removed, mode change,
            // target switch), wipe the stale preview/mask so the
            // detached window doesn't show last-session's contents.
            if (!editorWindow.hasSession) {
                editorWindow.previewUri = ""
                editorWindow.maskOverlayUri = ""
                editorWindow.hoverU = -1
                editorWindow.hoverV = -1
            }
        }
        function onHoveredUVChanged(u, v) {
            editorWindow.hoverU = u
            editorWindow.hoverV = v
        }
    }

    // Top toolbar — tool selector + current FG/BG color readout, mirroring
    // what's in the main toolbar so the user doesn't need to look away.
    Row {
        id: topBar
        spacing: 6
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            margins: 8
        }
        height: 30

        Repeater {
            model: [
                { tool: 0, label: "Paint",  glyph: "✏",  isWand: false },
                { tool: 1, label: "Erase",  glyph: "⌫",  isWand: false },
                { tool: 2, label: "Fill",   glyph: "⧉",  isWand: false },
                { tool: 3, label: "Pick",   glyph: "⊰",  isWand: false },
                { tool: 4, label: "Smudge", glyph: "∿",  isWand: false },
                { tool: 5, label: "Wand",   glyph: "",   isWand: true }
            ]
            Rectangle {
                width: 64; height: 28; radius: 3
                color: TexturePaintController.brushTool === modelData.tool
                    ? colors.light
                    : (winToolMa.containsMouse ? colors.light : colors.button)
                border.color: colors.mid; border.width: 1
                // Custom wand icon — see comment in PropertiesPanel.qml
                // for the rationale (sparkle/star glyphs look like the
                // AI button).
                Canvas {
                    id: winWandIcon
                    visible: modelData.isWand
                    width: 14; height: 14
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.strokeStyle = colors.text
                        ctx.lineWidth = 1.6
                        ctx.lineCap = "round"
                        ctx.beginPath()
                        ctx.moveTo(2.5, 11.5)
                        ctx.lineTo(11.5, 2.5)
                        ctx.stroke()
                        ctx.fillStyle = colors.text
                        ctx.beginPath()
                        ctx.arc(11.8, 2.2, 1.7, 0, Math.PI * 2)
                        ctx.fill()
                        ctx.beginPath()
                        ctx.arc(2.2, 11.8, 1.0, 0, Math.PI * 2)
                        ctx.fill()
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: !modelData.isWand
                    text: modelData.glyph + " " + modelData.label
                    color: colors.text; font.pixelSize: 11
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: winWandIcon.right
                    anchors.leftMargin: 4
                    visible: modelData.isWand
                    text: modelData.label
                    color: colors.text; font.pixelSize: 11
                }
                MouseArea {
                    id: winToolMa
                    anchors.fill: parent; hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: TexturePaintController.brushTool = modelData.tool
                }
            }
        }

        Item { width: 16; height: 1 } // spacer

        // UV wireframe overlay toggle. Mirrors the same toggle in
        // PropertiesPanel.qml so the user can flip the island wires
        // on from either window. State is shared via the singleton.
        Rectangle {
            width: 56; height: 28; radius: 3
            color: TexturePaintController.uvOverlayVisible
                ? colors.light
                : (uvToggleMa.containsMouse ? colors.light : colors.button)
            border.color: colors.mid; border.width: 1
            anchors.verticalCenter: parent.verticalCenter
            Text {
                anchors.centerIn: parent
                text: (TexturePaintController.uvOverlayVisible ? "✓ " : "") + "UV"
                color: colors.text; font.pixelSize: 11
            }
            MouseArea {
                id: uvToggleMa
                anchors.fill: parent; hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: TexturePaintController.uvOverlayVisible
                    = !TexturePaintController.uvOverlayVisible
            }
        }

        Item { width: 8; height: 1 } // spacer

        Text {
            text: editorWindow.hasMask ? (editorWindow.maskCount + " px") : ""
            color: colors.windowText
            font.pixelSize: 11
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // Main canvas. Inverted-letterbox layout: the canvas grows to fill,
    // preserving the texture's aspect ratio. MouseArea handles paint
    // strokes — same UV mapping as PropertiesPanel.qml.
    Rectangle {
        id: canvasBox
        anchors {
            top: topBar.bottom
            left: parent.left
            right: parent.right
            bottom: bottomBar.top
            margins: 8
        }
        color: colors.base
        border.color: colors.mid; border.width: 1

        Image {
            id: canvasImg
            anchors.centerIn: parent
            // Largest square that fits within the box.
            width:  Math.min(parent.width, parent.height) - 8
            height: width
            source: editorWindow.previewUri
            fillMode: Image.PreserveAspectFit
            smooth: false
            cache: false
            // sourceSize: (0,0) → load the source at its native size
            // so a 2048² texture stays 2048² in memory and renders
            // pixel-for-pixel when the user enlarges the window
            // past the displayed width. Without this Qt rasterises
            // to the displayed width and pixellates when the user
            // zooms the window.
            sourceSize: Qt.size(0, 0)
            onSourceChanged: canvasImg.update()
        }
        // UV-island wireframe overlay (toggleable). Same source as
        // the inspector thumbnail so toggling it from either window
        // is reflected everywhere.
        Image {
            anchors.fill: canvasImg
            visible: TexturePaintController.uvOverlayVisible
            opacity: 0.7
            source: TexturePaintController.uvOverlayDataUri
            fillMode: Image.PreserveAspectFit
            smooth: false
            cache: false
        }

        // Mask overlay (selection bounds rendered as a yellow tint).
        Image {
            anchors.fill: canvasImg
            visible: editorWindow.hasMask
            opacity: 0.85
            source: editorWindow.maskOverlayUri
            fillMode: Image.PreserveAspectFit
            smooth: false
            cache: false
        }
        // Painted-image rectangle. PreserveAspectFit letterboxes
        // non-square textures inside the square canvas, so we map
        // mouse coords against this inner rect instead of the
        // Image's container size — otherwise clicks/drags map to
        // wrong UVs on non-square textures.
        Item {
            id: paintedRect
            x: canvasImg.x + (canvasImg.width  - canvasImg.paintedWidth)  / 2
            y: canvasImg.y + (canvasImg.height - canvasImg.paintedHeight) / 2
            width:  canvasImg.paintedWidth
            height: canvasImg.paintedHeight
        }

        // Hover crosshair.
        Rectangle {
            visible: editorWindow.hoverU >= 0 && editorWindow.hoverV >= 0
            color: "#ff3030"
            width: 1; height: paintedRect.height
            x: paintedRect.x + Math.round(editorWindow.hoverU * paintedRect.width)
            y: paintedRect.y
        }
        Rectangle {
            visible: editorWindow.hoverU >= 0 && editorWindow.hoverV >= 0
            color: "#ff3030"
            width: paintedRect.width; height: 1
            x: paintedRect.x
            y: paintedRect.y + Math.round(editorWindow.hoverV * paintedRect.height)
        }

        // Brush footprint outline (circle for Round, square for Square).
        // Mirrors the same overlay rendered in PropertiesPanel.qml — the
        // detached editor should show identical UI for the same paint
        // pipeline.
        Rectangle {
            id: brushOutline
            visible: editorWindow.hoverU >= 0 && editorWindow.hoverV >= 0
                     && TexturePaintController.texturePaintRadiusUV > 0
            color: "transparent"
            border.color: "#ff3030"
            border.width: 1
            property real diameterPx: Math.max(2,
                Math.round(TexturePaintController.texturePaintRadiusUV * 2 * paintedRect.width))
            width: diameterPx
            height: diameterPx
            radius: TexturePaintController.brushShape === 1 ? 0 : diameterPx / 2
            x: paintedRect.x + Math.round(editorWindow.hoverU * paintedRect.width) - diameterPx / 2
            y: paintedRect.y + Math.round(editorWindow.hoverV * paintedRect.height) - diameterPx / 2
        }

        MouseArea {
            id: canvasMa
            anchors.fill: paintedRect
            hoverEnabled: true
            cursorShape: Qt.CrossCursor
            preventStealing: true
            property bool dragging: false

            function uvAt(mx, my) {
                if (paintedRect.width <= 0 || paintedRect.height <= 0)
                    return null
                const u = mx / paintedRect.width
                const v = my / paintedRect.height
                if (u < 0 || u > 1 || v < 0 || v > 1) return null
                return { u: u, v: v }
            }

            onPressed: (m) => {
                const uv = uvAt(m.x, m.y)
                if (!uv) return
                dragging = TexturePaintController.beginStrokeUV(uv.u, uv.v)
                m.accepted = true
            }
            onPositionChanged: (m) => {
                const uv = uvAt(m.x, m.y)
                if (!uv) {
                    TexturePaintController.clearHoveredUV()
                    return
                }
                TexturePaintController.setHoveredUV(uv.u, uv.v)
                if (dragging)
                    TexturePaintController.updateStrokeUV(uv.u, uv.v)
            }
            onReleased: (m) => {
                if (dragging) {
                    TexturePaintController.endStrokeUV()
                    dragging = false
                }
            }
            onCanceled: {
                if (dragging) {
                    TexturePaintController.endStrokeUV()
                    dragging = false
                }
            }
            onExited: TexturePaintController.clearHoveredUV()
        }
    }

    // Bottom action bar: save / load / bake / mask actions / "open in
    // external viewer". Keeps the most-used non-stroke actions one click
    // away without polluting the main inspector. Flow so buttons wrap
    // to a second line on narrow window widths instead of getting
    // clipped (minimumWidth is 480, the row had 9 buttons).
    Flow {
        id: bottomBar
        spacing: 6
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            margins: 8
        }

        Button {
            text: "Save…"
            enabled: editorWindow.hasSession
            onClicked: TexturePaintController.savePaintBufferInteractive()
        }
        Button {
            text: "Load…"
            enabled: editorWindow.hasSession
            onClicked: TexturePaintController.loadPaintBufferInteractive()
        }
        Button {
            // Explicit destructive write — the painted pixels only hit
            // disk when the user clicks this (or saves a new file).
            // Strokes alone are kept in memory.
            text: "Save to Original"
            enabled: editorWindow.hasSession
            ToolTip.text: "Overwrite the texture's source file on disk.\nCannot be undone outside the editor."
            ToolTip.visible: hovered
            ToolTip.delay: 400
            onClicked: TexturePaintController.bakeToOriginalFile()
        }
        Button {
            text: "Fill FG"
            enabled: editorWindow.hasMask
            onClicked: TexturePaintController.fillMaskWithFG()
        }
        Button {
            text: "Fill BG"
            enabled: editorWindow.hasMask
            onClicked: TexturePaintController.fillMaskWithBG()
        }
        Button {
            text: "Delete"
            enabled: editorWindow.hasMask
            onClicked: TexturePaintController.deleteMaskPixels()
        }
        Button {
            // #1017: AI-fill the selection from its surroundings.
            text: "Inpaint"
            // The header documents this binding: a button that can only ever
            // report "needs an ONNX build" is worse than no button.
            visible: TexturePaintController.inpaintAvailable()
            enabled: visible && editorWindow.hasMask
            ToolTip.text: "AI-fill the selection from its surroundings (LaMa).\nDownloads ~200 MB on first use."
            ToolTip.visible: hovered
            ToolTip.delay: 400
            onClicked: {
                editorWindow.inpaintStatus = TexturePaintController.inpaintModelPresent()
                        ? "Inpainting\u2026"
                        : "Downloading model (~200 MB)\u2026"
                Qt.callLater(function() {
                    var n = TexturePaintController.inpaintMaskPixels()
                    if (n > 0) editorWindow.inpaintStatus = "Inpainted " + n + " px"
                    else if (n === 0) editorWindow.inpaintStatus = "Nothing to inpaint"
                    else if (n === -2) editorWindow.inpaintStatus =
                        TexturePaintController.inpaintAvailable()
                            ? "Model unavailable (offline?)" : "Needs an ONNX build"
                    else if (n === -3) editorWindow.inpaintStatus = "Inpainting failed"
                    else editorWindow.inpaintStatus = "Select a region first"
                })
            }
        }
        Text {
            visible: editorWindow.inpaintStatus !== ""
            text: editorWindow.inpaintStatus
            color: palette.text
            font.pixelSize: 11
            verticalAlignment: Text.AlignVCenter
        }
        Button {
            text: "Invert"
            enabled: editorWindow.hasSession
            onClicked: TexturePaintController.invertSelectionMask()
        }
        Button {
            text: "All"
            enabled: editorWindow.hasSession
            onClicked: TexturePaintController.selectAllMask()
        }
        Button {
            text: "None"
            enabled: editorWindow.hasMask
            onClicked: TexturePaintController.clearSelectionMask()
        }
    }
}
