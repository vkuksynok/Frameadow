import QtQuick
import QtQuick.Controls
import Frameadow

// "Add to" flyout: a new album or one of the existing ones.
Item {
    id: root

    property var paths: []
    readonly property bool open: menu.visible || dialog.visible
    signal added()

    function showBelow(item, photos) {
        paths = photos
        menu.popup(item, 0, item.height)
    }

    visible: open

    FlyoutMenu {
        id: menu
        FlyoutItem {
            glyph: "\uE710"
            text: qsTr("New album")
            onTriggered: dialog.open()
        }
        FlyoutSeparator {}
        Instantiator {
            model: App.library.albums
            delegate: FlyoutItem {
                required property var modelData
                glyph: "\uE8B9"
                text: modelData.name
                onTriggered: {
                    App.library.addToAlbum(modelData.id, root.paths)
                    App.toast(qsTr("Added to \"%1\".").arg(modelData.name))
                    root.added()
                }
            }
            onObjectAdded: (index, object) => menu.insertItem(index + 2, object)
            onObjectRemoved: (index, object) => menu.removeItem(object)
        }
    }
    NameDialog {
        id: dialog
        title: qsTr("New album")
        primaryText: qsTr("Create album")
        onNamed: name => {
            App.library.createAlbum(name, root.paths)
            App.toast(qsTr("Album \"%1\" created.").arg(name))
            root.added()
        }
    }
}
