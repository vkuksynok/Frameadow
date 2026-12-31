import QtQuick
import QtQuick.Controls
import Frameadow

// Free-form flyout attached to a button.
Popup {
    popupType: Popup.Item
    padding: 12
    margins: 8
    focus: true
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
