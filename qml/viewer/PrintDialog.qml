import QtQuick
import QtQuick.Controls
import Frameadow

ContentDialog {
    id: dialog

    property string path
    property size photo: Qt.size(1, 1)
    property var printers: []
    property var papers: []
    readonly property string printer: printers[printerBox.currentIndex] ?? ""
    readonly property int paper: papers[paperBox.currentIndex]?.id ?? -1
    readonly property bool landscape: orientationBox.currentIndex === 1
    readonly property bool fill: fitBox.currentIndex === 1
    readonly property var page: visible && printer && paper >= 0 ? App.printing.page(printer, paper, landscape) : ({})

    function openFor(file, size) {
        path = file
        photo = size
        printers = App.printing.printers()
        printerBox.currentIndex = Math.max(0, printers.indexOf(App.printing.defaultPrinter()))
        orientationBox.currentIndex = size.width > size.height ? 1 : 0
        copiesBox.value = 1
        refreshPapers()
        open()
    }
    function refreshPapers() {
        papers = printer ? App.printing.paperSizes(printer) : []
        const wanted = printer ? App.printing.defaultPaperSize(printer) : -1
        paperBox.currentIndex = Math.max(0, papers.findIndex(entry => entry.id === wanted))
    }

    contentWidth_: 660
    title: qsTr("Print")
    primaryText: qsTr("Print")
    primaryEnabled: printer.length > 0 && paper >= 0
    onAccepted: App.printing.print(path, { printer, paper, landscape, copies: copiesBox.value, fill })

    Row {
        width: parent.width
        spacing: 24

        Column {
            width: 240
            spacing: 14

            component Field: Column {
                property alias caption: captionText.text
                width: 240
                spacing: 4
                Label12 { id: captionText }
            }
            Field {
                caption: qsTr("Printer")
                ComboBox {
                    id: printerBox
                    width: parent.width
                    model: dialog.printers
                    popup.popupType: Popup.Item
                    onActivated: dialog.refreshPapers()
                }
            }
            Field {
                caption: qsTr("Orientation")
                ComboBox {
                    id: orientationBox
                    width: parent.width
                    model: [qsTr("Portrait"), qsTr("Landscape")]
                    popup.popupType: Popup.Item
                }
            }
            Field {
                caption: qsTr("Copies")
                SpinBox { id: copiesBox; from: 1; to: 99; editable: true; width: parent.width }
            }
            Field {
                caption: qsTr("Paper size")
                ComboBox {
                    id: paperBox
                    width: parent.width
                    model: dialog.papers
                    textRole: "name"
                    popup.popupType: Popup.Item
                }
            }
            Field {
                caption: qsTr("Fit")
                ComboBox {
                    id: fitBox
                    width: parent.width
                    model: [qsTr("Shrink to fit"), qsTr("Fill page")]
                    popup.popupType: Popup.Item
                }
            }
            BodyText {
                width: parent.width
                visible: dialog.printers.length === 0
                wrapMode: Text.Wrap
                text: qsTr("No printers are installed.")
            }
        }

        Rectangle {
            width: parent.width - 264
            height: 380
            color: Theme.dark ? "#101010" : "#e6e6e6"

            Rectangle {
                id: sheet
                readonly property real pageWidth: dialog.page.width ?? 595
                readonly property real pageHeight: dialog.page.height ?? 842
                readonly property real factor: Math.min((parent.width - 32) / pageWidth, (parent.height - 32) / pageHeight)
                anchors.centerIn: parent
                width: pageWidth * factor
                height: pageHeight * factor
                color: "white"

                Item {
                    x: (dialog.page.x ?? 0) * sheet.factor
                    y: (dialog.page.y ?? 0) * sheet.factor
                    width: (dialog.page.printableWidth ?? sheet.pageWidth) * sheet.factor
                    height: (dialog.page.printableHeight ?? sheet.pageHeight) * sheet.factor
                    clip: true

                    PhotoView {
                        readonly property real scaling: (dialog.fill ? Math.max : Math.min)(
                            parent.width / dialog.photo.width, parent.height / dialog.photo.height)
                        anchors.centerIn: parent
                        width: dialog.photo.width * scaling
                        height: dialog.photo.height * scaling
                        enabled: false
                        enlargeSmall: true
                        source: dialog.visible ? dialog.path : ""
                    }
                }
            }
        }
    }
}
