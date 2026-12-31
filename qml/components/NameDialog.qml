import QtQuick
import QtQuick.Controls
import Frameadow

ContentDialog {
    id: dialog

    property string initialName
    signal named(string name)

    primaryEnabled: field.text.trim().length > 0
    onAboutToShow: field.text = initialName
    onOpened: {
        field.forceActiveFocus()
        field.selectAll()
    }
    onAccepted: named(field.text.trim())

    TextField {
        id: field
        width: parent.width
        font.family: Theme.font
        font.pixelSize: 14
        maximumLength: 120
        selectByMouse: true
        placeholderText: qsTr("Name")
        onAccepted: dialog.accept()
    }
}
