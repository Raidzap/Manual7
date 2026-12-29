// O quadrado amarelo do toque para focar, com o sol da exposicao ao lado.
import QtQuick
import Omacam

Item {
    id: square
    property bool sun: true
    readonly property bool locked: tapFocus.state === "locked" && !manual.active
    readonly property real level: manual.values.ev === undefined ? 0.5 : manual.values.ev / 12
    width: 78; height: 78
    visible: opacity > 0
    opacity: tapFocus.state === "idle" ? 0 : dim ? 0.55 : 1
    property bool dim: false
    Behavior on opacity { NumberAnimation { duration: 200 } }

    function showAt(x, y) {
        square.x = x - width / 2; square.y = y - height / 2
        dim = false; shrink.restart(); fade.restart()
    }
    function wake() { dim = false; fade.restart() }
    Timer { id: fade; interval: 2500; onTriggered: square.dim = true }
    NumberAnimation { id: shrink; target: square; property: "scale"; from: 1.6; to: 1; duration: 220; easing.type: Easing.OutQuad }

    Rectangle {
        id: box
        anchors.fill: parent; color: "transparent"; border.color: "#ffd60a"; border.width: 1.5
        SequentialAnimation on opacity {
            running: tapFocus.state === "searching"; loops: Animation.Infinite
            onRunningChanged: if (!running) box.opacity = 1
            NumberAnimation { to: 0.4; duration: 180 }
            NumberAnimation { to: 1; duration: 180 }
        }
        Rectangle { width: 1.5; height: 6; color: "#ffd60a"; anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.top }
        Rectangle { width: 1.5; height: 6; color: "#ffd60a"; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom }
        Rectangle { width: 6; height: 1.5; color: "#ffd60a"; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left }
        Rectangle { width: 6; height: 1.5; color: "#ffd60a"; anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right }
    }
    Item {
        visible: square.sun && !manual.active && !square.locked && manual.values.ev !== undefined
        x: square.x + square.width + 34 > square.parent.width ? -26 : square.width + 10
        width: 16; height: 110; anchors.verticalCenter: parent.verticalCenter
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 1; height: parent.height; color: "#99ffd60a" }
        Rectangle { y: (1 - square.level) * (parent.height - height); width: 16; height: 16; radius: 8; color: "#ffd60a"; border.color: "#66000000"; border.width: 1 }
    }
    Rectangle {
        visible: square.locked
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.top; bottomMargin: 8 }
        width: lockText.implicitWidth + 12; height: 22; radius: 4; color: "#ffd60a"
        Text { id: lockText; anchors.centerIn: parent; text: "AE/AF LOCK"; color: "black"; font.family: Theme.font; font.pixelSize: 11; font.bold: true }
    }
}
