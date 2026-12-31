import QtQuick
import QtQuick.Controls
import Frameadow

// Labelled slider from -100 to 100 (or 0 to 100); double-click returns to the default.
Item {
    id: control

    property string label
    property real value: 0      // -1…1
    property bool symmetric: true
    property real defaultValue: 0
    property bool prominent: false
    signal moved(real value)
    signal pressedChanged(bool pressed)

    implicitWidth: 272
    implicitHeight: 52
    opacity: enabled ? 1 : 0.4

    Text {
        font.family: Theme.font
        font.pixelSize: control.prominent ? 15 : 13
        font.weight: control.prominent ? Font.DemiBold : Font.Normal
        color: Theme.text
        text: control.label
    }
    Label12 {
        anchors.right: parent.right
        text: (control.value > 0 && control.symmetric ? "+" : "") + Math.round(control.value * 100)
    }
    Slider {
        id: slider
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 32
        leftPadding: 0
        rightPadding: 0
        from: control.symmetric ? -1 : 0
        to: 1
        stepSize: 0.01
        Accessible.name: control.label
        onMoved: control.moved(Math.abs(value) < 0.025 && control.symmetric ? 0 : value)
        onPressedChanged: control.pressedChanged(pressed)

        Binding on value {
            value: control.value
            when: !slider.pressed
            restoreMode: Binding.RestoreNone
        }

        background: Item {
            x: slider.leftPadding
            y: slider.topPadding + (slider.availableHeight - height) / 2
            width: slider.availableWidth
            height: 18

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 2
                color: Theme.dark ? "#666666" : "#999999"
            }
            Rectangle {
                readonly property real zero: control.symmetric ? parent.width / 2 : 0
                readonly property real knob: slider.visualPosition * parent.width
                anchors.verticalCenter: parent.verticalCenter
                x: Math.min(zero, knob)
                width: Math.abs(knob - zero)
                height: 2
                color: Theme.accent
            }
            Rectangle {
                visible: control.symmetric
                x: parent.width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: 8
                color: Theme.textSecondary
            }
        }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            gesturePolicy: TapHandler.DragThreshold
            onDoubleTapped: control.moved(control.defaultValue)
        }
    }
}
