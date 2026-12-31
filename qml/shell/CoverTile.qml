import QtQuick
import QtQuick.Controls
import Frameadow

// Album or folder: up to four covers with a caption.
AbstractButton {
    id: tile

    property string title
    property string subtitle
    property var covers: []
    property string glyph
    property bool plain: false // a command rather than a container

    width: 208
    height: 196
    Accessible.name: title

    contentItem: Item {
        Rectangle {
            id: frame
            width: parent.width
            height: 140
            color: Theme.placeholder
            clip: true

            Grid {
                anchors.fill: parent
                columns: tile.covers.length > 1 ? 2 : 1
                spacing: 2
                Repeater {
                    // Three pictures leave a gap in the grid; show two instead.
                    model: tile.covers.length >= 4 ? tile.covers.slice(0, 4) : tile.covers.slice(0, Math.min(2, tile.covers.length))
                    delegate: Image {
                        required property string modelData
                        width: tile.covers.length > 1 ? (frame.width - 2) / 2 : frame.width
                        height: tile.covers.length >= 4 ? (frame.height - 2) / 2 : frame.height
                        source: modelData
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        mipmap: true
                    }
                }
            }
            Icon {
                anchors.centerIn: parent
                visible: tile.covers.length === 0
                text: tile.glyph
                font.pixelSize: 32
                color: tile.plain ? Theme.text : Theme.textSecondary
            }
            Rectangle {
                anchors.fill: parent
                color: tile.down ? Theme.pressed : "transparent"
                border.width: tile.hovered ? 2 : 0
                border.color: Theme.dark ? "#b0ffffff" : "#90000000"
            }
        }
        BodyText {
            anchors { top: frame.bottom; topMargin: 8 }
            width: parent.width
            elide: Text.ElideRight
            text: tile.title
        }
        Label12 {
            anchors { top: frame.bottom; topMargin: 29 }
            width: parent.width
            elide: Text.ElideRight
            text: tile.subtitle
        }
        FocusFrame { visible: tile.visualFocus }
    }
    background: null
}
