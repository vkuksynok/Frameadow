import QtQuick
import QtQuick.Controls
import Frameadow

// Command bar button: an icon with an optional label and drop-down arrow.
AbstractButton {
    id: control

    property string glyph
    property color glyphColor: Theme.text
    property bool labelled: false
    property bool dropDown: false
    property bool active: false // stays highlighted while its flyout or pane is open
    property string shortcutText
    property real glyphSize: 16
    property bool tipAbove: false
    readonly property real labelSpace: label.implicitWidth + content.spacing // what the label adds to the width

    implicitHeight: Theme.barHeight
    implicitWidth: labelled || dropDown ? content.implicitWidth + 24 : 48
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : 0.35
    Accessible.name: text

    contentItem: Item {
        implicitWidth: content.implicitWidth

        Row {
            id: content
            anchors.centerIn: parent
            spacing: 10

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                text: control.glyph
                color: control.glyphColor
                font.pixelSize: control.glyphSize
                visible: text.length > 0
            }
            BodyText {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                text: control.text
                visible: control.labelled
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                text: "\uE70D"
                font.pixelSize: 9
                visible: control.dropDown
            }
        }
    }
    background: Rectangle {
        color: control.down ? Theme.pressed : control.hovered || control.active ? Theme.hover : "transparent"

        FocusFrame { visible: control.visualFocus }
    }

    Tip {
        above: control.tipAbove
        visible: control.hovered && !control.down && !control.active && (!control.labelled || control.shortcutText)
        text: control.shortcutText ? control.text + " (" + control.shortcutText + ")" : control.text
    }
}
