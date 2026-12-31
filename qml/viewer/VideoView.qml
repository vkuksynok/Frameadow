import QtQuick
import QtMultimedia
import Frameadow

// Plays a video, starting as soon as `path` is set. The file stays open, and thus locked, until `path` changes.
Item {
    id: view

    property string path
    property real rate: 1
    property bool repeat: false
    readonly property alias player: player
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    readonly property bool opened: player.mediaStatus !== MediaPlayer.NoMedia && player.mediaStatus !== MediaPlayer.LoadingMedia
    readonly property bool broken: player.mediaStatus === MediaPlayer.InvalidMedia || failed
    readonly property bool soundOnly: opened && !broken && !player.hasVideo
    readonly property bool atEnd: player.mediaStatus === MediaPlayer.EndOfMedia
    readonly property real duration: Math.max(0, player.duration, measured) // 0 when unknown
    readonly property real position: {
        const at = wanted >= 0 ? wanted : atEnd ? duration : player.position
        return duration > 0 ? Math.min(at, duration) : at
    }
    signal finished()
    signal tapped(bool touch)
    signal doubleTapped()

    property int turns: 0 // quarter turns clockwise, on the screen only
    property bool failed: false
    property bool shown: false // at least one picture has been decoded
    property real wanted: -1   // where to jump to next
    property int patience: 10000 // how long a video may stand still, in milliseconds
    // What browsers record, for example, doesn't tell how long it is. That is known once it has been played
    // without a jump.
    property real measured: 0
    property real reached: 0
    // How to go on when the file is opened again.
    property real resumeAt: -1
    property bool resumePaused: false

    function play() {
        if (broken) // it might still have a sound track
            return
        settling.stop()
        if (wanted >= 0) {
            player.position = wanted
            wanted = -1
        }
        player.play()
    }
    function pause() { player.pause() }
    function toggle() { playing ? pause() : play() }
    function seek(target) {
        if (!opened || broken || !player.seekable)
            return
        const limited = Math.max(0, duration > 0 ? Math.min(target, duration) : target)
        reached = -1
        if (atEnd) { // a stopped player shows nothing
            player.pause()
            settling.start()
        }
        if (settling.running) {
            wanted = limited
            return
        }
        player.position = limited
        // A paused player never shows the picture if the next jump begins before that.
        if (!playing && player.hasVideo)
            settling.start()
    }
    function skip(milliseconds) { seek(position + milliseconds) }
    function settled() {
        settling.stop()
        if (wanted < 0)
            return
        const next = wanted
        wanted = -1
        seek(next)
    }

    // How much larger or smaller than itself the picture is shown.
    function fitting() {
        const size = output.videoSink.videoSize
        return size.width > 0 ? Math.min(output.width / size.width, output.height / size.height) : 1
    }
    function turn(quarterTurns) {
        turning.stop()
        const before = fitting() * output.scale
        turns += quarterTurns
        output.scale = before / fitting()
        turning.start()
    }

    function fail() {
        failed = true
        player.stop()
    }
    function checkTracks() {
        if (opened && !player.hasVideo && !player.hasAudio)
            fail()
    }
    function open() {
        failed = shown = false
        wanted = -1
        measured = reached = 0
        settling.stop()
        doubt.stop()
        player.source = path ? App.fileUrl(path) : ""
        if (path)
            resumePaused ? player.pause() : player.play() // it does so when it has loaded the file
    }
    // Lets go of the file, so that it can be renamed or deleted. It is continued after reopen().
    function release() {
        const pending = resumeAt >= 0 // it was still being opened again
        const at = pending ? resumeAt : atEnd ? 0 : position
        const paused = pending ? resumePaused : opened && !broken && !playing
        player.source = "" // on its way there the player reports once more that a file has been loaded
        resumeAt = at
        resumePaused = paused
    }
    function reopen() { open() }

    onPathChanged: {
        turning.stop()
        turns = App.viewer.videoTurns(path)
        output.rotation = turns * 90
        output.scale = 1
        open()
    }

    MediaPlayer {
        id: player
        videoOutput: output
        audioOutput: AudioOutput {
            device: devices.defaultAudioOutput // follows when headphones are plugged in
            muted: App.settings.muted
            volume: Math.pow(App.settings.volume, 3) // the ear hears loudness logarithmically
        }
        playbackRate: view.rate
        loops: view.repeat ? MediaPlayer.Infinite : 1
        onPositionChanged: {
            watch.moved = true
            if (view.reached >= 0)
                view.reached = Math.max(view.reached, player.position)
        }
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.LoadedMedia)
                Qt.callLater(view.checkTracks) // the player starts playing after this signal
            if (mediaStatus === MediaPlayer.LoadedMedia && view.resumeAt >= 0) {
                const target = view.resumeAt
                view.resumeAt = -1
                if (view.resumePaused) {
                    view.wanted = target
                    settling.start()
                } else {
                    position = target
                }
                view.resumePaused = false
            } else if (mediaStatus === MediaPlayer.EndOfMedia) {
                view.measured = Math.max(view.measured, view.reached)
                view.reached = 0
                if (hasVideo && !view.shown)
                    view.failed = true
                else if (view.repeat) // it was switched on when the end had been read already
                    play()
                else
                    view.finished()
            }
        }
        onErrorOccurred: (error, text) => {
            console.info("Video:", view.path, text)
            if (!view.shown) // damaged pictures are reported too, and the others may be all right
                doubt.start()
        }
    }
    Timer {
        id: doubt
        interval: 1500
        onTriggered: if (!view.shown && !(view.soundOnly && player.position > 0)) view.fail()
    }
    // Damaged files can bring the decoders to a standstill, about which nobody tells.
    Timer {
        id: watch
        property bool moved: true // the time has gone on since the last look
        property real idle: 0
        interval: 1000
        repeat: true
        running: view.playing
        onRunningChanged: {
            moved = true
            idle = 0
        }
        onTriggered: {
            const blind = player.hasVideo && !view.shown, silent = !moved || !player.hasAudio
            const going = moved && !(blind && player.mediaStatus === MediaPlayer.BufferingMedia)
            moved = false
            idle = going ? 0 : idle + interval
            // Without sound the time only goes on with the next picture. In the recording of a screen, on which
            // nothing happens, that can take a while. But it doesn't come after the end.
            const left = view.duration > 0 ? (view.duration - view.position) / view.rate : Infinity
            if (idle < view.patience + (blind && silent ? 0 : Math.min(left, 60000)))
                return
            console.info("Video:", view.path, "doesn't go on")
            if (blind) {
                view.fail()
            } else {
                player.pause()
                view.finished()
            }
        }
    }
    Timer {
        id: settling
        interval: 1000
        onTriggered: view.settled()
    }
    Connections {
        target: output.videoSink
        enabled: settling.running || !view.shown
        function onVideoFrameChanged() {
            if (output.videoSink.videoSize.width <= 0)
                return // the picture has only been cleared
            view.shown = true
            view.settled()
        }
    }
    MediaDevices { id: devices }
    VideoOutput {
        id: output
        readonly property bool sideways: view.turns % 2 !== 0
        anchors.centerIn: parent
        width: sideways ? parent.height : parent.width
        height: sideways ? parent.width : parent.height
        endOfStreamPolicy: VideoOutput.KeepLastFrame
    }
    ParallelAnimation { // the same movement as that of a photo
        id: turning
        NumberAnimation { target: output; property: "rotation"; to: view.turns * 90; duration: 220; easing.type: Easing.OutCubic }
        NumberAnimation { target: output; property: "scale"; to: 1; duration: 220; easing.type: Easing.OutCubic }
    }
    Icon {
        anchors.centerIn: parent
        visible: view.soundOnly
        text: "\uE8D6"
        font.pixelSize: 64
        color: Theme.textSecondary
    }

    TapHandler {
        onSingleTapped: point => view.tapped(point.device.type === PointerDevice.TouchScreen)
        onDoubleTapped: view.doubleTapped()
    }
}
