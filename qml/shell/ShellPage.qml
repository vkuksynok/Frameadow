import QtQuick
import QtQuick.Controls
import Frameadow

// The collection: tabs along the top, one page below.
FocusScope {
    id: shell

    property string section: "collection" // collection, albums, folders, settings
    property var trail: []                // opened album or nested folders: [{scope, title, albumId}]
    readonly property bool canGoBack: trail.length > 0 || section === "settings"
    readonly property string scope: trail.length > 0 ? trail[trail.length - 1].scope : ""
    signal photoOpened()

    function go(target) {
        trail = []
        section = target
        gridLoader.forceActiveFocus()
    }
    function enter(entry) { trail = trail.concat([entry]) }
    function back() {
        if (trail.length > 0)
            trail = trail.slice(0, -1)
        else if (section === "settings")
            section = "collection"
    }
    function open(paths, path) {
        App.viewer.openList(paths, path)
        photoOpened()
    }
    // Called when the viewer closes: bring its last photo into view.
    function returnTo(path) {
        if (gridLoader.item && path)
            gridLoader.item.reveal(path)
    }

    Component.onCompleted: App.library.open()

    Rectangle {
        anchors.fill: parent
        color: Theme.page
    }
    Rectangle {
        width: parent.width
        height: nav.y + nav.height
        color: Theme.pane
    }

    Item {
        id: nav
        y: Window.visibility === Window.FullScreen ? 0 : Theme.titleBarHeight
        width: parent.width
        height: Theme.barHeight

        Row {
            id: tabs
            x: 12

            component Tab: AbstractButton {
                id: tab
                property string target
                readonly property bool current: shell.section === target
                implicitWidth: tabText.implicitWidth + 24
                implicitHeight: Theme.barHeight
                Accessible.name: text
                onClicked: {
                    shell.go(target)
                    search.clear()
                }
                contentItem: Text {
                    id: tabText
                    text: tab.text
                    font.family: Theme.font
                    font.pixelSize: 15
                    font.weight: tab.current ? Font.DemiBold : Font.Normal
                    color: tab.current || tab.hovered ? Theme.text : Theme.textSecondary
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Item {
                    Rectangle {
                        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; leftMargin: 12; rightMargin: 12; bottomMargin: 6 }
                        height: 2
                        color: Theme.accent
                        visible: tab.current
                    }
                    FocusFrame { visible: tab.visualFocus }
                }
            }
            Tab { target: "collection"; text: qsTr("Collection") }
            Tab { target: "albums"; text: qsTr("Albums") }
            Tab { target: "folders"; text: qsTr("Folders") }
        }

        Row {
            anchors.right: parent.right
            spacing: 4

            SearchBox {
                id: search
                width: Math.min(300, nav.width - tabs.width - 140)
                anchors.verticalCenter: parent.verticalCenter
                visible: shell.section !== "settings"
                onTextChanged: if (text && shell.section !== "collection" && shell.trail.length === 0)
                    shell.section = "collection"
            }
            BarButton {
                glyph: "\uE8F4"
                text: qsTr("Add a folder")
                onClicked: {
                    const folder = App.pickFolder()
                    if (folder)
                        App.library.addSource(folder)
                }
            }
            BarButton {
                id: more
                glyph: "\uE712"
                text: qsTr("See more")
                active: moreMenu.visible
                onClicked: moreMenu.popup(more, more.width - moreMenu.implicitWidth, more.height)
            }
        }
    }
    FlyoutMenu {
        id: moreMenu
        FlyoutItem {
            glyph: "\uE838"
            text: qsTr("Open file…")
            shortcutText: "Ctrl+O"
            onTriggered: App.openFileDialog()
        }
        FlyoutItem {
            glyph: "\uE72C"
            text: qsTr("Refresh")
            shortcutText: "F5"
            onTriggered: App.library.rescan()
        }
        FlyoutSeparator {}
        FlyoutItem {
            glyph: "\uE713"
            text: qsTr("Settings")
            onTriggered: shell.go("settings")
        }
    }

    Item {
        id: content
        anchors { fill: parent; topMargin: nav.y + nav.height }

        Loader {
            id: gridLoader
            anchors.fill: parent
            focus: true
            active: shell.section === "collection" || shell.scope !== ""
            sourceComponent: GridPage {
                focus: true
                readonly property var entry: shell.trail[shell.trail.length - 1] ?? null
                scope: entry?.scope ?? "all"
                title: entry?.title ?? qsTr("Collection")
                albumId: entry?.albumId ?? 0
                query: search.text
                onOpened: (paths, path) => shell.open(paths, path)
                onFolderOpened: folder => shell.enter({ scope: "folder:" + folder.path, title: folder.name })
                onLeaveRequested: shell.back()
            }
        }
        Loader {
            anchors.fill: parent
            active: shell.section === "albums" && shell.scope === ""
            sourceComponent: AlbumsPage {
                onAlbumOpened: (id, name) => shell.enter(id
                    ? { scope: "album:" + id, title: name, albumId: id }
                    : { scope: "favorites", title: name })
            }
        }
        Loader {
            anchors.fill: parent
            active: shell.section === "folders" && shell.scope === ""
            sourceComponent: FoldersPage {
                onFolderOpened: folder => shell.enter({ scope: "folder:" + folder.path, title: folder.name })
            }
        }
        Loader {
            anchors.fill: parent
            active: shell.section === "settings"
            sourceComponent: SettingsPage {}
        }
    }

    Keys.onEscapePressed: event => canGoBack ? back() : event.accepted = false
    Shortcut { sequence: "F5"; enabled: shell.visible; onActivated: App.library.rescan() }
    Shortcut { sequences: [StandardKey.Find]; enabled: shell.visible; onActivated: search.forceActiveFocus() }
}
