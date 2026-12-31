import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Universal
import QtQuick.Window
import Frameadow

ApplicationWindow {
    id: window

    property bool viewing: false      // the viewer covers the collection
    property bool cameFromShell: false // "back" leads to the collection
    readonly property bool editing: editLoader.active
    readonly property bool slideshow: slideshowLoader.active
    readonly property bool fullScreen: visibility === Window.FullScreen
    readonly property bool barsVisible: !viewing || editing || (viewerLoader.item?.barsVisible ?? true)

    function openViewer() {
        if (!viewing) // else another photo was opened from the viewer, and the way back stays the same
            cameFromShell = shellLoader.active
        closeEditor()
        viewing = true
        viewerLoader.active = true
        viewerLoader.item.wake()
        viewerLoader.item.forceActiveFocus()
    }
    function showShell() {
        App.chrome.setFullScreen(false)
        shellLoader.active = true
        viewing = false
        shellLoader.item.returnTo(App.viewer.path)
        App.viewer.close()
        shellLoader.item.forceActiveFocus()
    }
    function back() {
        if (editing)
            editLoader.item.requestClose()
        else if (viewing)
            showShell()
        else
            shellLoader.item.back()
    }
    function openEditor(mode) {
        if (!App.viewer.path)
            return
        App.edit.open(App.viewer.path, mode)
        editLoader.active = true
        editLoader.item.forceActiveFocus()
    }
    function closeEditor() {
        if (!editing)
            return
        editLoader.active = false
        App.edit.close()
        viewerLoader.item?.wake()
        viewerLoader.item?.forceActiveFocus()
    }
    function startSlideshow() {
        if (!App.viewer.count)
            return
        slideshowLoader.active = true
        slideshowLoader.item.forceActiveFocus()
    }

    width: 1180
    height: 760
    minimumWidth: 500
    minimumHeight: 420
    visible: false
    color: viewing || slideshow ? Theme.canvas : Theme.page
    title: viewing && App.viewer.fileName ? "Frameadow - " + App.viewer.fileName : "Frameadow"
    font.family: Theme.font

    Universal.theme: Theme.dark ? Universal.Dark : Universal.Light
    Universal.accent: Theme.accent

    onClosing: close => {
        if (editing && editLoader.item.dirty && !App.edit.saving) {
            close.accepted = false
            editLoader.item.requestClose(true)
            return
        }
        App.saveWindow()
    }

    Item {
        id: root
        anchors.fill: parent
        anchors.topMargin: App.chrome.topInset

        Loader {
            id: shellLoader
            anchors.fill: parent
            active: false
            visible: !window.viewing
            sourceComponent: ShellPage {
                onPhotoOpened: window.openViewer()
            }
        }
        Loader {
            id: viewerLoader
            anchors.fill: parent
            active: false
            visible: window.viewing && !window.editing
            sourceComponent: ViewerPage {
                covered: window.slideshow
                onShowCollection: window.showShell()
                onEditRequested: mode => window.openEditor(mode)
                onSlideshowRequested: window.startSlideshow()
                onEscapePressed: {
                    if (window.fullScreen)
                        App.chrome.setFullScreen(false)
                    else if (window.cameFromShell)
                        window.showShell()
                    else
                        window.close()
                }
            }
        }
        Loader {
            id: editLoader
            anchors.fill: parent
            active: false
            sourceComponent: EditPage {
                onClosed: thenQuit => {
                    window.closeEditor()
                    if (thenQuit)
                        window.close()
                }
            }
        }

        TitleBar {
            id: titleBar
            width: parent.width
            title: window.title
            backVisible: window.editing || (window.viewing ? window.cameFromShell : (shellLoader.item?.canGoBack ?? false))
            opacity: window.barsVisible ? 1 : 0
            visible: !window.fullScreen && !window.slideshow
            onBack: window.back()
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        }
        // Windows draws the other three edges of the frame.
        Rectangle {
            width: parent.width
            height: 1
            visible: window.visibility === Window.Windowed
            color: window.active ? (Theme.dark ? "#505050" : "#707070") : (Theme.dark ? "#3a3a3a" : "#aaaaaa")
        }

        Loader {
            id: slideshowLoader
            anchors.fill: parent
            active: false
            sourceComponent: SlideshowPage {
                onClosed: at => {
                    slideshowLoader.active = false
                    App.viewer.goTo(at)
                    viewerLoader.item?.forceActiveFocus()
                }
            }
        }

        Toast {
            id: toast
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 56 }
        }
        DropArea {
            anchors.fill: parent
            // Not behind an open dialog, and never in place of unsaved edits.
            enabled: !(window.Overlay.overlay?.visible ?? false) && !window.editing && !window.slideshow
            onEntered: drag => drag.accepted = drag.urls.length > 0 && App.isSupported(drag.urls[0])
            onDropped: drop => App.openUrl(drop.urls[0])
        }
    }

    ContentDialog {
        id: permanentDialog
        property var paths: []
        title: qsTr("Delete permanently?")
        primaryText: qsTr("Delete")
        cautious: true
        onAccepted: App.deletePermanently(paths)
        BodyText {
            width: parent.width
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            text: permanentDialog.paths.length === 1
                ? qsTr("\"%1\" can't be moved to the Recycle Bin. It will be deleted for good.").arg(permanentDialog.paths[0].split("/").pop())
                : qsTr("%n file(s) can't be moved to the Recycle Bin. They will be deleted for good.", "", permanentDialog.paths.length)
        }
    }

    Binding {
        target: App.chrome
        property: "titleBarHeight"
        value: window.slideshow ? 0 : Theme.titleBarHeight
    }
    Connections {
        target: App
        function onViewerRequested() { window.openViewer() }
        function onToast(message) { toast.show(message) }
        function onPermanentDeletionNeeded(paths) {
            permanentDialog.paths = paths
            permanentDialog.open()
        }
    }
    Connections {
        target: App.viewer
        function onEmptied() { window.showShell() }
    }
    Connections {
        target: App.edit
        function onSaved(path) {
            window.closeEditor()
            toast.show(qsTr("Saved"))
        }
    }

    Shortcut {
        sequence: "F11"
        enabled: !window.slideshow
        onActivated: App.chrome.toggleFullScreen()
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: !window.editing && !window.slideshow
        onActivated: App.openFileDialog()
    }
    Shortcut {
        sequence: "Back"
        enabled: titleBar.backVisible && !window.slideshow
        onActivated: window.back()
    }
    Shortcut {
        sequence: "Alt+Left"
        enabled: titleBar.backVisible && !window.slideshow && !App.viewer.video // it jumps back in a video
        onActivated: window.back()
    }

    Component.onCompleted: {
        if (App.viewer.path) {
            openViewer()
        } else {
            shellLoader.active = true
            shellLoader.item.forceActiveFocus()
        }
    }
}
