import QtQuick
import Frameadow

// Keyboard focus rectangle in the Windows 10 style.
Rectangle {
    anchors.fill: parent
    color: "transparent"
    border.width: 2
    border.color: Theme.dark ? "#ffffff" : "#000000"

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        color: "transparent"
        border.width: 1
        border.color: Theme.dark ? "#000000" : "#ffffff"
    }
}
