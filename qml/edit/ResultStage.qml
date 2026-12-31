import QtQuick
import Frameadow

Item {
    id: stage

    property string retouching // "", "spot" or "redeye"
    property real brush: 16    // radius on screen

    ImageItem {
        id: picture
        readonly property real fit: implicitWidth > 0
            ? Math.min((stage.width - 48) / implicitWidth, (stage.height - 48) / implicitHeight) : 0
        anchors.centerIn: parent
        image: App.edit.resultImage
        width: Math.round(implicitWidth * fit)
        height: Math.round(implicitHeight * fit)

        MouseArea {
            id: area
            anchors.fill: parent
            enabled: stage.retouching.length > 0
            hoverEnabled: true
            cursorShape: enabled ? Qt.CrossCursor : Qt.ArrowCursor
            onClicked: mouse => App.edit.retouch(stage.retouching === "redeye",
                Qt.point(mouse.x / width, mouse.y / height), stage.brush / width)
            onWheel: wheel => stage.brush = Math.max(4, Math.min(80, stage.brush * (wheel.angleDelta.y > 0 ? 1.15 : 0.87)))
        }
        Rectangle {
            visible: area.enabled && area.containsMouse
            x: area.mouseX - stage.brush
            y: area.mouseY - stage.brush
            width: stage.brush * 2
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: "white"
            Rectangle {
                anchors { fill: parent; margins: 2 }
                radius: width / 2
                color: "transparent"
                border.color: "#80000000"
            }
        }
    }
}
