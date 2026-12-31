import QtQuick
import Frameadow

Item {
    id: stage

    readonly property alias ink: ink

    ImageItem {
        id: picture
        readonly property real fit: implicitWidth > 0
            ? Math.min((stage.width - 32) / implicitWidth, (stage.height - 32) / implicitHeight) : 0
        anchors.centerIn: parent
        image: App.edit.resultImage
        width: Math.round(implicitWidth * fit)
        height: Math.round(implicitHeight * fit)

        InkItem {
            id: ink
            anchors.fill: parent
            pictureSize: App.edit.pictureSize
            HoverHandler { cursorShape: Qt.CrossCursor }
        }
    }
    Connections {
        target: App.edit
        function onPathChanged() { ink.reset() }
    }
}
