import QtQuick
import QtQuick.Controls
import Frameadow

Menu {
    id: menu

    // For a submenu:
    property string glyph
    property bool offered: true

    popupType: Popup.Item
    cascade: true
    overlap: 0
    margins: 4
    topPadding: 4
    bottomPadding: 4
    leftPadding: 1
    rightPadding: 1
    implicitWidth: {
        let widest = 200
        for (let i = 0; i < count; ++i)
            widest = Math.max(widest, itemAt(i)?.implicitWidth ?? 0)
        return Math.min(widest, 420) + 2
    }
    delegate: FlyoutItem {}

    background: Rectangle {
        color: Theme.flyout
        border.color: Theme.border
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast / 2 }
    }
}
