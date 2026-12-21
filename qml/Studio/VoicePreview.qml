import QtQuick
import QtMultimedia

Item {
    id: preview
    readonly property bool playing: audio.playbackState === MediaPlayer.PlayingState
    signal failed(url source)
    function play(file) {
        audio.stop()
        audio.source = file
        audio.play()
    }
    function stop() { audio.stop() }
    MediaPlayer {
        id: audio
        objectName: "studioVoiceAudio"
        audioOutput: AudioOutput {}
        onErrorOccurred: preview.failed(source)
    }
}
