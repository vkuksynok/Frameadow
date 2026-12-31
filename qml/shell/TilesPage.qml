import QtQuick
import QtQuick.Controls
import Frameadow

// Heading with a wrapping flow of tiles.
ScrollView {
    id: page

    property string title
    default property alias tiles: flow.data

    contentWidth: availableWidth
    clip: true

    Column {
        x: 24
        topPadding: 14
        bottomPadding: 24
        spacing: 16
        width: page.availableWidth - 48

        Text {
            text: page.title
            font.family: Theme.font
            font.pixelSize: 24
            font.weight: Font.Light
            color: Theme.text
        }
        Flow {
            id: flow
            width: parent.width
            spacing: 12
        }
    }
}
