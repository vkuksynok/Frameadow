import QtQuick
import QtQuick.Controls
import Frameadow

ScrollView {
    id: panel

    contentWidth: availableWidth
    clip: true

    Column {
        x: 24
        topPadding: 24
        bottomPadding: 24
        width: panel.availableWidth - 48
        spacing: 20

        Column {
            width: parent.width
            spacing: 8
            PanelTitle { text: qsTr("Straightening") }
            Slider {
                id: angle
                width: parent.width
                from: -45
                to: 45
                stepSize: 0.1
                Accessible.name: qsTr("Straightening")
                onMoved: App.edit.angle = Math.abs(value) < 0.6 ? 0 : value
                onPressedChanged: pressed ? App.edit.beginGesture() : App.edit.endGesture()
                Binding on value {
                    value: App.edit.angle
                    when: !angle.pressed
                    restoreMode: Binding.RestoreNone
                }
            }
            Item {
                width: parent.width
                height: 20
                Label12 {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Number(App.edit.angle).toLocaleString(Qt.locale(), "f", 1) + "°"
                }
            }
        }

        component Command: AbstractButton {
            id: command
            property string glyph
            width: parent.width
            height: 44
            Accessible.name: text
            contentItem: Item {
                Icon { x: 12; width: 20; anchors.verticalCenter: parent.verticalCenter; text: command.glyph }
                BodyText { x: 48; anchors.verticalCenter: parent.verticalCenter; text: command.text }
            }
            background: Rectangle {
                color: command.down ? Theme.pressed : command.hovered ? Theme.hover : "transparent"
                FocusFrame { visible: command.visualFocus }
            }
        }
        Column {
            width: parent.width
            Command { glyph: "\uE7AD"; text: qsTr("Rotate"); onClicked: App.edit.rotate() }
            Command { glyph: "\uE8AB"; text: qsTr("Flip"); onClicked: App.edit.flip() }
        }

        Column {
            width: parent.width
            spacing: 8
            PanelTitle { text: qsTr("Aspect ratio") }
            Column {
                width: parent.width
                Repeater {
                    model: [
                        { name: qsTr("Custom"), ratio: 0 },
                        { name: qsTr("Original"), ratio: -1 },
                        { name: qsTr("Square"), ratio: 1 },
                        { name: qsTr("Widescreen (16:9)"), ratio: 16 / 9 },
                        { name: "4:3", ratio: 4 / 3 },
                        { name: "3:2", ratio: 3 / 2 },
                        { name: "5:4", ratio: 5 / 4 }
                    ]
                    delegate: RadioButton {
                        id: option
                        required property var modelData
                        readonly property size picture: Qt.size(App.edit.pictureSize.width, App.edit.pictureSize.height)
                        readonly property real own: picture.height > 0 ? picture.width / picture.height : 1
                        // Fixed ratios follow the orientation of the picture.
                        readonly property real wanted: modelData.ratio === 0 ? 0
                            : modelData.ratio < 0 ? own
                            : own < 1 ? 1 / modelData.ratio : modelData.ratio
                        width: parent.width
                        height: 34
                        text: modelData.name
                        font.family: Theme.font
                        font.pixelSize: 14
                        // A picture that is 4:3 itself has "Original" marked, not both.
                        checked: Math.abs(App.edit.aspect - wanted) < 1e-6
                                 && (modelData.ratio <= 0 || Math.abs(own - wanted) >= 1e-6)
                        onClicked: App.edit.aspect = wanted
                    }
                }
            }
        }
    }
}
