import QtQuick
import QtQuick.Controls
import Frameadow

AbstractButton {
    id: control

    focusPolicy: Qt.TabFocus
    contentItem: Text {
        text: control.text
        font.family: Theme.font
        font.pixelSize: 14
        color: control.hovered ? Theme.textSecondary : Theme.dark ? Qt.lighter(Theme.accent, 1.6) : Theme.accent
    }
    background: FocusFrame {
        anchors.margins: -4
        visible: control.visualFocus
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
