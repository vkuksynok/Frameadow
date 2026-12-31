import QtQuick
import QtQuick.Controls
import Frameadow

FocusScope {
    id: grid

    required property PhotoGridModel model
    property bool selecting: false
    property var folders: []
    property string cursor // photo with the keyboard focus
    property bool keyboard: false
    readonly property real margin: 24
    readonly property real timelineWidth: 56
    readonly property real rowWidth: Math.max(0, width - margin - timelineWidth)
    signal opened(string path)
    signal folderOpened(var folder)

    function toTop() { flick.contentY = 0 }
    function scrollTo(y) {
        flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
    }
    function reveal(path) {
        const row = model.rowOf(path)
        if (row < 0)
            return
        const top = model.rowY(row) + rows.y, bottom = model.rowY(row + 1) + rows.y
        if (top < flick.contentY)
            scrollTo(top - 8)
        else if (bottom > flick.contentY + flick.height)
            scrollTo(bottom - flick.height + 8)
        cursor = path
    }

    // Keep the same photos on screen when the layout changes or photos are added above them.
    property var anchor: ({})
    property int placedRevision: -1
    Component.onCompleted: placedRevision = model.revision
    function keepPlace() {
        const y = flick.contentY > 0 ? model.positionOf(anchor) : -1
        const wanted = Math.max(0, Math.min(y >= 0 ? y + rows.y : flick.contentY, rows.y + model.totalHeight + 24 - flick.height))
        if (Math.abs(wanted - flick.contentY) > 0.5) {
            placedRevision = -1 // this is no scrolling: the anchor stays the same
            gliding.enabled = false
            flick.contentY = wanted
        }
        placedRevision = model.revision
    }
    Connections {
        target: grid.model
        function onLayoutChanged() {
            grid.keepPlace() // before the next frame is drawn
            Qt.callLater(grid.keepPlace) // when the bindings have followed
        }
        function onScopeChanged() { grid.cursor = "" }
        function onQueryChanged() { grid.toTop() }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: rows.y + grid.model.totalHeight + 24
        boundsBehavior: Flickable.StopAtBounds
        interactive: false // mouse users scroll with the wheel; dragging is left to touch
        clip: true
        onContentYChanged: if (grid.placedRevision === grid.model.revision) grid.anchor = grid.model.anchorAt(contentY - rows.y)

        Behavior on contentY {
            id: gliding
            enabled: false
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        Flow {
            id: folderFlow
            x: grid.margin
            width: grid.rowWidth
            spacing: 12
            bottomPadding: grid.folders.length > 0 ? 24 : 0
            Repeater {
                model: grid.folders
                delegate: CoverTile {
                    required property var modelData
                    title: modelData.name
                    subtitle: Words.count(modelData.count, modelData.videos)
                    covers: modelData.covers
                    glyph: "\uE8B7"
                    onClicked: grid.folderOpened(modelData)
                }
            }
        }

        Item {
            id: rows
            x: grid.margin
            y: folderFlow.height
            width: grid.rowWidth

            readonly property int pool: Math.ceil(grid.height / 80) + 6
            readonly property int firstRow: {
                grid.model.revision
                return Math.max(0, grid.model.rowAt(flick.contentY - y) - 2)
            }

            // Each delegate is reused for every pool-th row, so scrolling by one row refreshes only one.
            Repeater {
                model: rows.pool
                delegate: Item {
                    id: line
                    required property int index
                    readonly property int row: {
                        const n = rows.pool
                        return rows.firstRow + (((index - rows.firstRow) % n) + n) % n
                    }
                    readonly property var entry: {
                        grid.model.revision
                        return row < grid.model.rowCount ? grid.model.row(row) : null
                    }
                    visible: entry !== null
                    y: entry ? grid.model.rowY(row) : 0
                    width: rows.width
                    height: entry?.height ?? 0

                    Row {
                        visible: line.entry?.header ?? false
                        anchors { bottom: parent.bottom; bottomMargin: 10 }
                        spacing: 10
                        Text {
                            text: line.entry?.title ?? ""
                            font.family: Theme.font
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                        Link {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: grid.selecting || headerHover.hovered
                            text: {
                                grid.model.selectionRevision
                                return line.entry?.header && grid.model.isGroupSelected(line.row) ? qsTr("Clear") : qsTr("Select all")
                            }
                            onClicked: grid.model.toggleGroup(line.row)
                        }
                    }
                    HoverHandler { id: headerHover }

                    Repeater {
                        model: line.entry?.items ?? []
                        delegate: PhotoTile {
                            required property var modelData
                            x: modelData.x
                            width: modelData.width
                            height: line.height
                            path: modelData.path
                            url: modelData.url
                            favorite: modelData.favorite
                            video: modelData.video
                            duration: modelData.duration
                            Accessible.name: modelData.name
                            selecting: grid.selecting
                            selected: {
                                grid.model.selectionRevision
                                return grid.model.isSelected(modelData.path)
                            }
                            focused: grid.keyboard && grid.activeFocus && grid.cursor === modelData.path
                            onOpened: grid.opened(path)
                            onToggled: extend => {
                                grid.forceActiveFocus()
                                extend ? grid.model.selectTo(path) : grid.model.toggle(path)
                            }
                            onMenuRequested: tileMenu.showFor(this, path)
                        }
                    }
                }
            }
        }
    }
    TapHandler { onPressedChanged: if (pressed) grid.forceActiveFocus() }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        property int turned: 0
        onWheel: event => {
            if (event.modifiers & Qt.ControlModifier) {
                turned += event.angleDelta.y
                if (Math.abs(turned) >= 120) {
                    App.settings.tileSize = Math.max(0, Math.min(2, App.settings.tileSize + (turned > 0 ? 1 : -1)))
                    turned = 0
                }
                return
            }
            const precise = event.pixelDelta.y !== 0
            const base = gliding.enabled && scrollAnimationGuard.running ? grid.scrollTarget : flick.contentY
            grid.scrollTarget = Math.max(0, Math.min(base - (precise ? event.pixelDelta.y : event.angleDelta.y * 1.2),
                                                     flick.contentHeight - flick.height))
            gliding.enabled = !precise
            scrollAnimationGuard.restart()
            flick.contentY = grid.scrollTarget
        }
    }
    property real scrollTarget: 0
    Timer {
        id: scrollAnimationGuard
        interval: 220
        onTriggered: gliding.enabled = false
    }
    DragHandler { // touch scrolling
        id: touch
        acceptedDevices: PointerDevice.TouchScreen
        target: null
        xAxis.enabled: false
        property real start: 0
        onActiveChanged: active ? start = flick.contentY : flick.flick(0, centroid.velocity.y)
        onTranslationChanged: grid.scrollTo(start - translation.y)
    }

    TimelineBar {
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        width: grid.timelineWidth
        flickable: flick
        entries: grid.model.timeline
        offset: rows.y
        currentTitle: {
            grid.model.revision
            return grid.model.titleAt(flick.contentY - rows.y)
        }
    }

    FlyoutMenu {
        id: tileMenu
        property string path
        readonly property bool favorite: visible && App.library.isFavorite(path)
        function showFor(item, photo) {
            path = photo
            popup()
        }
        FlyoutItem { glyph: "\uEB9F"; text: qsTr("Open"); onTriggered: grid.opened(tileMenu.path) }
        FlyoutItem { glyph: "\uE73A"; text: qsTr("Select"); onTriggered: grid.model.toggle(tileMenu.path) }
        FlyoutItem {
            glyph: tileMenu.favorite ? "\uEB52" : "\uEB51"
            text: tileMenu.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            onTriggered: App.library.setFavorite([tileMenu.path], !App.library.isFavorite(tileMenu.path))
        }
        FlyoutSeparator {}
        FlyoutItem { glyph: "\uE8C8"; text: qsTr("Copy"); onTriggered: App.copy([tileMenu.path]) }
        FlyoutItem { glyph: "\uE72D"; text: qsTr("Share"); onTriggered: App.share([tileMenu.path]) }
        FlyoutItem { glyph: "\uE7AC"; text: qsTr("Open with"); onTriggered: App.openWith(tileMenu.path) }
        FlyoutItem { glyph: "\uE838"; text: qsTr("Open folder"); onTriggered: App.showInFolder(tileMenu.path) }
        FlyoutSeparator {}
        FlyoutItem {
            glyph: "\uE74D"
            text: qsTr("Delete")
            onTriggered: {
                if (App.settings.confirmDelete)
                    deleteDialog.open()
                else
                    App.deleteFiles([tileMenu.path])
            }
        }
    }
    ContentDialog {
        id: deleteDialog
        title: qsTr("Delete this file?")
        primaryText: qsTr("Delete")
        onAccepted: App.deleteFiles([tileMenu.path])
        BodyText {
            width: parent.width
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            text: qsTr("\"%1\" will be moved to the Recycle Bin.").arg(tileMenu.path.split("/").pop())
        }
    }

    Keys.onPressed: event => {
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
        case Qt.Key_Up:
        case Qt.Key_Down: {
            const next = model.neighbor(cursor, event.key)
            keyboard = true
            if (next)
                reveal(next)
            break
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (model.rowOf(cursor) >= 0)
                opened(cursor)
            break
        case Qt.Key_Space:
            if (model.rowOf(cursor) >= 0)
                model.toggle(cursor)
            break
        case Qt.Key_PageDown: scrollTo(flick.contentY + height * 0.9); break
        case Qt.Key_PageUp: scrollTo(flick.contentY - height * 0.9); break
        case Qt.Key_Home: scrollTo(0); break
        case Qt.Key_End: scrollTo(flick.contentHeight); break
        default: event.accepted = false
        }
    }
}
