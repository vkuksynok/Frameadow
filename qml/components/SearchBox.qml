import QtQuick
import QtQuick.Controls
import Frameadow

TextField {
    id: field

    implicitWidth: 260
    implicitHeight: 32
    rightPadding: 36
    font.family: Theme.font
    font.pixelSize: 14
    placeholderText: qsTr("Search by name, folder or date")
    selectByMouse: true

    AbstractButton {
        id: button
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 2 }
        width: 30
        focusPolicy: Qt.NoFocus
        text: field.text ? qsTr("Clear") : qsTr("Search")
        contentItem: Icon {
            text: field.text ? "\uE711" : "\uE721"
            font.pixelSize: 12
            // The Universal field turns white when it has focus, whatever the theme.
            color: field.activeFocus ? "#000000" : Theme.text
        }
        background: Rectangle {
            color: button.hovered ? Theme.accent : "transparent"
        }
        onClicked: field.text ? field.clear() : field.forceActiveFocus()
    }
    Keys.onEscapePressed: event => {
        if (text)
            clear()
        else
            event.accepted = false
    }
}
