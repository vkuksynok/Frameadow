import QtQuick
import QtQuick.Controls
import QtMultimedia
import Frameadow

// Position, volume and the other controls of a video.
Item {
    id: bar

    required property VideoView video // null for photos
    readonly property MediaPlayer player: video?.player ?? null
    readonly property bool usable: video !== null && video.opened && !video.broken
    readonly property bool busy: hover.hovered || seeker.pressed || speedMenu.visible || trackMenu.visible
    readonly property bool narrow: width < 620
    property bool fullScreen: false
    readonly property var speeds: [0.25, 0.5, 0.75, 1, 1.25, 1.5, 2]
    signal fullScreenToggled()

    function changeSpeed(step) {
        if (usable)
            video.rate = speeds[Math.max(0, Math.min(speeds.length - 1, speeds.indexOf(video.rate) + step))]
    }

    implicitHeight: 92

    Rectangle {
        anchors.fill: parent
        color: Theme.barTint
    }
    MouseArea { // clicks between the buttons must not reach the video
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }
    HoverHandler { id: hover }

    // --- Position ------------------------------------------------------------------------------

    Slider {
        id: seeker

        property bool resume: false // go on playing after the knob has been let go
        readonly property bool skippable: bar.usable && (bar.player?.seekable ?? false)

        anchors { left: elapsed.right; right: total.left; top: parent.top; leftMargin: 12; rightMargin: 12; topMargin: 4 }
        height: 36
        padding: 0
        enabled: skippable && bar.video.duration > 0
        from: 0
        to: Math.max(1, bar.video?.duration ?? 1)
        focusPolicy: Qt.TabFocus
        wheelEnabled: false
        Keys.onLeftPressed: bar.video.skip(-5000)
        Keys.onRightPressed: bar.video.skip(5000)
        Accessible.name: qsTr("Position")
        onPressedChanged: {
            if (pressed) {
                resume = bar.video.playing
                bar.video.pause()
            } else if (resume) {
                bar.video?.play() // a key may have led to the next file meanwhile
            }
        }
        onMoved: bar.video.seek(value)

        Binding on value {
            value: bar.video?.duration > 0 ? bar.video.position : 0
            when: !seeker.pressed
            restoreMode: Binding.RestoreNone
        }
        HoverHandler { id: pointer }
        Tip {
            above: true
            delay: 0
            timeout: -1
            visible: pointer.hovered && seeker.enabled
            readonly property real share: Math.max(0, Math.min(1, (pointer.point.position.x - seeker.handle.width / 2) / (seeker.width - seeker.handle.width)))
            x: Math.max(0, Math.min(seeker.width - width, pointer.point.position.x - width / 2))
            text: App.timeText(seeker.pressed ? seeker.value : share * seeker.to)
        }
    }
    Label12 {
        id: elapsed
        anchors { left: parent.left; leftMargin: 16; verticalCenter: seeker.verticalCenter }
        width: Math.max(implicitWidth, total.implicitWidth)
        text: App.timeText(seeker.pressed ? seeker.value : bar.video?.position ?? 0)
    }
    Label12 {
        id: total
        anchors { right: parent.right; rightMargin: 16; verticalCenter: seeker.verticalCenter }
        text: bar.video?.duration > 0 ? App.timeText(bar.video.duration) : ""
    }

    // --- Buttons -------------------------------------------------------------------------------

    Row {
        anchors { left: parent.left; bottom: parent.bottom; leftMargin: 4; bottomMargin: 2 }
        BarButton {
            glyph: App.settings.muted || App.settings.volume === 0 ? "\uE74F" : "\uE767"
            text: App.settings.muted ? qsTr("Unmute") : qsTr("Mute")
            shortcutText: "M"
            tipAbove: true
            enabled: bar.player?.hasAudio ?? false
            onClicked: App.settings.muted = !App.settings.muted
        }
        Slider {
            width: 110
            height: 48
            visible: !bar.narrow
            enabled: bar.player?.hasAudio ?? false
            opacity: enabled ? 1 : 0.35
            focusPolicy: Qt.TabFocus
            wheelEnabled: true
            stepSize: 0.05
            Accessible.name: qsTr("Volume")
            onMoved: {
                App.settings.volume = value
                App.settings.muted = false
            }
            Binding on value {
                value: App.settings.muted ? 0 : App.settings.volume
                restoreMode: Binding.RestoreNone
            }
        }
    }
    Row {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 2 }
        BarButton {
            glyph: "\uED3C"
            text: qsTr("Back 10 seconds")
            shortcutText: "Alt+←"
            tipAbove: true
            enabled: seeker.skippable
            onClicked: bar.video.skip(-10000)
        }
        BarButton {
            readonly property bool playing: bar.video?.playing ?? false
            glyph: playing ? "\uE769" : "\uE768"
            glyphSize: 20
            text: playing ? qsTr("Pause") : qsTr("Play")
            shortcutText: qsTr("Space")
            tipAbove: true
            enabled: bar.usable
            onClicked: bar.video.toggle()
        }
        BarButton {
            glyph: "\uED3D"
            text: qsTr("Forward 30 seconds")
            tipAbove: true
            enabled: seeker.skippable
            onClicked: bar.video.skip(30000)
        }
    }
    Row {
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: 4; bottomMargin: 2 }
        BarButton {
            id: trackButton
            glyph: "\uED1E"
            text: qsTr("Sound and subtitles")
            tipAbove: true
            visible: (bar.player?.audioTracks.length ?? 0) > 1 || (bar.player?.subtitleTracks.length ?? 0) > 0
            active: trackMenu.visible
            onClicked: trackMenu.popup(trackButton, trackButton.width - trackMenu.implicitWidth, -trackMenu.implicitHeight)
        }
        BarButton {
            id: speedButton
            glyph: "\uEC57"
            text: qsTr("Playback speed")
            tipAbove: true
            enabled: bar.usable
            active: speedMenu.visible
            onClicked: speedMenu.popup(speedButton, speedButton.width - speedMenu.implicitWidth, -speedMenu.implicitHeight)
        }
        BarButton {
            glyph: "\uE8EE"
            glyphColor: App.settings.repeatVideo ? Theme.accent : Theme.text
            text: App.settings.repeatVideo ? qsTr("Repeat: on") : qsTr("Repeat: off")
            shortcutText: "L"
            tipAbove: true
            visible: !bar.narrow
            onClicked: App.settings.repeatVideo = !App.settings.repeatVideo
        }
        BarButton {
            glyph: bar.fullScreen ? "\uE73F" : "\uE740"
            text: bar.fullScreen ? qsTr("Exit full screen") : qsTr("Full screen")
            shortcutText: "F"
            tipAbove: true
            onClicked: bar.fullScreenToggled()
        }
    }

    // --- Menus ---------------------------------------------------------------------------------

    component Choice: FlyoutItem {
        property bool current: false
        glyph: current ? "\uE73E" : ""
    }
    component Track: Choice {
        required property int index
        required property var modelData
        text: {
            const language = modelData.stringValue(MediaMetaData.Language), title = modelData.stringValue(MediaMetaData.Title)
            return [title, language].filter(part => part).join(" – ") || qsTr("Track %1").arg(index + 1)
        }
    }
    component Heading: Label12 {
        leftPadding: 12
        topPadding: 8
        bottomPadding: 6
    }

    FlyoutMenu {
        id: speedMenu
        Instantiator {
            model: bar.speeds
            delegate: Choice {
                required property real modelData
                text: modelData === 1 ? qsTr("Normal speed") : Number(modelData).toLocaleString(Qt.locale(), "g", 3) + "×"
                current: bar.video?.rate === modelData
                onTriggered: bar.video.rate = modelData
            }
            onObjectAdded: (index, object) => speedMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => speedMenu.removeItem(object)
        }
    }
    FlyoutMenu {
        id: trackMenu
        Heading { text: qsTr("Sound") }
        Heading { text: qsTr("Subtitles") }
        Choice {
            text: qsTr("None")
            current: bar.player?.activeSubtitleTrack === -1
            onTriggered: bar.player.activeSubtitleTrack = -1
        }
        Instantiator {
            model: bar.player?.audioTracks ?? []
            delegate: Track {
                current: bar.player?.activeAudioTrack === index
                onTriggered: bar.player.activeAudioTrack = index
            }
            onObjectAdded: (index, object) => trackMenu.insertItem(index + 1, object)
            onObjectRemoved: (index, object) => trackMenu.removeItem(object)
        }
        Instantiator {
            model: bar.player?.subtitleTracks ?? []
            delegate: Track {
                current: bar.player?.activeSubtitleTrack === index
                onTriggered: bar.player.activeSubtitleTrack = index
            }
            onObjectAdded: (index, object) => trackMenu.addItem(object)
            onObjectRemoved: (index, object) => trackMenu.removeItem(object)
        }
    }
}
