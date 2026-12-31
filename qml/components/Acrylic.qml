import QtQuick
import QtQuick.Effects
import Frameadow

// Blurs what lies behind it inside the window, like in-app acrylic.
Item {
    id: acrylic

    required property Item behind
    property color tint: Theme.barTint
    property point origin: Qt.point(x, y) // position of this item in `behind`

    ShaderEffectSource {
        id: snapshot
        anchors.fill: parent
        sourceItem: acrylic.visible ? acrylic.behind : null
        sourceRect: Qt.rect(acrylic.origin.x, acrylic.origin.y, acrylic.width, acrylic.height)
        textureSize: Qt.size(Math.max(1, width / 2), Math.max(1, height / 2))
        visible: false
    }
    MultiEffect {
        anchors.fill: parent
        source: snapshot
        autoPaddingEnabled: false
        blurEnabled: true
        blur: 1
        blurMax: 40
    }
    Rectangle {
        anchors.fill: parent
        color: acrylic.tint
    }
}
