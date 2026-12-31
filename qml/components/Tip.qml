import QtQuick
import QtQuick.Controls
import Frameadow

ToolTip {
    id: tip

    property bool above: false

    delay: 600
    timeout: 5000
    popupType: Popup.Item
    y: parent ? (above ? -implicitHeight - 6 : parent.height + 6) : 0
    padding: 8
    topPadding: 5
    bottomPadding: 7
    contentItem: Text {
        text: tip.text
        textFormat: Text.PlainText
        font.family: Theme.font
        font.pixelSize: 12
        color: Theme.text
    }
    background: Rectangle {
        color: Theme.flyout
        border.color: Theme.border
    }
}
