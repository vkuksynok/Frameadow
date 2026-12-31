import QtQuick
import Frameadow

Rectangle {
    id: toast

    function show(message) {
        label.text = message
        opacity = 1
        timer.restart()
    }

    width: Math.min(label.implicitWidth + 32, parent.width - 48)
    height: label.implicitHeight + 20
    color: Theme.flyout
    border.color: Theme.border
    opacity: 0
    visible: opacity > 0
    Accessible.role: Accessible.AlertMessage
    Accessible.name: label.text
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

    BodyText {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, toast.width - 32)
        wrapMode: Text.Wrap
    }
    Timer {
        id: timer
        interval: 3500
        onTriggered: toast.opacity = 0
    }
    TapHandler { onTapped: toast.opacity = 0 }
}
