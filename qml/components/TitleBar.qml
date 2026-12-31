import QtQuick
import QtQuick.Window
import Frameadow

Item {
    id: bar

    property bool backVisible: false
    property alias title: titleText.text
    signal back()

    implicitHeight: Theme.titleBarHeight

    CaptionButton {
        id: backButton
        implicitWidth: 48
        visible: bar.backVisible
        glyph: "\uE72B"
        text: qsTr("Back")
        onClicked: bar.back()
    }
    Text {
        id: titleText
        anchors {
            left: bar.backVisible ? backButton.right : parent.left
            leftMargin: 12
            right: caption.left
            verticalCenter: parent.verticalCenter
        }
        textFormat: Text.PlainText
        font.family: Theme.font
        font.pixelSize: 12
        color: Theme.text
        elide: Text.ElideRight
    }
    Row {
        id: caption
        anchors.right: parent.right

        CaptionButton {
            glyph: "\uE921"
            text: qsTr("Minimize")
            onClicked: bar.Window.window.showMinimized()
        }
        CaptionButton {
            readonly property bool maximized: bar.Window.visibility === Window.Maximized
            glyph: maximized ? "\uE923" : "\uE922"
            text: maximized ? qsTr("Restore") : qsTr("Maximize")
            onClicked: maximized ? bar.Window.window.showNormal() : bar.Window.window.showMaximized()
        }
        CaptionButton {
            glyph: "\uE8BB"
            text: qsTr("Close")
            closes: true
            onClicked: bar.Window.window.close()
        }
    }

    Component.onCompleted: {
        App.chrome.addControl(backButton)
        App.chrome.addControl(caption)
    }
}
