import QtQuick
import Frameadow

TilesPage {
    id: page

    signal albumOpened(var id, string name)

    title: qsTr("Albums")

    PhotoGridModel {
        id: favorites
        scope: "favorites"
    }

    CoverTile {
        title: qsTr("New album")
        glyph: "\uE710"
        plain: true
        onClicked: dialog.open()
    }
    CoverTile {
        title: qsTr("Favorites")
        subtitle: Words.count(favorites.count, favorites.videoCount)
        glyph: "\uEB51"
        covers: {
            favorites.revision
            return favorites.count > 0 ? [App.thumbnail(favorites.paths()[0])] : []
        }
        onClicked: page.albumOpened(0, qsTr("Favorites"))
    }
    Repeater {
        model: App.library.albums
        delegate: CoverTile {
            required property var modelData
            title: modelData.name
            subtitle: Words.count(modelData.count, modelData.videos)
            covers: modelData.covers
            glyph: "\uE8B9"
            onClicked: page.albumOpened(modelData.id, modelData.name)
        }
    }
    NameDialog {
        id: dialog
        title: qsTr("New album")
        primaryText: qsTr("Create album")
        onNamed: name => page.albumOpened(App.library.createAlbum(name, []), name)
    }
}
