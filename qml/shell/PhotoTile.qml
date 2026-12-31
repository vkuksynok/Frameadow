import QtQuick
import Frameadow

Item {
    id: tile

    property string path
    property url url
    property bool favorite: false
    property bool video: false
    property string duration
    property bool selected: false
    property bool selecting: false
    property bool focused: false
    signal opened()
    signal toggled(bool extend)
    signal menuRequested()

    Accessible.role: Accessible.Button
    Accessible.onPressAction: tile.opened()

    Rectangle {
        anchors.fill: parent
        color: Theme.placeholder

        Icon {
            anchors.centerIn: parent
            visible: picture.status === Image.Error
            text: tile.video ? "\uE714" : "\uEB9F"
            font.pixelSize: 24
            color: Theme.textSecondary
        }
    }
    Image {
        id: picture
        anchors { fill: parent; margins: tile.selected ? 10 : 0 }
        source: tile.url
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
        mipmap: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        Behavior on anchors.margins { NumberAnimation { duration: Theme.fast } }
    }
    Icon {
        anchors { left: parent.left; bottom: parent.bottom; margins: tile.selected ? 16 : 8 }
        visible: tile.favorite
        text: "\uEB52"
        font.pixelSize: 14
        color: "white"
        style: Text.Outline
        styleColor: "#60000000"
    }
    Rectangle {
        anchors { right: parent.right; bottom: parent.bottom; margins: tile.selected ? 16 : 6 }
        width: length.width + 12
        height: 20
        visible: tile.video
        color: "#99000000"

        Row {
            id: length
            anchors.centerIn: parent
            spacing: 5
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                text: "\uE768"
                font.pixelSize: 10
                color: "white"
            }
            Label12 {
                text: tile.duration
                visible: text
                color: "white"
            }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                tile.menuRequested()
            else if (tile.selecting || mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))
                tile.toggled(mouse.modifiers & Qt.ShiftModifier)
            else
                tile.opened()
        }
        onPressAndHold: mouse => { if (mouse.source !== Qt.MouseEventNotSynthesized) tile.toggled(false) }
    }
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.width: tile.selected ? 2 : area.containsMouse || check.containsMouse ? 2 : 0
        border.color: tile.selected ? Theme.accent : Theme.dark ? "#b0ffffff" : "#90000000"
    }
    Rectangle {
        anchors { right: parent.right; top: parent.top; margins: 8 }
        width: 22
        height: 22
        visible: tile.selecting || tile.selected || area.containsMouse || check.containsMouse
        color: tile.selected ? Theme.accent : "#80000000"
        border.width: 2
        border.color: tile.selected ? Theme.accent : "white"

        Icon {
            anchors.centerIn: parent
            visible: tile.selected
            text: "\uE73E"
            font.pixelSize: 13
            color: "white"
        }
        MouseArea {
            id: check
            anchors { fill: parent; margins: -8 }
            hoverEnabled: true
            onClicked: mouse => tile.toggled(mouse.modifiers & Qt.ShiftModifier)
        }
    }
    FocusFrame { visible: tile.focused }
}
