import QtQuick
import QtQuick.Controls
import Frameadow

ScrollView {
    id: panel

    readonly property var tone: App.edit.tone

    contentWidth: availableWidth
    clip: true

    Column {
        x: 24
        topPadding: 24
        bottomPadding: 24
        width: panel.availableWidth - 48
        spacing: 16

        PanelTitle { text: qsTr("Enhance your photo") }
        AbstractButton {
            id: enhance
            readonly property bool on: (panel.tone.enhance ?? 0) > 0
            width: parent.width
            height: 48
            text: on ? qsTr("Enhanced") : qsTr("Enhance automatically")
            Accessible.name: text
            onClicked: App.edit.setTone("enhance", on ? 0 : 0.7)
            contentItem: Row {
                spacing: 12
                leftPadding: 12
                Icon { anchors.verticalCenter: parent.verticalCenter; text: "\uE793"; color: enhance.on ? "white" : Theme.text }
                BodyText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: enhance.text
                    color: enhance.on ? "white" : Theme.text
                }
            }
            background: Rectangle {
                color: enhance.on ? Theme.accent : enhance.down ? Theme.pressed : enhance.hovered ? Theme.hover : "transparent"
                border.color: enhance.on ? Theme.accent : Theme.border
                FocusFrame { visible: enhance.visualFocus }
            }
        }
        CenterSlider {
            width: parent.width
            visible: enhance.on
            symmetric: false
            label: qsTr("Strength")
            defaultValue: 0.7
            value: panel.tone.enhance ?? 0
            onMoved: value => App.edit.setTone("enhance", Math.max(0.01, value))
            onPressedChanged: pressed => pressed ? App.edit.beginGesture() : App.edit.endGesture()
        }

        Rectangle { width: parent.width; height: 1; color: Theme.separator }

        PanelTitle { text: qsTr("Choose a filter") }
        CenterSlider {
            width: parent.width
            enabled: (panel.tone.filter ?? 0) > 0
            symmetric: false
            label: qsTr("Filter intensity")
            defaultValue: 1
            value: panel.tone.filterStrength ?? 1
            onMoved: value => App.edit.setTone("filterStrength", value)
            onPressedChanged: pressed => pressed ? App.edit.beginGesture() : App.edit.endGesture()
        }
        Grid {
            columns: 3
            spacing: 8
            Repeater {
                model: App.edit.filters
                delegate: AbstractButton {
                    id: tile
                    required property var modelData
                    required property int index
                    readonly property bool current: panel.tone.filter === index
                    width: (panel.availableWidth - 48 - 16) / 3
                    height: width + 24
                    Accessible.name: modelData.name
                    onClicked: App.edit.setFilter(index)
                    contentItem: Item {
                        ImageItem {
                            width: parent.width
                            height: width
                            cover: true
                            image: tile.modelData.image
                        }
                        Rectangle {
                            width: parent.width
                            height: width
                            color: "transparent"
                            border.width: tile.current ? 3 : tile.hovered ? 2 : 0
                            border.color: tile.current ? Theme.accent : Theme.textSecondary
                        }
                        Label12 {
                            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
                            text: tile.modelData.name
                            color: tile.current ? Theme.text : Theme.textSecondary
                            font.weight: tile.current ? Font.DemiBold : Font.Normal
                        }
                        FocusFrame { visible: tile.visualFocus }
                    }
                    background: null
                }
            }
        }
    }
}
