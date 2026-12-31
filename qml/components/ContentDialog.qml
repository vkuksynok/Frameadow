import QtQuick
import QtQuick.Controls
import Frameadow

Popup {
    id: dialog

    property string title
    property string primaryText
    property string secondaryText: qsTr("Cancel")
    property bool primaryEnabled: true
    property bool closesOnAccept: true
    property bool cautious: false // Enter cancels, for what can't be undone
    property real contentWidth_: 392
    default property alias body: bodyArea.data
    signal accepted()
    signal rejected()

    function accept() {
        if (!primaryEnabled)
            return
        if (closesOnAccept)
            close()
        accepted()
    }
    function reject() {
        close()
        rejected()
    }

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(contentWidth_ + 48, parent ? parent.width - 32 : 440)
    padding: 24
    topPadding: 18
    popupType: Popup.Item
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    function focusDefault() {
        (cautious || primaryText.length === 0 ? secondaryButton : primaryButton).forceActiveFocus()
    }
    onAboutToShow: focusDefault()
    // A dialog that was still closing has given the keyboard back to the page meanwhile.
    onOpened: if (!activeFocus) focusDefault()

    background: Rectangle {
        color: Theme.dark ? "#1f1f1f" : "#ffffff"
        border.color: Theme.accent
    }
    Overlay.modal: Rectangle {
        color: Theme.dark ? "#99000000" : "#99ffffff"
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
        NumberAnimation { property: "scale"; from: 1.04; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast }
    }

    contentItem: Column {
        spacing: 12

        Text {
            id: heading
            width: parent.width
            text: dialog.title
            textFormat: Text.PlainText
            font.family: Theme.font
            font.pixelSize: 20
            color: Theme.text
            wrapMode: Text.Wrap
        }
        Flickable { // in a low window the buttons stay in sight and the rest can be scrolled
            id: scroller
            readonly property real room: (dialog.parent?.height ?? 0) - 16 - dialog.topPadding - dialog.bottomPadding
                                         - heading.height - buttons.height - 4 - 3 * parent.spacing
            readonly property bool needed: bodyArea.height > height + 1
            readonly property Item focused: dialog.opened ? Window.activeFocusItem : null
            onFocusedChanged: {
                let item = focused
                while (item && item !== bodyArea)
                    item = item.parent
                if (!item || !needed)
                    return
                const top = focused.mapToItem(bodyArea, 0, 0).y
                contentY = Math.max(top + focused.height + 8 - height, Math.min(top - 8, contentY))
                returnToBounds()
            }
            width: parent.width + 16 // the scroll bar lies in the margin
            height: Math.min(bodyArea.height, Math.max(48, room))
            contentHeight: bodyArea.height
            interactive: needed
            boundsBehavior: Flickable.StopAtBounds
            clip: needed
            ScrollBar.vertical: ScrollBar {
                policy: scroller.needed ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

            Column {
                id: bodyArea
                width: scroller.width - 16
                spacing: 12
            }
        }
        Item { width: 1; height: 4 }
        Row {
            id: buttons
            width: parent.width
            spacing: 4

            AccentButton {
                id: primaryButton
                width: (parent.width - 4) / 2
                text: dialog.primaryText
                enabled: dialog.primaryEnabled
                visible: dialog.primaryText.length > 0
                onClicked: dialog.accept()
                Keys.onReturnPressed: clicked()
            }
            Button {
                id: secondaryButton
                width: dialog.primaryText.length > 0 ? (parent.width - 4) / 2 : parent.width
                text: dialog.secondaryText
                onClicked: dialog.reject()
                Keys.onReturnPressed: clicked()
            }
        }
    }
}
