import QtQuick
import QtQuick.Controls
import Frameadow

ContentDialog {
    id: dialog

    property string path
    property size original: Qt.size(0, 0)
    property bool custom: false
    property int quality: 90
    readonly property int targetWidth: parseInt(widthField.text) || 0
    readonly property int targetHeight: parseInt(heightField.text) || 0

    function openFor(file, size) {
        path = file
        original = size
        custom = false
        widthField.text = size.width
        heightField.text = size.height
        open()
    }
    // Largest size with the photo's proportions that stays within `megapixels`.
    function sizeFor(megapixels) {
        const scale = Math.min(1, Math.sqrt(megapixels * 1e6 / (original.width * original.height)))
        return Qt.size(Math.max(1, Math.round(original.width * scale)), Math.max(1, Math.round(original.height * scale)))
    }
    function apply(size) {
        close()
        App.resizeCopy(path, size.width, size.height, quality)
    }

    title: custom ? qsTr("Define custom dimensions") : qsTr("Resize image")
    primaryText: custom ? qsTr("Save resized copy") : ""
    primaryEnabled: targetWidth > 0 && targetHeight > 0 && targetWidth <= 30000 && targetHeight <= 30000
    onAccepted: App.resizeCopy(path, targetWidth, targetHeight, quality)

    BodyText {
        width: parent.width
        visible: !dialog.custom
        wrapMode: Text.Wrap
        text: qsTr("Current size: %1 × %2 pixels. The resized copy is saved as a new file.")
            .arg(dialog.original.width).arg(dialog.original.height)
    }
    Column {
        width: parent.width
        visible: !dialog.custom
        spacing: 2

        Repeater {
            model: [
                { name: qsTr("S"), megapixels: 0.25, hint: qsTr("For profile pictures and thumbnails") },
                { name: qsTr("M"), megapixels: 2, hint: qsTr("For email attachments and messages") },
                { name: qsTr("L"), megapixels: 4, hint: qsTr("For viewing on a computer") }
            ]
            delegate: AbstractButton {
                id: preset
                required property var modelData
                readonly property size target: dialog.sizeFor(modelData.megapixels)
                width: parent.width
                height: 56
                enabled: target.width < dialog.original.width
                opacity: enabled ? 1 : 0.4
                Accessible.name: modelData.hint
                onClicked: dialog.apply(target)
                background: Rectangle {
                    color: preset.down ? Theme.pressed : preset.hovered ? Theme.hover : "transparent"
                    FocusFrame { visible: preset.visualFocus }
                }
                contentItem: Item {
                    Text {
                        width: 48
                        height: parent.height
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: preset.modelData.name
                        font.family: Theme.font
                        font.pixelSize: 22
                        font.weight: Font.Light
                        color: Theme.text
                    }
                    Column {
                        x: 56
                        anchors.verticalCenter: parent.verticalCenter
                        BodyText {
                            text: qsTr("%1 MP (%2 × %3)").arg(Number(preset.modelData.megapixels).toLocaleString(Qt.locale(), "f", preset.modelData.megapixels < 1 ? 2 : 0))
                                .arg(preset.target.width).arg(preset.target.height)
                        }
                        Label12 { text: preset.modelData.hint }
                    }
                }
            }
        }
        Item { width: 1; height: 8 }
        Link {
            text: qsTr("Define custom dimensions")
            onClicked: {
                dialog.custom = true
                widthField.forceActiveFocus()
                widthField.selectAll()
            }
        }
    }

    Row {
        visible: dialog.custom
        spacing: 12

        component SizeField: Column {
            property alias text: field.text
            property alias caption: captionText.text
            signal edited()
            function forceActiveFocus() { field.forceActiveFocus() }
            function selectAll() { field.selectAll() }
            spacing: 4
            Label12 { id: captionText }
            TextField {
                id: field
                width: 150
                font.family: Theme.font
                font.pixelSize: 14
                validator: IntValidator { bottom: 1; top: 30000 }
                selectByMouse: true
                Accessible.name: captionText.text
                onTextEdited: parent.edited()
                onAccepted: dialog.accept()
            }
        }
        SizeField {
            id: widthField
            caption: qsTr("Width (px)")
            onEdited: if (keepRatio.checked && dialog.targetWidth)
                heightField.text = Math.max(1, Math.round(dialog.targetWidth * dialog.original.height / dialog.original.width))
        }
        SizeField {
            id: heightField
            caption: qsTr("Height (px)")
            onEdited: if (keepRatio.checked && dialog.targetHeight)
                widthField.text = Math.max(1, Math.round(dialog.targetHeight * dialog.original.width / dialog.original.height))
        }
    }
    CheckBox {
        id: keepRatio
        visible: dialog.custom
        checked: true
        text: qsTr("Maintain aspect ratio")
        onToggled: if (checked) widthField.edited()
    }
    Column {
        visible: dialog.custom
        width: parent.width
        Label12 { text: qsTr("Quality: %1%").arg(dialog.quality) }
        Slider {
            width: parent.width
            from: 40
            to: 100
            stepSize: 1
            value: dialog.quality
            Accessible.name: qsTr("Quality")
            onMoved: dialog.quality = value
        }
    }
}
