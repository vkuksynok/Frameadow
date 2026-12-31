import QtQuick
import QtQuick.Controls
import Frameadow

FocusScope {
    id: page

    property alias scope: photos.scope
    property alias query: photos.query
    property string title
    property var albumId: 0
    property bool selecting: false
    readonly property bool inFolder: scope.startsWith("folder:")
    readonly property bool selectionActive: selecting || photos.selectedCount > 0
    readonly property var folders: {
        App.library.revision // re-evaluated when the index changes
        return inFolder && !query ? App.library.folders(scope.substring(7)) : []
    }
    signal opened(var paths, string path)
    signal folderOpened(var folder)
    signal leaveRequested()

    function reveal(path) { grid.reveal(path) }
    function endSelection() {
        selecting = false
        photos.clearSelection()
    }

    onScopeChanged: {
        endSelection()
        grid.toTop()
    }

    PhotoGridModel {
        id: photos
        width: grid.rowWidth
        tileSize: App.settings.tileSize
    }

    Item {
        id: header
        width: parent.width
        height: 60
        z: 1

        Row {
            x: 24
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            visible: !page.selectionActive

            Text {
                id: titleText
                readonly property real room: commands.x - 24 - (App.library.scanning ? 36 : 0) - 12
                text: page.title
                textFormat: Text.PlainText
                width: Math.max(0, Math.min(implicitWidth, room - (countText.visible ? countText.implicitWidth + 12 : 0)))
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 24
                font.weight: Font.Light
                color: Theme.text
            }
            Label12 {
                id: countText
                visible: titleText.room - implicitWidth - 12 >= Math.min(titleText.implicitWidth, 160)
                anchors.baseline: titleText.baseline
                text: photos.count > 0 ? Words.count(photos.count, photos.videoCount) : ""
            }
            BusyIndicator {
                width: 24
                height: 24
                anchors.verticalCenter: parent.verticalCenter
                running: App.library.scanning
            }
        }
        Row {
            id: commands
            anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
            visible: !page.selectionActive

            BarButton {
                visible: page.albumId > 0
                glyph: "\uE8AC"
                text: qsTr("Rename album")
                onClicked: {
                    renameDialog.initialName = page.title
                    renameDialog.open()
                }
            }
            BarButton {
                visible: page.albumId > 0
                glyph: "\uE74D"
                text: qsTr("Delete album")
                onClicked: deleteAlbumDialog.open()
            }
            Repeater {
                model: [
                    { glyph: "\uE80A", name: qsTr("Small") },
                    { glyph: "\uE8A9", name: qsTr("Medium") },
                    { glyph: "\uE74C", name: qsTr("Large") }
                ]
                delegate: BarButton {
                    required property var modelData
                    required property int index
                    glyph: modelData.glyph
                    text: modelData.name
                    active: App.settings.tileSize === index
                    onClicked: App.settings.tileSize = index
                }
            }
            BarButton {
                glyph: "\uE762"
                text: qsTr("Select")
                labelled: page.width >= 640 || page.albumId === 0
                enabled: photos.count > 0
                onClicked: page.selecting = true
            }
        }

        // Replaces the title while photos are being selected.
        Rectangle {
            anchors.fill: parent
            visible: page.selectionActive
            color: Theme.pane

            BodyText {
                x: page.width < 640 ? 12 : 24
                width: Math.min(implicitWidth, selectionCommands.x - x - 4)
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                font.weight: Font.DemiBold
                text: photos.selectedCount > 0 ? qsTr("%n selected", "", photos.selectedCount) : qsTr("Select items")
            }
            Row {
                id: selectionCommands
                anchors { right: parent.right; rightMargin: page.width < 640 ? 4 : 24; verticalCenter: parent.verticalCenter }
                readonly property bool some: photos.selectedCount > 0
                readonly property bool wide: page.width > 900

                BarButton {
                    glyph: "\uE8B3"
                    text: qsTr("Select all")
                    shortcutText: "Ctrl+A"
                    onClicked: photos.selectAll()
                }
                BarButton {
                    id: addButton
                    glyph: "\uE710"
                    text: qsTr("Add to")
                    labelled: parent.wide
                    enabled: parent.some
                    onClicked: albumMenu.showBelow(addButton, photos.selectedPaths())
                }
                BarButton {
                    visible: page.albumId > 0
                    glyph: "\uE738"
                    text: qsTr("Remove from album")
                    enabled: parent.some
                    onClicked: {
                        App.library.removeFromAlbum(page.albumId, photos.selectedPaths())
                        page.endSelection()
                    }
                }
                BarButton {
                    glyph: "\uE72D"
                    text: qsTr("Share")
                    enabled: parent.some
                    onClicked: App.share(photos.selectedPaths())
                }
                BarButton {
                    glyph: "\uE8C8"
                    text: qsTr("Copy")
                    enabled: parent.some
                    onClicked: App.copy(photos.selectedPaths())
                }
                BarButton {
                    glyph: "\uEB51"
                    text: qsTr("Add to favorites")
                    enabled: parent.some
                    onClicked: {
                        App.library.setFavorite(photos.selectedPaths(), true)
                        page.endSelection()
                    }
                }
                BarButton {
                    glyph: "\uE74D"
                    text: qsTr("Delete")
                    enabled: parent.some
                    onClicked: page.requestDelete()
                }
                BarButton {
                    glyph: "\uE711"
                    text: qsTr("Cancel")
                    labelled: parent.wide
                    onClicked: page.endSelection()
                }
            }
        }
    }

    PhotoGrid {
        id: grid
        anchors { fill: parent; topMargin: header.height }
        focus: true
        model: photos
        selecting: page.selectionActive
        folders: page.folders
        onOpened: path => page.opened(photos.paths(), path)
        onFolderOpened: folder => page.folderOpened(folder)
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 12
        visible: photos.count === 0 && page.folders.length === 0 && App.library.ready

        Icon {
            width: parent.width
            text: page.query ? "\uE721" : page.scope === "favorites" ? "\uEB51" : "\uEB9F"
            font.pixelSize: 48
            color: Theme.textSecondary
        }
        BodyText {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: page.query ? qsTr("Nothing matches \"%1\".").arg(page.query)
                : page.scope === "favorites" ? qsTr("Photos and videos you mark with a heart appear here.")
                : page.albumId > 0 ? qsTr("This album is empty. Select photos or videos in the collection and choose \"Add to\".")
                : page.inFolder ? qsTr("There are no photos or videos in this folder.")
                : qsTr("Nothing to see here yet. Add a folder with photos and videos to get started.")
        }
        AccentButton {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !page.query && page.scope === "all"
            text: qsTr("Add a folder")
            onClicked: {
                const folder = App.pickFolder()
                if (folder)
                    App.library.addSource(folder)
            }
        }
    }

    function requestDelete() {
        if (App.settings.confirmDelete) {
            deleteDialog.open()
        } else {
            App.deleteFiles(photos.selectedPaths())
            endSelection()
        }
    }
    AlbumMenu {
        id: albumMenu
        onAdded: page.endSelection()
    }
    ContentDialog {
        id: deleteDialog
        title: qsTr("Delete %n file(s)?", "", photos.selectedCount)
        primaryText: qsTr("Delete")
        onAccepted: {
            App.deleteFiles(photos.selectedPaths())
            page.endSelection()
        }
        BodyText {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("The selected files will be moved to the Recycle Bin.")
        }
    }
    ContentDialog {
        id: deleteAlbumDialog
        title: qsTr("Delete this album?")
        primaryText: qsTr("Delete")
        onAccepted: {
            App.library.deleteAlbum(page.albumId)
            page.leaveRequested()
        }
        BodyText {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("The files themselves stay where they are.")
        }
    }
    NameDialog {
        id: renameDialog
        title: qsTr("Rename album")
        primaryText: qsTr("Rename")
        onNamed: name => {
            App.library.renameAlbum(page.albumId, name)
            page.title = name
        }
    }

    Shortcut { sequences: [StandardKey.SelectAll]; enabled: page.visible; onActivated: photos.selectAll() }
    Shortcut {
        sequence: "Delete"
        enabled: page.visible && photos.selectedCount > 0
        onActivated: page.requestDelete()
    }
    Shortcut {
        sequence: "Escape"
        enabled: page.visible && page.selectionActive
        onActivated: page.endSelection()
    }
}
