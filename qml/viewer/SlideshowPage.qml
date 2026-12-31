import QtQuick
import QtQuick.Window
import Frameadow

FocusScope {
    id: page

    property bool useFirst: true
    property bool paused: false
    property int index: Math.max(0, App.viewer.index)
    property bool wasFullScreen: false
    readonly property MediaSlot view: useFirst ? first : second
    signal closed(int at)

    function finish() {
        App.keepDisplayOn(false) // before a video starts, which needs it again
        if (!wasFullScreen)
            App.chrome.setFullScreen(false)
        closed(index)
    }
    function show(next) {
        const count = App.viewer.count
        if (!count)
            return
        index = (next + count) % count
        view.video?.pause()
        useFirst = !useFirst
        view.show(App.viewer.pathAt(index), App.viewer.isVideoAt(index))
        if (paused)
            view.video?.pause()
        proceed()
    }
    // A photo stays for a while, a video until its end.
    function proceed() {
        if (view.settled && (!view.video || view.failed))
            timer.restart()
        else
            timer.stop()
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }
    component Slide: MediaSlot {
        property bool front: false
        anchors.fill: parent
        repeat: false
        enabled: false
        // The old slide stays until the next one has been loaded.
        opacity: front ? (settled ? 1 : 0) : (page.view.settled ? 0 : 1)
        Behavior on opacity { NumberAnimation { duration: 900; easing.type: Easing.InOutQuad } }
        onSettledChanged: if (front) page.proceed()
        onFailedChanged: if (front) page.proceed()
        onFinished: if (front) App.viewer.count > 1 ? page.show(page.index + 1) : video.play()
    }
    Slide { id: first; front: page.useFirst }
    Slide { id: second; front: !page.useFirst }

    Timer {
        id: timer
        interval: App.settings.slideshowSeconds * 1000
        onTriggered: if (!page.paused && App.viewer.count > 1) page.show(page.index + 1)
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: controls.opacity > 0 ? Qt.ArrowCursor : Qt.BlankCursor
        property point last: Qt.point(-1, -1)
        onPositionChanged: mouse => {
            const moved = last.x >= 0 && (Math.abs(mouse.x - last.x) > 3 || Math.abs(mouse.y - last.y) > 3)
            last = Qt.point(mouse.x, mouse.y)
            if (moved)
                controls.reveal()
        }
        onClicked: page.finish()
        property int turned: 0
        onWheel: wheel => { // touchpads report fractions of a notch
            turned += wheel.angleDelta.y
            if (Math.abs(turned) < 120)
                return
            page.show(page.index + (turned > 0 ? -1 : 1))
            turned = 0
        }
    }

    Row {
        id: controls
        function reveal() {
            opacity = 1
            hide.restart()
        }
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 32 }
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        Timer {
            id: hide
            interval: 2500
            onTriggered: controls.opacity = 0
        }

        component Control: BarButton {
            glyphColor: "white"
            Rectangle { z: -2; anchors.fill: parent; color: "#b0202020" }
        }
        Control { glyph: "\uE892"; text: qsTr("Previous"); onClicked: page.show(page.index - 1) }
        Control {
            glyph: page.paused ? "\uE768" : "\uE769"
            text: page.paused ? qsTr("Play") : qsTr("Pause")
            onClicked: page.togglePause()
        }
        Control { glyph: "\uE893"; text: qsTr("Next"); onClicked: page.show(page.index + 1) }
        Control { glyph: "\uE711"; text: qsTr("End slideshow"); onClicked: page.finish() }
    }
    function togglePause() {
        paused = !paused
        if (view.video && !view.failed)
            paused ? view.video.pause() : view.video.play()
        else if (!paused)
            timer.restart()
    }

    Keys.onPressed: event => {
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Right:
        case Qt.Key_PageDown: show(index + 1); break
        case Qt.Key_Left:
        case Qt.Key_PageUp: show(index - 1); break
        case Qt.Key_Space: togglePause(); break
        default: finish()
        }
    }
    Component.onCompleted: {
        wasFullScreen = Window.visibility === Window.FullScreen
        App.keepDisplayOn(true)
        App.chrome.setFullScreen(true)
        first.show(App.viewer.path, App.viewer.video)
    }
}
