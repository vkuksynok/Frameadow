import QtQuick
import QtQuick.Controls
import Frameadow

Item {
    id: pane

    property bool open: false
    property real topMargin: 0
    readonly property var info: App.viewer.details
    signal closeRequested()

    // Hands the keyboard back to the page. The scroll view would otherwise keep it.
    function endTyping() {
        nameField.focus = false
        scrollView.focus = false
    }

    width: open ? 320 : 0
    visible: width > 0
    clip: true
    Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

    Rectangle {
        width: 320
        height: parent.height
        color: Theme.pane

        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

        Text {
            x: 16
            y: pane.topMargin + 10
            font.family: Theme.font
            font.pixelSize: 20
            color: Theme.text
            text: qsTr("File info")
        }
        BarButton {
            anchors { right: parent.right; top: parent.top; topMargin: pane.topMargin }
            glyph: "\uE711"
            glyphSize: 14
            text: qsTr("Close")
            onClicked: pane.closeRequested()
        }

        ScrollView {
            id: scrollView
            anchors { fill: parent; topMargin: pane.topMargin + 60 }
            contentWidth: availableWidth
            clip: true

            Column {
                x: 16
                width: 288
                spacing: 24

                component Entry: Row {
                    id: entry
                    property string glyph
                    property string first
                    property string second
                    property string third
                    spacing: 16
                    visible: first.length > 0
                    Icon { text: entry.glyph; width: 20 }
                    Column {
                        width: 252
                        spacing: 2
                        BodyText { width: parent.width; text: entry.first; wrapMode: Text.WrapAtWordBoundaryOrAnywhere }
                        Label12 { width: parent.width; text: entry.second; visible: text; wrapMode: Text.Wrap }
                        Label12 { width: parent.width; text: entry.third; visible: text; wrapMode: Text.Wrap }
                    }
                }

                Column {
                    width: parent.width
                    spacing: 6
                    Label12 { text: qsTr("File name") }
                    Row {
                        spacing: 6
                        TextField {
                            id: nameField
                            width: 288 - suffix.width - 6
                            font.family: Theme.font
                            font.pixelSize: 14
                            selectByMouse: true
                            Accessible.name: qsTr("File name")
                            text: pane.info.baseName ?? ""
                            function showName() { text = Qt.binding(() => pane.info.baseName ?? "") }
                            onAccepted: {
                                App.viewer.rename(text)
                                pane.endTyping()
                            }
                            onActiveFocusChanged: if (!activeFocus) showName()
                            Keys.onEscapePressed: pane.endTyping()
                            // These would zoom or leave the photo whose name is being typed.
                            Keys.onPressed: event => event.accepted = [Qt.Key_Up, Qt.Key_Down, Qt.Key_PageUp, Qt.Key_PageDown].includes(event.key)
                            Connections {
                                target: App.viewer
                                // What was typed belongs to the previous photo.
                                function onCurrentChanged() {
                                    pane.endTyping()
                                    nameField.showName()
                                }
                            }
                        }
                        BodyText {
                            id: suffix
                            anchors.verticalCenter: parent.verticalCenter
                            text: pane.info.suffix ? "." + pane.info.suffix : ""
                        }
                    }
                }
                Entry {
                    glyph: "\uE787"
                    first: pane.info.date ?? ""
                    second: pane.info.time ?? ""
                }
                Entry {
                    glyph: App.viewer.video ? "\uE714" : "\uEB9F"
                    first: pane.info.dimensions || pane.info.duration || pane.info.fileSize || ""
                    second: [pane.info.megapixels, pane.info.duration, pane.info.frameRate, pane.info.fileSize]
                        .filter(text => text && text !== first).join("   ")
                    third: pane.info.codecs ?? ""
                }
                Entry {
                    glyph: "\uE722"
                    first: pane.info.camera || pane.info.exposure || ""
                    second: pane.info.camera ? pane.info.exposure ?? "" : ""
                }
                Column {
                    spacing: 6
                    Entry {
                        glyph: "\uE707"
                        first: pane.info.location ?? ""
                    }
                    Link {
                        x: 36
                        visible: !!pane.info.location
                        text: qsTr("Show on map")
                        onClicked: App.openInMaps(pane.info.location)
                    }
                }
                Column {
                    spacing: 6
                    Entry {
                        glyph: "\uE838"
                        first: (pane.info.folder ?? "").replace(/\\/g, "\\\u200b")
                    }
                    Link {
                        x: 36
                        text: qsTr("Open folder")
                        onClicked: App.showInFolder(App.viewer.path)
                    }
                }
            }
        }
    }
}
