import QtQuick
import QtQuick.Controls
import Frameadow

ScrollView {
    id: panel

    readonly property var tone: App.edit.tone
    property string retouching // "", "spot" or "redeye"

    onVisibleChanged: if (!visible) retouching = ""
    contentWidth: availableWidth
    clip: true

    component Tone: CenterSlider {
        property string name
        width: parent.width
        value: panel.tone[name] ?? 0
        onMoved: value => App.edit.setTone(name, value)
        onPressedChanged: pressed => pressed ? App.edit.beginGesture() : App.edit.endGesture()
    }
    // A main slider whose details unfold below it.
    component Group: Column {
        id: group
        property string label
        property string name
        property bool expanded: false
        default property alias details: detailColumn.data
        width: parent.width
        spacing: 4

        Item {
            width: parent.width
            height: main.height
            Tone { id: main; name: group.name; label: group.label; prominent: true; width: parent.width - 36 }
            BarButton {
                anchors { right: parent.right; rightMargin: -8 }
                implicitWidth: 32
                implicitHeight: 32
                glyph: group.expanded ? "\uE70E" : "\uE70D"
                glyphSize: 12
                text: group.expanded ? qsTr("Show less") : qsTr("Show more")
                onClicked: group.expanded = !group.expanded
            }
        }
        Item {
            width: parent.width
            height: group.expanded ? detailColumn.height : 0
            clip: true
            enabled: group.expanded
            Behavior on height { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            Column {
                id: detailColumn
                x: 16
                width: parent.width - 16
                topPadding: 8
                bottomPadding: 8
                spacing: 8
            }
        }
    }

    Column {
        x: 24
        topPadding: 24
        bottomPadding: 24
        width: panel.availableWidth - 48
        spacing: 20

        Group {
            label: qsTr("Light")
            name: "light"
            Tone { name: "contrast"; label: qsTr("Contrast") }
            Tone { name: "exposure"; label: qsTr("Exposure") }
            Tone { name: "highlights"; label: qsTr("Highlights") }
            Tone { name: "shadows"; label: qsTr("Shadows") }
        }
        Group {
            label: qsTr("Color")
            name: "color"
            Tone { name: "tint"; label: qsTr("Tint") }
            Tone { name: "warmth"; label: qsTr("Warmth") }
        }
        Tone { name: "clarity"; label: qsTr("Clarity"); prominent: true }
        Tone { name: "vignette"; label: qsTr("Vignette"); prominent: true }

        Rectangle { width: parent.width; height: 1; color: Theme.separator }

        component Tool: AbstractButton {
            id: tool
            property string kind
            property string glyph
            readonly property bool on: panel.retouching === kind
            width: parent.width
            height: 48
            Accessible.name: text
            onClicked: panel.retouching = on ? "" : kind
            contentItem: Row {
                spacing: 12
                leftPadding: 12
                Icon { anchors.verticalCenter: parent.verticalCenter; text: tool.glyph; color: tool.on ? "white" : Theme.text }
                BodyText { anchors.verticalCenter: parent.verticalCenter; text: tool.text; color: tool.on ? "white" : Theme.text }
            }
            background: Rectangle {
                color: tool.on ? Theme.accent : tool.down ? Theme.pressed : tool.hovered ? Theme.hover : "transparent"
                border.color: tool.on ? Theme.accent : Theme.border
                FocusFrame { visible: tool.visualFocus }
            }
        }
        Column {
            width: parent.width
            spacing: 8
            Tool { kind: "redeye"; glyph: "\uE7B3"; text: qsTr("Red eye") }
            Tool { kind: "spot"; glyph: "\uE9A9"; text: qsTr("Spot fix") }
            Label12 {
                width: parent.width
                wrapMode: Text.Wrap
                visible: panel.retouching.length > 0
                text: panel.retouching === "redeye" ? qsTr("Click each red eye. Use the mouse wheel to change the size of the circle.")
                                                    : qsTr("Click a spot to remove it. Use the mouse wheel to change the size of the circle.")
            }
        }
    }
}
