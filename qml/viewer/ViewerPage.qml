import QtQuick
import QtQuick.Controls
import Frameadow

FocusScope {
    id: page

    property bool covered: false // by the slideshow
    property bool barsVisible: true
    readonly property MediaSlot view: useFirst ? first : second
    readonly property VideoView video: view.video // null for photos
    property bool useFirst: true
    readonly property bool ready: view.status === PhotoView.Ready
    readonly property bool broken: view.failed
    readonly property bool playing: video?.playing ?? false
    readonly property bool turnable: video ? video.opened && !video.broken && !video.soundOnly : ready && !view.animated
    readonly property bool busy: moreMenu.visible || editMenu.visible || contextMenu.visible || addMenu.visible
                                 || zoomPanel.visible || deleteDialog.visible || resizeDialog.visible
                                 || printDialog.visible || bar.hovered || transport.busy
    onBusyChanged: if (!busy) hideTimer.restart() // the controls stay for a moment

    signal showCollection()
    signal editRequested(int mode)
    signal slideshowRequested()
    signal escapePressed()

    function wake() {
        barsVisible = true
        hideTimer.restart()
    }
    function toggleInfo() { App.settings.infoPaneOpen = !App.settings.infoPaneOpen }
    function requestDelete() {
        if (App.settings.confirmDelete)
            deleteDialog.open()
        else
            App.deleteFiles([App.viewer.path])
    }
    function perform(action) {
        const path = App.viewer.path
        switch (action) {
        case "slideshow":
            video?.pause()
            slideshowRequested()
            break
        case "copy": App.copy([path]); break
        case "openWith":
            video?.pause()
            App.openWith(path)
            break
        case "saveAs": App.saveAs(path); break
        case "resize": resizeDialog.openFor(path, view.imageSize); break
        case "print": printDialog.openFor(path, view.imageSize); break
        case "lockScreen": App.setLockScreen(path); break
        case "wallpaper": App.setWallpaper(path); break
        case "folder": App.showInFolder(path); break
        case "info": toggleInfo(); break
        case "delete": requestDelete(); break
        case "share": App.share([path]); break
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.canvas
    }

    Item {
        id: stage
        // In a narrow window the info pane covers the photo instead of squeezing it.
        readonly property bool overlaid: page.width < 760
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; right: overlaid ? parent.right : infoPane.left }
        clip: true

        component Slot: MediaSlot {
            width: stage.width
            height: stage.height
            visible: false
            enlargeSmall: App.settings.enlargeSmall
            wheelZooms: App.settings.wheelZooms && !isVideo
            onNavigateRequested: step => App.viewer.step(step)
            onActivity: page.wake()
            onClicked: {
                infoPane.endTyping()
                if (!isVideo)
                    page.barsVisible ? page.barsVisible = false : page.wake()
            }
            onContextMenuRequested: position => contextMenu.popup(this, position.x, position.y)
            onFinished: page.wake()

            Connections {
                target: video
                property bool toggled: false
                function onTapped(touch) {
                    infoPane.endTyping()
                    toggled = !touch || page.barsVisible
                    toggled ? page.togglePlaying() : page.wake() // there is no pointer that could be moved
                }
                function onDoubleTapped() {
                    if (toggled)
                        page.togglePlaying() // take back what the first click has done
                    App.chrome.toggleFullScreen()
                }
            }
        }
        Slot { id: first }
        Slot { id: second }

        PinchHandler {
            id: pinch
            target: null
            onScaleChanged: delta => page.view.zoomAt(delta, centroid.position, false)
            onTranslationChanged: delta => page.view.panBy(delta.x, delta.y)
        }

        BusyIndicator {
            readonly property bool loading: page.view.status === PhotoView.Loading || (page.video !== null && !page.view.settled)
            anchors.centerIn: parent
            running: loading && loadingDelay.elapsed
            visible: running
            Timer {
                id: loadingDelay
                property bool elapsed: false
                interval: 400
                running: parent.loading
                onRunningChanged: if (running) elapsed = false
                onTriggered: elapsed = true
            }
        }
        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 420)
            spacing: 12
            visible: page.broken

            Icon {
                width: parent.width
                text: "\uE783"
                font.pixelSize: 40
                color: Theme.textSecondary
            }
            BodyText {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("It looks like this file is damaged or its format isn't supported.")
            }
            Link {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Open with another program")
                onClicked: page.perform("openWith")
            }
        }
    }
    function togglePlaying() {
        video?.toggle()
        wake()
    }
    onPlayingChanged: App.keepDisplayOn(playing)

    // --- Moving between photos ---------------------------------------------------------------

    ParallelAnimation {
        id: slide
        property PhotoView leaving
        property PhotoView entering
        property int direction: 1

        NumberAnimation {
            target: slide.entering
            property: "x"
            from: slide.direction * stage.width
            to: 0
            duration: 280
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: slide.leaving
            property: "x"
            from: 0
            to: -slide.direction * stage.width
            duration: 280
            easing.type: Easing.OutCubic
        }
        onStopped: page.settle()
    }
    function settle() {
        const other = useFirst ? second : first
        other.visible = false
        other.clear()
        other.x = 0
        view.x = 0
    }
    function present(direction) {
        slide.stop()
        const leaving = view
        leaving.video?.pause()
        useFirst = !useFirst
        view.show(App.viewer.path, App.viewer.video)
        view.visible = true
        if (covered)
            view.video?.pause()
        if (direction === 0 || !page.visible) {
            settle()
            return
        }
        slide.direction = direction
        slide.leaving = leaving
        slide.entering = view
        slide.start()
    }

    Connections {
        target: App.viewer
        function onMoved(direction) { page.present(direction) }
        function onRenamed() { page.video ? page.view.path = App.viewer.path : page.present(0) }
        function onRotated(quarterTurns) { page.video ? page.video.turn(quarterTurns) : page.view.showRotated(quarterTurns) }
        function onContentReplaced() { page.view.reload() }
        function onFileTaken() { page.video?.release() }
        function onFileReturned() { page.video?.reopen() }
    }
    Component.onCompleted: {
        view.show(App.viewer.path, App.viewer.video)
        view.visible = true
        hideTimer.restart()
    }
    Binding {
        target: App.viewer
        property: "detailsWanted"
        value: App.settings.infoPaneOpen
    }

    Timer {
        id: hideTimer
        interval: 3000
        onTriggered: {
            if (page.busy || page.broken || !page.visible || (page.video && !page.playing))
                restart()
            else
                page.barsVisible = false
        }
    }
    Connections {
        target: App.chrome
        function onTitleBarActivity() { page.wake() }
    }
    HoverHandler {
        // Hide the pointer together with the controls in full screen.
        enabled: page.Window.visibility === Window.FullScreen
        cursorShape: page.barsVisible ? Qt.ArrowCursor : Qt.BlankCursor
    }

    // --- Controls on top of the photo ----------------------------------------------------------

    component FlipButton: AbstractButton {
        id: flip
        property string glyph
        width: 48
        height: 96
        y: Math.round((stage.height - height) / 2)
        focusPolicy: Qt.NoFocus
        opacity: page.barsVisible && enabled ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        contentItem: Icon {
            text: flip.glyph
            font.pixelSize: 20
        }
        background: Rectangle {
            color: Theme.dark ? "#1f1f1f" : "#f7f7f7"
            opacity: flip.down ? 0.95 : flip.hovered ? 0.8 : 0.5
        }
        HoverHandler { onPointChanged: page.wake() }
    }
    FlipButton {
        x: 0
        glyph: "\uE76B"
        text: qsTr("Previous")
        Accessible.name: text
        enabled: App.viewer.hasPrevious
        onClicked: App.viewer.step(-1)
    }
    FlipButton {
        x: stage.width - width
        glyph: "\uE76C"
        text: qsTr("Next")
        Accessible.name: text
        enabled: App.viewer.hasNext
        onClicked: App.viewer.step(1)
    }

    Item {
        id: topBar
        width: stage.width
        height: (fullScreen ? 0 : Theme.titleBarHeight) + Theme.barHeight
        opacity: page.barsVisible ? 1 : 0
        visible: opacity > 0
        readonly property bool fullScreen: page.Window.visibility === Window.FullScreen
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }

        Acrylic {
            anchors.fill: parent
            behind: page.video ? null : stage // blurring every frame of a video would cost too much
        }
        MouseArea { // clicks between the buttons must not reach the photo
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }

        Item {
            id: bar
            readonly property alias hovered: barHover.hovered
            // How many labels there is room for depends on the language as well.
            readonly property real leastWidth: middleGroup.width + 310 + allButton.labelSpace + editButton.labelSpace
            readonly property bool wide: width >= Math.max(1080, leastWidth + addButton.labelSpace + shareButton.labelSpace)
            readonly property bool narrow: width < Math.max(760, leastWidth)
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: Theme.barHeight

            HoverHandler { id: barHover }

            Row {
                id: leftGroup
                anchors.left: parent.left
                BarButton {
                    id: allButton
                    glyph: "\uE8B9"
                    text: qsTr("See all photos")
                    labelled: !bar.narrow
                    onClicked: page.showCollection()
                }
                BarButton {
                    id: addButton
                    glyph: "\uE710"
                    text: qsTr("Add to")
                    labelled: bar.wide
                    active: addMenu.visible
                    onClicked: addMenu.showBelow(addButton, [App.viewer.path])
                }
            }
            Row {
                id: middleGroup
                x: Math.max(leftGroup.width, Math.min((parent.width - width) / 2, rightGroup.x - width))

                BarButton {
                    id: zoomButton
                    glyph: "\uE71E"
                    text: qsTr("Zoom")
                    visible: !page.video
                    enabled: page.ready
                    active: zoomPanel.visible
                    onClicked: zoomPanel.open()
                }
                BarButton {
                    glyph: "\uE74D"
                    text: qsTr("Delete")
                    shortcutText: "Del"
                    onClicked: page.requestDelete()
                }
                BarButton {
                    glyph: App.viewer.favorite ? "\uEB52" : "\uEB51"
                    glyphColor: App.viewer.favorite ? "#e74856" : Theme.text
                    text: App.viewer.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                    onClicked: App.viewer.toggleFavorite()
                }
                BarButton {
                    glyph: "\uE7AD"
                    text: qsTr("Rotate")
                    shortcutText: "Ctrl+R"
                    enabled: page.turnable
                    onClicked: App.viewer.rotate()
                }
                BarButton {
                    glyph: "\uE7A8"
                    text: qsTr("Crop")
                    visible: !page.video
                    enabled: page.ready && !page.view.animated
                    onClicked: page.editRequested(EditController.Crop)
                }
            }
            Row {
                id: rightGroup
                anchors.right: parent.right
                BarButton {
                    id: editButton
                    glyph: "\uE70F"
                    text: qsTr("Edit & Create")
                    labelled: !bar.narrow
                    visible: !page.video
                    dropDown: true
                    enabled: page.ready && !page.view.animated
                    active: editMenu.visible
                    onClicked: editMenu.popup(editButton, 0, editButton.height)
                }
                BarButton {
                    id: shareButton
                    glyph: "\uE72D"
                    text: qsTr("Share")
                    labelled: bar.wide
                    visible: !bar.narrow
                    onClicked: page.perform("share")
                }
                BarButton {
                    glyph: "\uE749"
                    text: qsTr("Print")
                    shortcutText: "Ctrl+P"
                    visible: !bar.narrow && !page.video
                    enabled: page.ready
                    onClicked: page.perform("print")
                }
                BarButton {
                    id: moreButton
                    glyph: "\uE712"
                    text: qsTr("See more")
                    active: moreMenu.visible
                    onClicked: moreMenu.popup(moreButton, moreButton.width - moreMenu.implicitWidth, moreButton.height)
                }
            }
        }
    }

    TransportBar {
        id: transport
        anchors { left: stage.left; right: stage.right; bottom: stage.bottom }
        video: page.video
        fullScreen: topBar.fullScreen
        opacity: page.barsVisible && page.video && !page.broken ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        onFullScreenToggled: App.chrome.toggleFullScreen()
    }
    BarButton {
        anchors { right: stage.right; bottom: stage.bottom; margins: 8 }
        implicitWidth: 40
        implicitHeight: 40
        readonly property bool full: page.Window.visibility === Window.FullScreen
        glyph: full ? "\uE73F" : "\uE740"
        text: full ? qsTr("Exit full screen") : qsTr("Full screen")
        opacity: page.barsVisible && !transport.visible ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        onClicked: App.chrome.toggleFullScreen()

        Rectangle {
            z: -2
            anchors.fill: parent
            color: Theme.dark ? "#1f1f1f" : "#f7f7f7"
            opacity: 0.6
        }
    }

    InfoPane {
        id: infoPane
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        open: App.settings.infoPaneOpen
        topMargin: topBar.fullScreen ? 0 : Theme.titleBarHeight
        onCloseRequested: App.settings.infoPaneOpen = false
    }

    // --- Flyouts and dialogs -----------------------------------------------------------------

    ZoomPanel {
        id: zoomPanel
        parent: zoomButton
        x: (zoomButton.width - width) / 2
        y: zoomButton.height
        view: page.view
    }
    FlyoutMenu {
        id: editMenu
        FlyoutItem {
            glyph: "\uE70F"
            text: qsTr("Edit")
            shortcutText: "Ctrl+E"
            onTriggered: page.editRequested(EditController.Filters)
        }
        FlyoutItem {
            glyph: "\uE7A8"
            text: qsTr("Crop & rotate")
            onTriggered: page.editRequested(EditController.Crop)
        }
        FlyoutItem {
            glyph: "\uEDC6"
            text: qsTr("Draw")
            shortcutText: "Ctrl+D"
            onTriggered: page.editRequested(EditController.Draw)
        }
    }
    PhotoMenu {
        id: moreMenu
        isVideo: page.video !== null
        photoReady: page.ready
        onChosen: action => page.perform(action)
    }
    PhotoMenu {
        id: contextMenu
        isVideo: page.video !== null
        photoReady: page.ready
        full: true
        onChosen: action => page.perform(action)
    }
    AlbumMenu { id: addMenu }
    ContentDialog {
        id: deleteDialog
        title: qsTr("Delete this file?")
        primaryText: qsTr("Delete")
        onAboutToShow: dontAsk.checked = false
        onAccepted: {
            if (dontAsk.checked)
                App.settings.confirmDelete = false
            App.deleteFiles([App.viewer.path])
        }

        BodyText {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("\"%1\" will be moved to the Recycle Bin.").arg(App.viewer.fileName)
        }
        CheckBox {
            id: dontAsk
            text: qsTr("Don't ask me again")
        }
    }
    ResizeDialog { id: resizeDialog }
    PrintDialog { id: printDialog }

    // --- Keyboard ----------------------------------------------------------------------------

    // The same keys as in VLC.
    function videoKey(event) {
        const jump = event.modifiers & Qt.ControlModifier ? 60000 : event.modifiers & Qt.AltModifier ? 10000
                   : event.modifiers & Qt.ShiftModifier ? 3000 : 0
        switch (event.key) {
        case Qt.Key_Right: if (jump) video.skip(jump); return jump > 0
        case Qt.Key_Left: if (jump) video.skip(-jump); return jump > 0
        case Qt.Key_Up:
        case Qt.Key_Down:
            App.settings.volume = Math.max(0, Math.min(1, App.settings.volume + (event.key === Qt.Key_Up ? 0.05 : -0.05)))
            App.settings.muted = false
            return true
        }
        const actions = {
            [Qt.Key_Space]: () => togglePlaying(),
            [Qt.Key_MediaTogglePlayPause]: () => togglePlaying(),
            [Qt.Key_M]: () => App.settings.muted = !App.settings.muted,
            [Qt.Key_L]: () => App.settings.repeatVideo = !App.settings.repeatVideo,
            [Qt.Key_F]: () => App.chrome.toggleFullScreen(),
            [Qt.Key_BracketLeft]: () => transport.changeSpeed(-1),
            [Qt.Key_BracketRight]: () => transport.changeSpeed(1)
        }
        // Letters of other alphabets are recognised by the place of their key.
        const places = { 0x1a: Qt.Key_BracketLeft, 0x1b: Qt.Key_BracketRight, 0x21: Qt.Key_F, 0x26: Qt.Key_L, 0x32: Qt.Key_M }
        const foreign = event.key > 0x7f && event.key < 0x1000000
        const key = foreign ? places[event.nativeScanCode] : event.key
        const action = event.modifiers & (Qt.ControlModifier | Qt.AltModifier) ? undefined : actions[key]
        if (action && !event.isAutoRepeat)
            action()
        return action !== undefined
    }
    Keys.onPressed: event => {
        const control = event.modifiers & Qt.ControlModifier
        event.accepted = true
        if (video && videoKey(event)) {
            wake()
            return
        }
        switch (event.key) {
        case Qt.Key_Right:
        case Qt.Key_PageDown: App.viewer.step(1); break
        case Qt.Key_Left:
        case Qt.Key_PageUp: App.viewer.step(-1); break
        case Qt.Key_Home: App.viewer.goTo(0); break
        case Qt.Key_End: App.viewer.goTo(App.viewer.count - 1); break
        case Qt.Key_Up: view.fitted ? view.zoomBy(1.25) : view.panBy(0, 60); break
        case Qt.Key_Down: view.fitted ? undefined : view.panBy(0, -60); break
        case Qt.Key_Space: barsVisible ? barsVisible = false : wake(); break
        case Qt.Key_Escape:
            if (!view.fitted)
                view.fit()
            else
                escapePressed()
            break
        default: event.accepted = false
        }
        if (event.accepted || !control)
            return
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Plus:
        case Qt.Key_Equal: view.zoomBy(1.25); break
        case Qt.Key_Minus: view.zoomBy(0.8); break
        case Qt.Key_0: view.fit(); break
        case Qt.Key_1: view.zoomTo(1); break
        default: event.accepted = false
        }
    }
    component Hotkey: Shortcut {
        property string command
        enabled: page.visible && App.viewer.path.length > 0
        onActivated: page.perform(command)
    }
    Hotkey { sequence: "Delete"; command: "delete" }
    Hotkey { sequences: [StandardKey.Copy]; command: "copy" }
    Hotkey { sequence: "Ctrl+S"; command: "saveAs" }
    Hotkey { sequence: "Ctrl+P"; command: "print"; enabled: page.visible && page.ready }
    Hotkey { sequence: "Ctrl+L"; command: "lockScreen"; enabled: page.visible && !page.video && App.viewer.path.length > 0 }
    Hotkey { sequence: "F5"; command: "slideshow" }
    Hotkey { sequences: ["Alt+Return", "Alt+Enter"]; command: "info" }
    Shortcut {
        sequence: "Ctrl+R"
        enabled: page.visible && page.turnable
        onActivated: App.viewer.rotate()
    }
    Shortcut {
        sequence: "Ctrl+E"
        enabled: page.visible && page.ready && !page.view.animated
        onActivated: page.editRequested(EditController.Filters)
    }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: page.visible && page.ready && !page.view.animated
        onActivated: page.editRequested(EditController.Draw)
    }
}
