import QtQuick
import QtQuick.Controls
import Frameadow

ScrollView {
    id: page

    readonly property Settings settings: App.settings

    contentWidth: availableWidth
    clip: true

    component Heading: Text {
        font.family: Theme.font
        font.pixelSize: 20
        color: Theme.text
        topPadding: 16
    }
    component Choice: RadioButton {
        font.family: Theme.font
        font.pixelSize: 14
        height: 34
    }
    component Toggle: Column {
        property alias caption: captionText.text
        property alias checked: toggle.checked
        signal toggled(bool on)
        spacing: 2
        BodyText { id: captionText }
        Switch {
            id: toggle
            text: checked ? qsTr("On") : qsTr("Off")
            Accessible.name: captionText.text
            onToggled: parent.toggled(checked)
        }
    }

    Column {
        x: 24
        topPadding: 14
        bottomPadding: 48
        width: Math.min(page.availableWidth - 48, 640)
        spacing: 12

        Text {
            text: qsTr("Settings")
            font.family: Theme.font
            font.pixelSize: 24
            font.weight: Font.Light
            color: Theme.text
        }

        Heading { text: qsTr("Sources") }
        Label12 { text: qsTr("Photos and videos from these folders appear in the collection."); font.pixelSize: 14 }
        Repeater {
            model: App.library.sources
            delegate: Rectangle {
                id: source
                required property string modelData
                width: parent.width
                height: 48
                color: Theme.pane
                Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "\uE8B7" }
                BodyText {
                    x: 44
                    width: parent.width - 100
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideMiddle
                    text: source.modelData.replace(/\//g, "\\")
                }
                BarButton {
                    anchors.right: parent.right
                    glyph: "\uE711"
                    glyphSize: 12
                    text: qsTr("Remove folder")
                    onClicked: App.library.removeSource(source.modelData)
                }
            }
        }
        Button {
            text: qsTr("Add a folder")
            onClicked: {
                const folder = App.pickFolder()
                if (folder)
                    App.library.addSource(folder)
            }
        }

        Heading { text: qsTr("Viewing and editing") }
        Column {
            BodyText { text: qsTr("Mouse wheel") }
            Choice {
                text: qsTr("View next or previous item")
                checked: !page.settings.wheelZooms
                onClicked: page.settings.wheelZooms = false
            }
            Choice {
                text: qsTr("Zoom in and out")
                checked: page.settings.wheelZooms
                onClicked: page.settings.wheelZooms = true
            }
        }
        Toggle {
            caption: qsTr("Zoom small pictures to fit the window")
            checked: page.settings.enlargeSmall
            onToggled: on => page.settings.enlargeSmall = on
        }
        Toggle {
            caption: qsTr("Show delete confirmation dialog")
            checked: page.settings.confirmDelete
            onToggled: on => page.settings.confirmDelete = on
        }
        Toggle {
            caption: qsTr("Decode videos on the graphics card (after a restart)")
            checked: page.settings.videoHardware
            onToggled: on => page.settings.videoHardware = on
        }
        Column {
            spacing: 6
            BodyText { text: qsTr("Seconds per slide in a slideshow") }
            SpinBox {
                from: 2
                to: 60
                editable: true
                value: page.settings.slideshowSeconds
                onValueModified: page.settings.slideshowSeconds = value
            }
        }

        Heading { text: qsTr("Mode") }
        Column {
            Repeater {
                model: [
                    { key: "light", name: qsTr("Light") },
                    { key: "dark", name: qsTr("Dark") },
                    { key: "system", name: qsTr("Use my system setting") }
                ]
                delegate: Choice {
                    required property var modelData
                    text: modelData.name
                    checked: page.settings.theme === modelData.key
                    onClicked: page.settings.theme = modelData.key
                }
            }
        }

        Heading { text: qsTr("Language") }
        Column {
            Repeater {
                model: [{ key: "system", name: qsTr("Use my system setting") }].concat(App.languages)
                delegate: Choice {
                    required property var modelData
                    text: modelData.name
                    checked: page.settings.language === modelData.key
                    onClicked: page.settings.language = modelData.key
                }
            }
        }

        Heading { text: qsTr("Default app") }
        BodyText {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("Adds this app to the list Windows offers for opening pictures and videos, then opens the Windows settings where you can choose it.")
        }
        Button {
            text: qsTr("Open pictures and videos with this app")
            onClicked: App.registerFileTypes()
        }

        Heading { text: qsTr("About") }
        BodyText { text: "Frameadow " + App.version }
        BodyText { text: qsTr("Author: %1").arg("Volodymyr Kuksynok") }
        Link {
            text: qsTr("Open-source licenses")
            onClicked: App.showLicenses()
        }
    }
}
