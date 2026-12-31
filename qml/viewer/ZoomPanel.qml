import QtQuick
import QtQuick.Controls
import Frameadow

FlyoutPanel {
    id: panel

    required property PhotoView view

    padding: 4
    contentItem: Row {
        BarButton {
            implicitWidth: 40
            implicitHeight: 40
            glyph: "\uE71F"
            text: qsTr("Zoom out")
            shortcutText: "Ctrl+−"
            enabled: panel.view.zoom > panel.view.fitZoom * 1.001
            onClicked: panel.view.zoomBy(0.8)
        }
        Slider {
            id: slider
            readonly property real low: Math.log(panel.view.fitZoom)
            readonly property real high: Math.log(panel.view.maxZoom)
            width: 200
            height: 40
            Accessible.name: qsTr("Zoom")
            onMoved: panel.view.zoomTo(Math.exp(low + (high - low) * value), false)

            Binding on value {
                value: slider.high > slider.low
                    ? (Math.log(panel.view.zoom) - slider.low) / (slider.high - slider.low) : 0
                when: !slider.pressed
                restoreMode: Binding.RestoreNone
            }
        }
        BarButton {
            implicitWidth: 40
            implicitHeight: 40
            glyph: "\uE8A3"
            text: qsTr("Zoom in")
            shortcutText: "Ctrl++"
            enabled: panel.view.zoom < panel.view.maxZoom * 0.999
            onClicked: panel.view.zoomBy(1.25)
        }
        BodyText {
            width: 56
            height: 40
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            text: Math.round(panel.view.zoom * 100) + "%"
        }
        BarButton {
            implicitWidth: 40
            implicitHeight: 40
            glyph: panel.view.fitted ? "\uE799" : "\uE9A6"
            text: panel.view.fitted ? qsTr("Actual size") : qsTr("Fit to window")
            shortcutText: panel.view.fitted ? "Ctrl+1" : "Ctrl+0"
            onClicked: panel.view.fitted ? panel.view.zoomTo(1) : panel.view.fit()
        }
    }
}
