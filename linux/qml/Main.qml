// The camera window (expose.pen, page "Camera"): the live picture fills it;
// a dark see-through strip along the bottom holds the last photo, the
// shutter and the switch between the front and back cameras; a round 1x/2x
// toggle floats above the shutter where there is a telephoto. No text but a
// brief toast when something fails, and "No camera found" without one.
import QtQuick
import QtQuick.Shapes
import Omacam

Window {
    id: window
    // The whole screen to start with (the compositor maximizes it anyway).
    width: Screen.width > 0 ? Screen.width : 414
    height: Screen.height > 0 ? Screen.height : 872
    // Sem moldura: o labwc nao desenha a barra de titulo.
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Maximized
    color: "black"
    title: "Manual7"

    // The strip's own height, and the home indicator's strip below it on
    // phones with rounded screens (taller than 2:1, as the iPhone XR).
    readonly property int stripHeight: 154
    readonly property int homeInset: height / Math.max(1, width) > 2 ? 20 : 0
    readonly property color scrim: "#8c000000"

    FrameItem {
        id: frame
        anchors.fill: parent
        visible: controller.available && !controller.demo
        peaking: m7.showPeaking ? m7.threshold : -1
        transform: Scale {
            origin.x: frame.width / 2
            xScale: controller.mirrored ? -1 : 1
        }
        // Tocar foca no objeto; arrastar muda o brilho; segurar trava.
        MouseArea {
            id: tapArea
            anchors.fill: parent
            property point start
            property bool moved: false
            property bool held: false
            function go(x, y, lock) {
                if (!controller.busy && tapFocus.focusAt(x, y, lock)) {
                    const p = mapToItem(window.contentItem, x, y)
                    focusSquare.showAt(p.x, p.y)
                }
            }
            onPressed: mouse => {
                // As faixas de botoes ficam por cima, mas deixam o toque passar.
                if (mouse.y < 48 || mouse.y > (m7.open ? m7.y : strip.y)) { mouse.accepted = false; return }
                start = Qt.point(mouse.x, mouse.y); moved = false; held = false
                tapFocus.beginBrightness()
            }
            onPositionChanged: mouse => {
                const dy = start.y - mouse.y
                if (!moved && Math.abs(dy) < 14 && Math.abs(mouse.x - start.x) < 14) return
                moved = true
                if (!held && tapFocus.state === "holding") { tapFocus.brightness(Math.round(dy / 22)); focusSquare.wake() }
            }
            onPressAndHold: mouse => { if (!moved) { held = true; go(mouse.x, mouse.y, true) } }
            onReleased: mouse => { if (!moved && !held) go(mouse.x, mouse.y, false) }
        }
        Connections {
            target: tapFocus
            function onRequested(x, y, lock) { tapArea.go(x * tapArea.width, y * tapArea.height, lock) }
        }
    }

    // Rule of thirds guides, kept deliberately subtle.
    Item {
        anchors.fill: parent
        visible: controller.available && controller.gridEnabled
        Repeater {
            model: 2
            Rectangle { x: parent.width * (index + 1) / 3; width: 1; height: parent.height; color: "#55ffffff" }
        }
        Repeater {
            model: 2
            Rectangle { y: parent.height * (index + 1) / 3; width: parent.width; height: 1; color: "#55ffffff" }
        }
    }

    FocusSquare { id: focusSquare }

    // Darken the parts excluded by the centered Square capture crop.
    Item {
        anchors.fill: parent
        visible: controller.available && controller.captureMode === 2
        Rectangle {
            visible: window.width > window.height
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: (window.width - window.height) / 2; color: "#66000000"
        }
        Rectangle {
            visible: window.height > window.width
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: (window.height - window.width) / 2; color: "#66000000"
        }
        Rectangle {
            visible: window.width > window.height
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: (window.width - window.height) / 2; color: "#66000000"
        }
        Rectangle {
            visible: window.height > window.width
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: (window.height - window.width) / 2; color: "#66000000"
        }
    }

    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 48; color: window.scrim; visible: controller.available
        Row {
            anchors { left: parent.left; leftMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 12
            Rectangle {
                width: 42; height: 34; radius: 17; color: gridMouse.pressed ? "#44ffffff" : "transparent"
                Item {
                    anchors.centerIn: parent; width: 18; height: 18
                    Rectangle { x: 5; width: 1.5; height: 18; color: controller.gridEnabled ? "#ffd60a" : "white" }
                    Rectangle { x: 11.5; width: 1.5; height: 18; color: controller.gridEnabled ? "#ffd60a" : "white" }
                    Rectangle { y: 5; width: 18; height: 1.5; color: controller.gridEnabled ? "#ffd60a" : "white" }
                    Rectangle { y: 11.5; width: 18; height: 1.5; color: controller.gridEnabled ? "#ffd60a" : "white" }
                }
                MouseArea { id: gridMouse; anchors.fill: parent; onClicked: controller.setGridEnabled(!controller.gridEnabled) }
            }
            Rectangle {
                visible: controller.captureMode !== 1
                width: 58; height: 32; radius: 16; color: timerMouse.pressed ? "#44ffffff" : "transparent"
                Text { anchors.centerIn: parent; text: controller.timerSeconds === 0 ? "Off" : controller.timerSeconds + "s"; color: "white"; font.family: Theme.font; font.pixelSize: 13 }
                MouseArea { id: timerMouse; anchors.fill: parent; onClicked: controller.cycleTimer() }
            }
        }
        // Abre o modulo manual; fechar devolve a camera ao automatico.
        Rectangle {
            anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            width: 48; height: 32; radius: 16
            color: m7.open ? "#ffd60a" : "#33ffffff"
            Text { anchors.centerIn: parent; text: "M7"; color: m7.open ? "black" : "white"; font.family: Theme.font; font.pixelSize: 14; font.bold: true }
            MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: manual.active = !manual.active }
        }
        Rectangle {
            visible: controller.recording; anchors.centerIn: parent
            width: elapsed.implicitWidth + 26; height: 30; radius: 15; color: "#66000000"
            Row { anchors.centerIn: parent; spacing: 8
                Rectangle { width: 8; height: 8; radius: 4; color: "#e53935"; anchors.verticalCenter: parent.verticalCenter }
                Text { id: elapsed; text: ("0" + Math.floor(controller.recordingSeconds / 60)).slice(-2) + ":" + ("0" + controller.recordingSeconds % 60).slice(-2); color: "white"; font.family: "monospace"; font.pixelSize: 15 }
            }
        }
    }

    Text {
        anchors.centerIn: parent; visible: controller.countdownRemaining > 0
        text: controller.countdownRemaining; color: "#ddffffff"; font.family: Theme.font; font.pixelSize: 72; font.weight: Font.Light
    }

    Component.onCompleted: { controller.attach(frame); tapFocus.attach(frame) }

    // OMACAM_DEMO: a stand-in picture for screenshots without a camera.
    Rectangle {
        anchors.fill: parent
        visible: controller.demo
        gradient: Gradient {
            GradientStop { position: 0; color: controller.front ? "#6b5a4e" : "#7fa6c9" }
            GradientStop { position: 0.55; color: controller.tele ? "#8a7a3a" : "#c9a45a" }
            GradientStop { position: 1; color: "#2f4a2f" }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: controller.ready && !controller.available
        text: "No camera found"
        textFormat: Text.PlainText
        color: Theme.sec
        font.family: Theme.font
        font.pixelSize: 14
    }

    Rectangle {
        id: strip
        visible: controller.available
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: window.stripHeight + window.homeInset
        color: window.scrim

        Item {
            id: row
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: window.stripHeight

            Row {
                anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
                spacing: 24
                Repeater {
                    model: [{label: "PHOTO", mode: 0}, {label: "VIDEO", mode: 1}, {label: "SQUARE", mode: 2}]
                    Text {
                        required property var modelData
                        text: modelData.label; color: controller.captureMode === modelData.mode ? "#ffd60a" : "#ccffffff"
                        font.family: Theme.font; font.pixelSize: 13; font.bold: controller.captureMode === modelData.mode
                        MouseArea { anchors.fill: parent; anchors.margins: -8; enabled: !controller.recording && controller.countdownRemaining === 0; onClicked: controller.setCaptureMode(parent.modelData.mode) }
                    }
                }
            }

            // The last photo; a tap opens it in the image viewer.
            Rectangle {
                id: thumbnail
                x: 32
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 16
                width: 48
                height: 48
                color: "transparent"
                border.color: "white"
                border.width: 2
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: photo.status !== Image.Ready
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#6b6e78" }
                        GradientStop { position: 1; color: "#3a3c43" }
                    }
                }
                Image {
                    id: photo
                    anchors.fill: parent
                    anchors.margins: 2
                    source: controller.lastPhoto
                    sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: false
                }
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -8
                    onClicked: gallery.open()
                }
            }

            Item {
                id: shutter
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 16
                width: 72
                height: 72
                opacity: controller.busy ? 0.6 : 1
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.color: "white"
                    border.width: 4
                }
                Rectangle {
                    anchors.centerIn: parent
                    color: controller.captureMode === 1 ? "#e53935" : "white"
                    width: controller.recording ? 28 : 58
                    height: controller.recording ? 28 : 58
                    radius: controller.recording ? 8 : width / 2
                    scale: shutterArea.pressed ? 0.88 : 1
                    Behavior on scale { NumberAnimation { duration: 80 } }
                    Behavior on width { NumberAnimation { duration: 140 } }
                    Behavior on height { NumberAnimation { duration: 140 } }
                    Behavior on radius { NumberAnimation { duration: 140 } }
                    Behavior on color { ColorAnimation { duration: 140 } }
                }
                MouseArea {
                    id: shutterArea
                    anchors.fill: parent
                    enabled: !controller.busy
                    onClicked: controller.triggerShutter()
                }
            }

            Rectangle {
                id: switchButton
                visible: controller.canSwitch && !controller.recording
                anchors { right: parent.right; rightMargin: 32; verticalCenter: parent.verticalCenter; verticalCenterOffset: 16 }
                width: 48
                height: 48
                radius: width / 2
                color: Qt.rgba(Theme.fg.r, Theme.fg.g, Theme.fg.b, switchArea.pressed ? 0.35 : 0.2)
                // lucide refresh-cw, 20 pt, white.
                Shape {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    scale: 20 / 24
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: "white"
                        strokeWidth: 2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8 M21 3v5h-5 M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16 M8 16H3v5" }
                    }
                }
                MouseArea {
                    id: switchArea
                    anchors.fill: parent
                    anchors.margins: -8
                    onClicked: controller.switchCamera()
                }
            }
        }
    }

    M7Panel {
        id: m7
        anchors { left: parent.left; right: parent.right; bottom: strip.top }
    }

    // 1x / 2x: the main and the telephoto back lens.
    Rectangle {
        visible: controller.available && controller.hasTele && !controller.front
        anchors { horizontalCenter: parent.horizontalCenter; bottom: m7.open ? m7.top : strip.top; bottomMargin: 12 }
        width: 36
        height: 36
        radius: width / 2
        color: window.scrim
        Text {
            anchors.centerIn: parent
            text: controller.tele ? "2×" : "1×"
            textFormat: Text.PlainText
            color: "white"
            font.family: Theme.font
            font.pixelSize: 12
            font.bold: true
        }
        MouseArea {
            anchors.fill: parent
            anchors.margins: -6
            onClicked: controller.toggleLens()
        }
    }

    // A failure, briefly.
    Rectangle {
        id: toast
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: controller.available ? 60 : 16 }
        width: Math.min(toastText.implicitWidth + 28, window.width - 32)
        height: toastText.implicitHeight + 16
        radius: height / 2
        color: window.scrim
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, window.width - 60)
            textFormat: Text.PlainText
            color: "white"
            font.family: Theme.font
            font.pixelSize: 13
            elide: Text.ElideRight
        }
        Timer {
            id: toastTimer
            interval: 2500
            onTriggered: toast.opacity = 0
        }
        Connections {
            target: controller
            function onToast(text) {
                toastText.text = text
                toast.opacity = 1
                toastTimer.restart()
            }
        }
    }

    Gallery {
        id: gallery
        anchors.fill: parent
        z: 10
    }
    Connections {
        target: manual
        function onGalleryRequested() { gallery.open() }
    }
}
