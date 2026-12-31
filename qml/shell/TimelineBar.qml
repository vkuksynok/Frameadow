import QtQuick
import Frameadow

// Scroll bar that also shows where each year starts.
Item {
    id: bar

    required property Flickable flickable
    property var entries: []
    property real offset: 0
    property string currentTitle

    readonly property real range: Math.max(1, flickable.contentHeight - flickable.height)
    readonly property bool scrollable: flickable.contentHeight > flickable.height + 1
    readonly property real track: height - 24
    readonly property bool engaged: area.containsMouse || area.pressed

    function positionOf(contentY) { return 12 + track * Math.max(0, Math.min(1, contentY / range)) }

    // Years, without the ones that would overlap their predecessor.
    readonly property var years: {
        const result = []
        let lastYear = "", lastY = -100
        for (const entry of entries) {
            if (entry.year === lastYear)
                continue
            const y = positionOf(entry.y + offset)
            lastYear = entry.year
            if (y - lastY < 22)
                continue
            result.push({ year: entry.year, y: y })
            lastY = y
        }
        return result
    }

    visible: scrollable

    Repeater {
        model: bar.years
        delegate: Label12 {
            required property var modelData
            anchors { right: parent.right; rightMargin: 14 }
            y: modelData.y - height / 2
            text: modelData.year
            opacity: bar.engaged ? 1 : 0.55
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
    }
    Rectangle {
        id: thumb
        anchors.right: parent.right
        width: bar.engaged ? 10 : 4
        height: Math.max(32, bar.height * bar.flickable.height / Math.max(1, bar.flickable.contentHeight))
        y: Math.max(0, Math.min(bar.height - height, bar.flickable.contentY / bar.range * (bar.height - height)))
        color: area.pressed ? Theme.accent : Theme.dark ? "#8c8c8c" : "#7a7a7a"
        Behavior on width { NumberAnimation { duration: Theme.fast } }
    }
    Rectangle {
        visible: area.pressed && bar.currentTitle.length > 0
        anchors { right: thumb.left; rightMargin: 52; verticalCenter: thumb.verticalCenter }
        width: tip.implicitWidth + 24
        height: 36
        color: Theme.flyout
        border.color: Theme.border
        BodyText {
            id: tip
            anchors.centerIn: parent
            text: bar.currentTitle
        }
    }
    MouseArea {
        id: area
        property real grab: 0
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        function moveTo(y) {
            const span = bar.height - thumb.height
            bar.flickable.contentY = Math.max(0, Math.min(1, (y - grab) / Math.max(1, span))) * bar.range
        }
        onPressed: mouse => {
            const inside = mouse.y >= thumb.y && mouse.y <= thumb.y + thumb.height
            grab = inside ? mouse.y - thumb.y : thumb.height / 2
            moveTo(mouse.y)
        }
        onPositionChanged: mouse => { if (pressed) moveTo(mouse.y) }
    }
}
