import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtMultimedia
import QtMesh.Studio 1.0

Item {
    id: player
    property url media
    readonly property bool playing: video.playbackState === MediaPlayer.PlayingState
    readonly property bool failed: video.error !== MediaPlayer.NoError
    function clock(ms) {
        const seconds = Math.floor(ms / 1000)
        return Math.floor(seconds / 60) + ":" + ("0" + seconds % 60).slice(-2)
    }
    function play() {
        if (video.mediaStatus === MediaPlayer.EndOfMedia) video.position = 0
        video.play()
    }
    function toggle() {
        if (playing) video.pause()
        else play()
    }
    onVisibleChanged: if (!visible) video.pause()

    MediaPlayer {
        id: video
        objectName: "studioMedia"
        source: player.media
        audioOutput: AudioOutput {}
        videoOutput: surface.sink
        onSourceChanged: surface.clear()
    }
    PreviewSurface {
        id: surface
        objectName: "studioSurface"
        anchors.fill: parent
        anchors.bottomMargin: controls.height
        TapHandler { onTapped: player.toggle() }
    }
    EditorButton {
        anchors.centerIn: surface
        objectName: "studioPlay"
        visible: !player.playing && !player.failed && surface.height > 45
        text: qsTr("▶  Play")
        accent: true
        onClicked: player.play()
    }
    Label {
        anchors.centerIn: surface
        visible: player.failed
        width: parent.width - 20
        horizontalAlignment: Text.AlignHCenter
        text: video.errorString || qsTr("Preview unavailable")
        textFormat: Text.PlainText
        color: "white"
        wrapMode: Text.Wrap
        background: Rectangle { color: "#d0202228" }
    }
    Rectangle {
        id: controls
        anchors.bottom: parent.bottom
        width: parent.width
        height: 32
        color: "#191d24"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 5
            anchors.rightMargin: 8
            spacing: 5
            EditorButton {
                objectName: "studioToggle"
                text: player.playing ? "Ⅱ" : "▶"
                hint: player.playing ? qsTr("Pause") : qsTr("Play")
                enabled: !player.failed
                accent: true
                onClicked: player.toggle()
            }
            Slider {
                Layout.fillWidth: true
                Layout.minimumWidth: 25
                from: 0
                to: Math.max(1, video.duration)
                value: video.position
                enabled: video.seekable
                onMoved: video.position = Math.round(value)
                Accessible.name: qsTr("Seek")
            }
            Label {
                text: player.clock(video.position) + " / " + player.clock(video.duration)
                color: "white"
                font.pixelSize: 11
            }
        }
    }
}
