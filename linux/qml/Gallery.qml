// As fotos e videos do app, em tela cheia: deslizar passa, dois toques ou
// pinca ampliam. Videos abrem no reprodutor do sistema.
import QtQuick
import Omacam

Rectangle {
    id: gallery
    property var files: []
    visible: false
    color: "black"

    function open() {
        files = controller.media()
        if (files.length === 0) return
        pages.currentIndex = 0
        pages.positionViewAtBeginning()
        visible = true
    }
    function close() { visible = false; files = [] }
    Shortcut { sequences: ["Escape", "Back"]; enabled: gallery.visible; onActivated: gallery.close() }

    MouseArea { anchors.fill: parent } // nada passa para a camera

    ListView {
        id: pages
        anchors.fill: parent
        orientation: ListView.Horizontal
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        highlightMoveDuration: 0
        cacheBuffer: 0 // uma foto de 12 MP por vez na memoria
        model: gallery.files
        delegate: Item {
            id: page
            required property string modelData
            readonly property bool video: modelData.endsWith(".mp4")
            width: pages.width; height: pages.height
            clip: true
            Flickable {
                id: flick
                anchors.fill: parent
                contentWidth: width * zoom; contentHeight: height * zoom
                property real zoom: 1
                interactive: zoom > 1
                boundsBehavior: Flickable.StopAtBounds
                function zoomTo(z, x, y) {
                    const k = Math.max(1, Math.min(5, z)), r = k / zoom
                    const cx = (contentX + x) * r - x, cy = (contentY + y) * r - y
                    zoom = k
                    contentX = Math.max(0, Math.min(contentWidth - width, cx))
                    contentY = Math.max(0, Math.min(contentHeight - height, cy))
                }
                Image {
                    id: picture
                    width: flick.contentWidth; height: flick.contentHeight
                    visible: !page.video
                    source: page.video ? "" : "file://" + page.modelData.split("/").map(encodeURIComponent).join("/")
                    sourceSize: Qt.size(2400, 2400)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    autoTransform: true
                    cache: false
                }
            }
            PinchHandler {
                enabled: !page.video
                target: null
                property real from: 1
                onActiveChanged: if (active) from = flick.zoom
                onActiveScaleChanged: if (active) flick.zoomTo(from * activeScale, centroid.position.x, centroid.position.y)
            }
            TapHandler {
                onDoubleTapped: point => { if (!page.video) flick.zoomTo(flick.zoom > 1 ? 1 : 2.5, point.position.x, point.position.y) }
                onSingleTapped: if (page.video) controller.openFile(page.modelData)
            }
            Text {
                anchors.centerIn: parent
                visible: page.video || picture.status !== Image.Ready
                text: page.video ? "▶  Abrir vídeo" : picture.status === Image.Error ? "Não consegui abrir a foto" : "…"
                color: "white"; font.family: Theme.font; font.pixelSize: 16
            }
        }
    }

    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 48; color: "#8c000000"
        Text {
            anchors.centerIn: parent
            text: gallery.files.length ? (pages.currentIndex + 1) + " de " + gallery.files.length : ""
            color: "white"; font.family: Theme.font; font.pixelSize: 13
        }
        Item {
            width: 72; height: parent.height
            Text { anchors.centerIn: parent; text: "‹"; color: "white"; font.pixelSize: 32 }
            MouseArea { anchors.fill: parent; onClicked: gallery.close() }
        }
    }
}
