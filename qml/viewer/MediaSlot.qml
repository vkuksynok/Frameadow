import QtQuick
import Frameadow

// Shows either a photo or a video.
PhotoView {
    id: slot

    property string path
    property bool isVideo: false
    property bool repeat: App.settings.repeatVideo
    readonly property VideoView video: loader.item
    readonly property bool failed: status === PhotoView.Error || (video?.broken ?? false)
    readonly property bool settled: failed || status === PhotoView.Ready || (video?.opened ?? false)
    signal finished() // the video has been played

    function show(newPath, asVideo) {
        clear()
        isVideo = asVideo
        path = newPath
    }
    function clear() {
        path = ""
        isVideo = false
    }

    source: isVideo ? "" : path

    Loader {
        id: loader
        anchors.fill: parent
        active: slot.isVideo
        sourceComponent: VideoView {
            path: slot.path
            repeat: slot.repeat
            onFinished: slot.finished()
        }
    }
}
