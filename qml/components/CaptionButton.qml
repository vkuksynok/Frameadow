import QtQuick
import QtQuick.Controls
import Frameadow

AbstractButton {
    id: control

    property string glyph
    property bool closes: false

    implicitWidth: 46
    implicitHeight: Theme.titleBarHeight
    focusPolicy: Qt.NoFocus
    Accessible.name: text

    contentItem: Icon {
        text: control.glyph
        font.pixelSize: 10
        color: control.closes && (control.hovered || control.down) ? "#ffffff" : Theme.text
    }
    background: Rectangle {
        color: control.closes ? (control.down ? "#f1707a" : control.hovered ? "#e81123" : "transparent")
                              : (control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent")
    }
}
