import QtQuick
import QtQuick.Controls
import Frameadow

MenuItem {
    id: control

    property string glyph: subMenu && subMenu.glyph !== undefined ? subMenu.glyph : ""
    property string shortcutText

    visible: subMenu?.offered ?? true
    implicitWidth: 40 + label.implicitWidth + (shortcutText ? hint.implicitWidth + 32 : 0) + 40
    implicitHeight: visible ? 36 : 0
    padding: 0
    arrow: null
    indicator: null

    contentItem: Item {
        opacity: control.enabled ? 1 : 0.35

        Icon {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            text: control.checked ? "\uE73E" : control.glyph
        }
        BodyText {
            id: label
            x: 40
            width: Math.min(implicitWidth, parent.width - x - (control.shortcutText ? hint.width + 32 : control.subMenu ? 32 : 12))
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: control.text
        }
        Label12 {
            id: hint
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: control.shortcutText
        }
        Icon {
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: "\uE76C"
            font.pixelSize: 10
            visible: control.subMenu !== null
        }
    }
    background: Rectangle {
        color: control.down ? Theme.pressed : control.highlighted ? Theme.hover : "transparent"
    }
}
