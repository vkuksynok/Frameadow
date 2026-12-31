import QtQuick
import QtQuick.Controls
import Frameadow

FlyoutMenu {
    id: photoMenu

    property bool photoReady: true
    property bool isVideo: false
    property bool full: false // adds the commands that the toolbar shows as buttons
    signal chosen(string action)

    component Entry: FlyoutItem {
        property string command
        onTriggered: photoMenu.chosen(command)
    }
    component PhotoEntry: Entry {
        visible: !photoMenu.isVideo
        height: visible ? implicitHeight : 0
    }

    Entry { glyph: "\uE786"; text: qsTr("Slideshow"); shortcutText: "F5"; command: "slideshow" }
    Entry { glyph: "\uE8C8"; text: qsTr("Copy"); shortcutText: "Ctrl+C"; command: "copy" }
    Entry { glyph: "\uE7AC"; text: qsTr("Open with"); command: "openWith" }
    Entry { glyph: "\uE792"; text: qsTr("Save as"); shortcutText: "Ctrl+S"; command: "saveAs" }
    PhotoEntry { glyph: "\uE744"; text: qsTr("Resize"); command: "resize"; enabled: photoMenu.photoReady }
    PhotoEntry { glyph: "\uE749"; text: qsTr("Print"); shortcutText: "Ctrl+P"; command: "print"; enabled: photoMenu.photoReady }
    Entry { glyph: "\uE72D"; text: qsTr("Share"); command: "share" }
    FlyoutMenu {
        offered: !photoMenu.isVideo
        title: qsTr("Set as")
        glyph: "\uE771"
        Entry { glyph: "\uEE3F"; text: qsTr("Set as lock screen"); shortcutText: "Ctrl+L"; command: "lockScreen" }
        Entry { glyph: "\uE7B5"; text: qsTr("Set as background"); command: "wallpaper" }
    }
    Entry { glyph: "\uE838"; text: qsTr("Open folder"); command: "folder" }
    Entry { glyph: "\uE946"; text: qsTr("File info"); shortcutText: "Alt+Enter"; command: "info" }
    FlyoutSeparator { visible: photoMenu.full; height: visible ? implicitHeight : 0 }
    Entry { glyph: "\uE74D"; text: qsTr("Delete"); shortcutText: "Del"; command: "delete"; visible: photoMenu.full; height: visible ? implicitHeight : 0 }
}
