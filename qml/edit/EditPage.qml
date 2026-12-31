import QtQuick
import QtQuick.Controls
import Frameadow

FocusScope {
    id: page

    readonly property bool drawing: App.edit.mode === EditController.Draw
    readonly property bool dirty: drawing ? !draw.ink.empty : App.edit.modified
    property bool leavingProgram: false
    signal closed(bool thenQuit)

    // Asks first when something would be lost.
    function requestClose(thenQuit) {
        if (App.edit.saving)
            return
        leavingProgram = thenQuit === true
        if (dirty)
            discardDialog.open()
        else
            closed(leavingProgram)
    }
    function save(asCopy) {
        if (drawing)
            App.edit.saveDrawing(draw.ink, asCopy)
        else
            App.edit.save(asCopy)
    }
    function undo() { drawing ? draw.ink.undo() : App.edit.undo() }
    function redo() { drawing ? draw.ink.redo() : App.edit.redo() }

    Rectangle {
        anchors.fill: parent
        color: Theme.canvas
    }

    Item {
        id: header
        y: page.Window.visibility === Window.FullScreen ? 0 : Theme.titleBarHeight
        width: parent.width
        height: Theme.barHeight

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 4
            BarButton {
                glyph: "\uE7A7"
                text: qsTr("Undo")
                shortcutText: "Ctrl+Z"
                enabled: page.drawing ? draw.ink.canUndo : App.edit.canUndo
                onClicked: page.undo()
            }
            BarButton {
                glyph: "\uE7A6"
                text: qsTr("Redo")
                shortcutText: "Ctrl+Y"
                enabled: page.drawing ? draw.ink.canRedo : App.edit.canRedo
                onClicked: page.redo()
            }
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !page.drawing

            component Tab: AbstractButton {
                id: tab
                property int mode
                property string glyph
                readonly property bool current: App.edit.mode === mode
                implicitWidth: tabRow.implicitWidth + 32
                implicitHeight: Theme.barHeight
                onClicked: App.edit.mode = mode
                Accessible.name: text
                contentItem: Item {
                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 8
                        Icon { text: tab.glyph; anchors.verticalCenter: parent.verticalCenter }
                        BodyText {
                            text: tab.text
                            font.weight: tab.current ? Font.DemiBold : Font.Normal
                            visible: page.width > 860
                        }
                    }
                }
                background: Rectangle {
                    color: tab.down ? Theme.pressed : tab.hovered ? Theme.hover : "transparent"
                    Rectangle {
                        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; margins: 12; bottomMargin: 4 }
                        height: 2
                        color: Theme.accent
                        visible: tab.current
                    }
                    FocusFrame { visible: tab.visualFocus }
                }
            }
            Tab { mode: EditController.Crop; glyph: "\uE7A8"; text: qsTr("Crop & rotate") }
            Tab { mode: EditController.Filters; glyph: "\uE91B"; text: qsTr("Filters") }
            Tab { mode: EditController.Adjust; glyph: "\uE706"; text: qsTr("Adjustments") }
        }
        DrawTools {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.drawing
            ink: draw.ink
        }
    }

    Item {
        id: stage
        anchors { left: parent.left; right: panel.left; top: header.bottom; bottom: footer.top }

        CropStage {
            anchors.fill: parent
            visible: App.edit.mode === EditController.Crop
        }
        ResultStage {
            id: result
            anchors.fill: parent
            visible: App.edit.mode === EditController.Filters || App.edit.mode === EditController.Adjust
            retouching: visible && App.edit.mode === EditController.Adjust ? adjustPanel.retouching : ""
        }
        DrawStage {
            id: draw
            anchors.fill: parent
            visible: page.drawing
        }
        BusyIndicator {
            anchors.centerIn: parent
            running: App.edit.loading
        }
    }

    Rectangle {
        id: panel
        anchors { right: parent.right; top: header.bottom; bottom: footer.top }
        width: page.drawing ? 0 : 320
        visible: width > 0
        color: Theme.pane
        clip: true

        CropPanel {
            anchors.fill: parent
            visible: App.edit.mode === EditController.Crop
        }
        FiltersPanel {
            anchors.fill: parent
            visible: App.edit.mode === EditController.Filters
        }
        AdjustPanel {
            id: adjustPanel
            anchors.fill: parent
            visible: App.edit.mode === EditController.Adjust
        }
    }

    Rectangle {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 56
        color: Theme.pane

        Button {
            anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
            text: page.drawing ? qsTr("Clear all ink") : qsTr("Undo all")
            enabled: page.dirty && !App.edit.saving
            onClicked: page.drawing ? draw.ink.clear() : App.edit.reset()
        }
        Row {
            anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 8

            BusyIndicator {
                width: 32
                height: 32
                running: App.edit.saving
            }
            Row {
                spacing: 1
                AccentButton {
                    text: qsTr("Save a copy")
                    enabled: page.dirty && !App.edit.saving
                    onClicked: page.save(true)
                }
                AccentButton {
                    id: saveMore
                    width: 32
                    enabled: page.dirty && !App.edit.saving && App.edit.overwritable
                    Accessible.name: qsTr("More save options")
                    onClicked: saveMenu.popup(saveMore, saveMore.width - saveMenu.implicitWidth, -saveMenu.implicitHeight - 4)
                    contentItem: Icon {
                        text: "\uE70E"
                        color: saveMore.enabled ? "#ffffff" : Theme.text
                        font.pixelSize: 10
                        opacity: saveMore.enabled ? 1 : 0.3
                    }
                }
            }
            Button {
                text: qsTr("Cancel")
                enabled: !App.edit.saving
                onClicked: page.requestClose()
            }
        }
    }

    FlyoutMenu {
        id: saveMenu
        FlyoutItem {
            glyph: "\uEA35"
            text: qsTr("Save a copy")
            shortcutText: "Ctrl+S"
            onTriggered: page.save(true)
        }
        FlyoutItem {
            glyph: "\uE74E"
            text: qsTr("Save (replace the original)")
            onTriggered: page.save(false)
        }
    }
    ContentDialog {
        id: discardDialog
        title: qsTr("Discard changes?")
        primaryText: qsTr("Discard")
        onAccepted: page.closed(page.leavingProgram)
        BodyText {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("Your edits to this photo haven't been saved.")
        }
    }
    Connections {
        target: App.edit
        function onFailed(message) {
            if (!App.edit.pictureSize.width)
                page.closed(false)
        }
    }

    Keys.onEscapePressed: requestClose()
    Shortcut { sequences: [StandardKey.Undo]; onActivated: page.undo() }
    Shortcut { sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; onActivated: page.redo() }
    Shortcut { sequence: "Ctrl+S"; enabled: page.dirty && !App.edit.saving; onActivated: page.save(true) }
}
