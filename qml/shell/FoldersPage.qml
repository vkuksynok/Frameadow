import QtQuick
import Frameadow

TilesPage {
    id: page

    signal folderOpened(var folder)

    title: qsTr("Folders")

    CoverTile {
        title: qsTr("Add a folder")
        glyph: "\uE8F4"
        plain: true
        onClicked: {
            const folder = App.pickFolder()
            if (folder)
                App.library.addSource(folder)
        }
    }
    Repeater {
        model: {
            App.library.revision
            App.library.sources
            return App.library.folders("")
        }
        delegate: CoverTile {
            required property var modelData
            title: modelData.name
            subtitle: modelData.location
            covers: modelData.covers
            glyph: "\uE8B7"
            onClicked: page.folderOpened(modelData)
        }
    }
}
