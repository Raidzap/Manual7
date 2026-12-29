// O modulo M7: um chip por parametro, com o valor do sensor, e um unico
// controle deslizante para o que estiver escolhido.
import QtQuick
import Omacam

Item {
    id: panel
    readonly property bool open: manual.active
    property bool peaking: false       // ligado pelo item PEAK: fica ate desligar
    property bool assist: false        // so enquanto o dedo ajusta o FOCO
    readonly property bool showPeaking: open && (peaking || assist)
    onOpenChanged: assist = false
    onSelectedChanged: assist = false
    Timer { id: assistEnd; interval: 1500; onTriggered: panel.assist = false }
    function hold() { if (selected === "focus") { assistEnd.stop(); assist = true } }
    function release() { if (assist) assistEnd.restart() }
    property real threshold: 0.12      // limiar do Sobel, 0.02 a 0.40
    property string selected: "gain"
    readonly property var v: manual.values
    readonly property var r: manual.ranges
    readonly property color on: "#ffd60a"
    readonly property bool isAuto: automaticFor(selected)

    visible: open
    height: 132

    function automaticFor(name) {
        if (name === "gain" || name === "shutter") return v.mode === 0
        if (name === "focus") return v.focusAuto === 1
        if (name === "wb") return v.wbAuto === 1
        if (name === "ev") return v.ev === 6
        if (name === "peak") return !panel.peaking
        if (name === "torchLevel") return v.torch !== 2
        return false
    }
    function backToAuto() {
        if (selected === "gain" || selected === "shutter") manual.set("mode", 0)
        else if (selected === "focus") manual.set("focusAuto", 1)
        else if (selected === "wb") manual.set("wbAuto", 1)
        else if (selected === "ev") manual.set("ev", 6)
        else if (selected === "peak") panel.peaking = false
        else if (selected === "torchLevel") manual.set("torch", 0)
    }
    // O primeiro toque escolhe o item; outro toque liga ou desliga o PEAK e a LUZ.
    function tap(name) {
        if (selected !== name) { if (name === "peak" || r[name] !== undefined) selected = name; return }
        if (name === "peak") panel.peaking = !panel.peaking
        else if (name === "torchLevel") manual.set("torch", v.torch === 2 ? 0 : 2)
    }
    function value(name) {
        if (name === "peak") return panel.peaking ? Math.round(threshold * 100) + "%" : "OFF"
        if (name === "torchLevel") return v.torch === 2 ? manual.label(name, v[name]) : "OFF"
        return v[name] === undefined ? "–" : manual.label(name, v[name])
    }
    function position(name) {
        if (name === "peak") return (threshold - 0.02) / 0.38
        return v[name] === undefined ? 0 : manual.toSlider(name, v[name])
    }
    function move(p) {
        p = Math.max(0, Math.min(1, p))
        if (selected === "peak") { threshold = 0.02 + p * 0.38; panel.peaking = true; return }
        if (selected === "torchLevel" && v.torch !== 2) manual.set("torch", 2)
        manual.set(selected, manual.fromSlider(selected, p))
    }
    Connections {
        target: manual
        function onTapRequested(name) { panel.tap(name) }
        function onSlideRequested(name, position) {
            if (panel.selected !== name) panel.tap(name)
            if (panel.selected === name) { panel.hold(); panel.move(position); panel.release() }
        }
        function onPeakingRequested(value) { panel.peaking = value >= 0; if (value >= 0) panel.threshold = value }
    }
    // A outra lente pode nao ter foco ou lanterna.
    onRChanged: if (selected !== "peak" && r[selected] === undefined) selected = "gain"

    Rectangle { anchors.fill: parent; color: "#8c000000" }

    Flickable {
        id: chips
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
        height: 46
        contentWidth: chipRow.width
        clip: true
        Row {
            id: chipRow
            spacing: 6
            Repeater {
                model: [{k: "gain", t: "ISO"}, {k: "shutter", t: "TEMPO"}, {k: "focus", t: "FOCO"}, {k: "wb", t: "WB"},
                        {k: "ev", t: "EV"}, {k: "peak", t: "PEAK"}, {k: "torchLevel", t: "LUZ"}]
                Rectangle {
                    required property var modelData
                    readonly property bool current: panel.selected === modelData.k
                    visible: modelData.k === "peak" || panel.r[modelData.k] !== undefined
                    width: 62; height: 46; radius: 10
                    color: current ? "#44ffffff" : "#22ffffff"
                    Text {
                        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 6 }
                        text: parent.modelData.t; color: "#ccffffff"; font.family: Theme.font; font.pixelSize: 10
                    }
                    Text {
                        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 6 }
                        text: panel.value(parent.modelData.k); font.family: Theme.font; font.pixelSize: 13; font.bold: true
                        color: panel.automaticFor(parent.modelData.k) ? "white" : panel.on
                    }
                    MouseArea { anchors.fill: parent; onClicked: panel.tap(parent.modelData.k) }
                }
            }
        }
    }

    Item {
        id: slider
        anchors { left: parent.left; right: parent.right; top: chips.bottom; leftMargin: 24; rightMargin: 24 }
        height: 38
        property real shown: dragArea.pressed ? dragArea.at : panel.position(panel.selected)
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 3; radius: 2; color: "#55ffffff" }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width * slider.shown; height: 3; radius: 2; color: panel.isAuto ? "#aaffffff" : panel.on }
        Rectangle { x: slider.shown * parent.width - width / 2; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 24; radius: 12; color: panel.isAuto ? "white" : panel.on }
        MouseArea {
            id: dragArea
            property real at: 0
            anchors { fill: parent; leftMargin: -12; rightMargin: -12 }
            preventStealing: true
            function go(x) { at = Math.max(0, Math.min(1, (x - 12) / slider.width)); panel.move(at) }
            onPressed: mouse => { panel.hold(); go(mouse.x) }
            onReleased: panel.release()
            onCanceled: panel.release()
            onPositionChanged: mouse => go(mouse.x)
        }
    }

    Row {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 7 }
        spacing: 8
        Repeater {
            model: [{t: "AUTO", k: "auto"}, {t: "AE-L", k: "ae"}, {t: "AF-L", k: "af"}, {t: "TUDO AUTO", k: "all"}]
            Rectangle {
                required property var modelData
                readonly property int bit: modelData.k === "ae" ? 1 : modelData.k === "af" ? 4 : 0
                readonly property bool lit: bit ? ((panel.v.lock || 0) & bit) !== 0 : modelData.k === "auto" && panel.isAuto
                visible: bit === 4 ? panel.r.focus !== undefined : true
                width: label.implicitWidth + 22; height: 28; radius: 14
                color: lit ? panel.on : area.pressed ? "#55ffffff" : "#33ffffff"
                Text { id: label; anchors.centerIn: parent; text: parent.modelData.t; color: parent.lit ? "black" : "white"; font.family: Theme.font; font.pixelSize: 11; font.bold: true }
                MouseArea {
                    id: area
                    anchors.fill: parent; anchors.margins: -4
                    onClicked: {
                        const k = parent.modelData.k
                        if (parent.bit) manual.set("lock", (panel.v.lock || 0) ^ parent.bit)
                        else if (k === "auto") panel.backToAuto()
                        else { manual.automatic(); panel.peaking = false }
                    }
                }
            }
        }
    }
}
