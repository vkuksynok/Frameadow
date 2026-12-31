import QtQuick
import Frameadow

// The picture may be tilted; the frame always stays upright. After every change the view zooms so
// that the frame fills the available space.
Item {
    id: stage

    readonly property rect frame: App.edit.cropRect // picture pixels, relative to the picture centre
    readonly property size picture: Qt.size(App.edit.pictureSize.width, App.edit.pictureSize.height)
    readonly property real inset: 48

    // Mapping from picture pixels to this item.
    property real zoom: 1
    property real centerX: 0
    property real centerY: 0
    property bool busy: false // a handle is being dragged

    function wantedZoom() {
        if (frame.width <= 0 || frame.height <= 0)
            return 1
        return Math.max(0.001, Math.min((width - 2 * inset) / frame.width, (height - 2 * inset) / frame.height))
    }
    function refit(animated) {
        animation.stop()
        if (animated && visible) {
            animation.start()
            return
        }
        zoom = wantedZoom()
        centerX = frame.x + frame.width / 2
        centerY = frame.y + frame.height / 2
    }

    clip: true
    onFrameChanged: if (!busy) refit(false)
    onWidthChanged: refit(false)
    onHeightChanged: refit(false)

    ParallelAnimation {
        id: animation
        NumberAnimation { target: stage; property: "zoom"; to: stage.wantedZoom(); duration: 250; easing.type: Easing.OutCubic }
        NumberAnimation { target: stage; property: "centerX"; to: stage.frame.x + stage.frame.width / 2; duration: 250; easing.type: Easing.OutCubic }
        NumberAnimation { target: stage; property: "centerY"; to: stage.frame.y + stage.frame.height / 2; duration: 250; easing.type: Easing.OutCubic }
    }

    ImageItem {
        image: App.edit.cropImage
        width: stage.picture.width * stage.zoom
        height: stage.picture.height * stage.zoom
        x: stage.width / 2 - stage.centerX * stage.zoom - width / 2
        y: stage.height / 2 - stage.centerY * stage.zoom - height / 2
        rotation: App.edit.angle
        antialiasing: true
    }

    Item {
        id: window
        visible: stage.frame.width > 0
        x: stage.width / 2 + (stage.frame.x - stage.centerX) * stage.zoom
        y: stage.height / 2 + (stage.frame.y - stage.centerY) * stage.zoom
        width: stage.frame.width * stage.zoom
        height: stage.frame.height * stage.zoom

        // Dim everything outside of the frame.
        Rectangle {
            readonly property real reach: 4000
            x: -reach
            y: -reach
            width: parent.width + 2 * reach
            height: parent.height + 2 * reach
            color: "transparent"
            border.width: reach
            border.color: Theme.dark ? "#a6141414" : "#a6ececec"
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.color: "white"
            border.width: 1
        }
        Repeater {
            model: 2
            Item {
                required property int index
                anchors.fill: parent
                opacity: stage.busy ? 0.7 : 0.35
                Rectangle { x: parent.width * (parent.index + 1) / 3; width: 1; height: parent.height; color: "white" }
                Rectangle { y: parent.height * (parent.index + 1) / 3; height: 1; width: parent.width; color: "white" }
            }
        }

        // Dragging inside the frame moves the picture underneath.
        MouseArea {
            property point start
            anchors.fill: parent
            cursorShape: Qt.SizeAllCursor
            preventStealing: true
            onPressed: mouse => {
                start = mapToItem(stage, mouse.x, mouse.y)
                App.edit.beginGesture()
            }
            onPositionChanged: mouse => {
                const position = mapToItem(stage, mouse.x, mouse.y)
                App.edit.moveCrop((start.x - position.x) / stage.zoom, (start.y - position.y) / stage.zoom)
            }
            onReleased: App.edit.endGesture()
            onCanceled: App.edit.endGesture()
        }

        component Grip: MouseArea {
            property int edges
            property point start
            property bool corner: false
            preventStealing: true
            onPressed: mouse => {
                start = mapToItem(stage, mouse.x, mouse.y)
                animation.stop()
                settle.stop()
                stage.busy = true
                App.edit.beginGesture()
            }
            onPositionChanged: mouse => {
                if (!pressed) // the corners track hovering too
                    return
                const position = mapToItem(stage, mouse.x, mouse.y)
                App.edit.resizeCrop(edges, (position.x - start.x) / stage.zoom, (position.y - start.y) / stage.zoom)
            }
            onReleased: finish()
            onCanceled: finish()
            function finish() {
                App.edit.endGesture()
                settle.restart()
            }
            Rectangle {
                anchors.centerIn: parent
                visible: parent.corner
                width: 20
                height: 20
                radius: 10
                color: parent.pressed || parent.containsMouse ? Theme.accent : "white"
                border.color: "#60000000"
            }
        }
        // Edges: 1 left, 2 top, 4 right, 8 bottom.
        Grip { edges: 1; x: -10; width: 20; height: parent.height; cursorShape: Qt.SizeHorCursor }
        Grip { edges: 4; x: parent.width - 10; width: 20; height: parent.height; cursorShape: Qt.SizeHorCursor }
        Grip { edges: 2; y: -10; height: 20; width: parent.width; cursorShape: Qt.SizeVerCursor }
        Grip { edges: 8; y: parent.height - 10; height: 20; width: parent.width; cursorShape: Qt.SizeVerCursor }
        component Corner: Grip { corner: true; hoverEnabled: true; width: 32; height: 32 }
        Corner { edges: 3; x: -16; y: -16; cursorShape: Qt.SizeFDiagCursor }
        Corner { edges: 6; x: parent.width - 16; y: -16; cursorShape: Qt.SizeBDiagCursor }
        Corner { edges: 9; x: -16; y: parent.height - 16; cursorShape: Qt.SizeBDiagCursor }
        Corner { edges: 12; x: parent.width - 16; y: parent.height - 16; cursorShape: Qt.SizeFDiagCursor }
    }
    Timer {
        id: settle
        interval: 350
        onTriggered: {
            stage.busy = false
            stage.refit(true)
        }
    }
}
