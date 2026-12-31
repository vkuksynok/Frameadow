import QtQuick
import QtQuick.Controls
import Frameadow

Row {
    id: tools

    required property InkItem ink
    property var pens: [
        { tool: InkItem.Pen, glyph: "\uE76D", name: qsTr("Ballpoint pen"), color: "#e81123", thickness: 5 },
        { tool: InkItem.Pencil, glyph: "\uED63", name: qsTr("Pencil"), color: "#404040", thickness: 7 },
        { tool: InkItem.Calligraphy, glyph: "\uEDFB", name: qsTr("Calligraphy pen"), color: "#0078d7", thickness: 14 }
    ]
    readonly property var swatches: [
        "#000000", "#ffffff", "#d1d3d4", "#a7a9ac", "#808285", "#58595b",
        "#b31564", "#e61b1b", "#ff5500", "#ffaa00", "#ffce00", "#ffe600",
        "#a2e61b", "#26e600", "#008055", "#00aacc", "#004de6", "#3d00b8",
        "#6600cc", "#600080", "#f7d7c4", "#bb9167", "#8e562e", "#613d30"
    ]

    function choose(index) {
        ink.tool = pens[index].tool
        ink.color = pens[index].color
        ink.thickness = pens[index].thickness
    }
    function change(index, values) {
        const copy = pens.slice()
        copy[index] = Object.assign({}, copy[index], values)
        pens = copy
        choose(index)
    }

    onVisibleChanged: if (visible) choose(0)
    Component.onCompleted: choose(0)

    Repeater {
        model: 3
        delegate: BarButton {
            id: pen
            required property int index
            readonly property var setup: tools.pens[index]
            readonly property bool current: tools.ink.tool === setup.tool
            glyph: setup.glyph
            glyphSize: 20
            text: setup.name
            dropDown: current
            active: current
            onClicked: current ? options.open() : tools.choose(index)

            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 8; bottomMargin: 4 }
                height: 4
                color: pen.setup.color
                border.color: Theme.border
            }
            FlyoutPanel {
                id: options
                x: (pen.width - width) / 2
                y: pen.height
                contentItem: Column {
                    spacing: 12
                    BodyText { text: qsTr("Colors") }
                    Grid {
                        columns: 6
                        spacing: 4
                        Repeater {
                            model: tools.swatches
                            delegate: AbstractButton {
                                id: swatch
                                required property string modelData
                                readonly property bool current: Qt.colorEqual(pen.setup.color, modelData)
                                width: 36
                                height: 36
                                Accessible.name: modelData
                                onClicked: tools.change(pen.index, { color: modelData })
                                background: Rectangle {
                                    color: swatch.modelData
                                    border.width: swatch.current ? 3 : swatch.hovered ? 2 : 1
                                    border.color: swatch.current ? Theme.accent : swatch.hovered ? Theme.text : Theme.border
                                }
                            }
                        }
                    }
                    BodyText { text: qsTr("Size") }
                    Slider {
                        width: parent.width
                        from: 1
                        to: 48
                        value: pen.setup.thickness
                        Accessible.name: qsTr("Size")
                        onMoved: tools.change(pen.index, { thickness: value })
                    }
                    Item {
                        width: parent.width
                        height: 52
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width - 24
                            height: pen.setup.thickness
                            radius: height / 2
                            color: pen.setup.color
                            border.color: Theme.border
                            border.width: Qt.colorEqual(pen.setup.color, Theme.flyout) ? 1 : 0
                        }
                    }
                }
            }
        }
    }
    BarButton {
        glyph: "\uE75C"
        glyphSize: 20
        text: qsTr("Eraser")
        active: tools.ink.tool === InkItem.Eraser
        onClicked: tools.ink.tool = InkItem.Eraser
    }
}
