import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Editor de la curva Bézier de un keyframe: cómo se llega al siguiente. En horizontal va el tiempo
// y en vertical el cambio del valor; los dos tiradores dan forma a la curva y pueden salirse por
// arriba o por abajo (rebote, tomar impulso). Los cambios se ven al momento en el visor.
Dialog {
    id: dlg

    required property ProjectController project
    // Keyframe que se edita (ver ProjectController::requestKeyCurve).
    property var target: ({})
    property var curve: [0.42, 0, 0.58, 1] // x1, y1, x2, y2
    property string original: "linear"
    readonly property real low: -0.6  // intervalo vertical que se ve
    readonly property real high: 1.6

    readonly property var presets: [
        { name: qsTr("Acelerar"), curve: [0.42, 0, 1, 1] },
        { name: qsTr("Frenar"), curve: [0, 0, 0.58, 1] },
        { name: qsTr("Acelerar y frenar"), curve: [0.42, 0, 0.58, 1] },
        { name: qsTr("Fuerte en ambos"), curve: [0.83, 0, 0.17, 1] },
        { name: qsTr("Acelerar fuerte"), curve: [0.7, 0, 0.84, 0] },
        { name: qsTr("Frenar fuerte"), curve: [0.16, 1, 0.3, 1] },
        { name: qsTr("Tomar impulso"), curve: [0.36, -0.56, 0.66, 1] },
        { name: qsTr("Pasarse y volver"), curve: [0.34, 1.56, 0.64, 1] }
    ]

    function open_(t) {
        target = t
        original = t.interp || "linear"
        const m = original.match(/^bezier\((.*)\)$/)
        // La suave de siempre es exactamente esta curva: pasar a Bézier no cambia nada.
        curve = m ? m[1].split(",").map(Number) : original === "smooth" ? [0.333, 0, 0.667, 1] : [0.42, 0, 0.58, 1]
        project.player.pause()
        apply(curve)
        open()
    }
    function send(mode) {
        if (target.kind === "prop")
            project.setKeyInterpolation(target.clipId, target.prop, mode)
        else if (target.kind === "effect")
            project.setClipEffectKeyInterpolation(target.clipId, target.index, target.key, mode)
        else if (target.kind === "ofx")
            project.setOfxKeyInterpolation(target.clipId, target.index, target.key, mode)
    }
    function apply(c) {
        const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v))
        curve = [clamp(c[0], 0, 1), clamp(c[1], low, high), clamp(c[2], 0, 1), clamp(c[3], low, high)]
        send("bezier(" + curve.map(v => v.toFixed(3)).join(",") + ")")
        plot.requestPaint()
    }
    // Fracción del cambio recorrida en la fracción `t` del tramo (como core::easeValue).
    function eased(t) {
        const cubic = (a, b, u) => 3 * (1 - u) * (1 - u) * u * a + 3 * (1 - u) * u * u * b + u * u * u
        let lo = 0, hi = 1
        for (let i = 0; i < 24; ++i) {
            const mid = (lo + hi) / 2
            if (cubic(curve[0], curve[2], mid) < t) lo = mid; else hi = mid
        }
        return cubic(curve[1], curve[3], (lo + hi) / 2)
    }

    title: qsTr("Curva hasta el keyframe siguiente")
    modal: true
    dim: false // el visor se sigue viendo igual
    closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay
    width: 320
    x: parent ? parent.width - width - 12 : 0
    y: parent ? Math.max(0, (parent.height - height) / 2) : 0

    onRejected: send(original)
    onClosed: project.endInteraction()

    footer: DialogButtonBox {
        Button { text: qsTr("Listo"); highlighted: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
        Button { text: qsTr("Cancelar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    contentItem: ColumnLayout {
        spacing: 8

        Item {
            id: area
            Layout.fillWidth: true
            Layout.preferredHeight: 250
            readonly property real inset: 8
            readonly property real side: width - 2 * inset
            readonly property real tall: height - 2 * inset
            function toPx(x, y) { return Qt.point(inset + x * side, inset + (dlg.high - y) / (dlg.high - dlg.low) * tall) }
            function fromPx(px, py) { return [(px - inset) / side, dlg.high - (py - inset) / tall * (dlg.high - dlg.low)] }

            Canvas {
                id: plot
                anchors.fill: parent
                onWidthChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    ctx.fillStyle = "#0C0D10"
                    ctx.fillRect(0, 0, width, height)
                    const line = (a, b, color, thick) => {
                        ctx.strokeStyle = color
                        ctx.lineWidth = thick
                        ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke()
                    }
                    // El cuadro del tramo: valor inicial abajo y final arriba.
                    for (let i = 0; i <= 4; ++i) {
                        const strong = i === 0 || i === 4
                        line(area.toPx(i / 4, 0), area.toPx(i / 4, 1), "#2A2F3A", 1)
                        line(area.toPx(0, i / 4), area.toPx(1, i / 4), strong ? "#4A5264" : "#2A2F3A", 1)
                    }
                    const c = dlg.curve
                    const from = area.toPx(0, 0), to = area.toPx(1, 1)
                    const h1 = area.toPx(c[0], c[1]), h2 = area.toPx(c[2], c[3])
                    line(from, h1, "#99A1B3", 1)
                    line(to, h2, "#99A1B3", 1)
                    ctx.strokeStyle = "#7C6CFF"
                    ctx.lineWidth = 2.5
                    ctx.beginPath(); ctx.moveTo(from.x, from.y)
                    ctx.bezierCurveTo(h1.x, h1.y, h2.x, h2.y, to.x, to.y)
                    ctx.stroke()
                    ctx.fillStyle = "#FFC266"
                    for (const h of [h1, h2]) {
                        ctx.beginPath(); ctx.arc(h.x, h.y, 6, 0, 2 * Math.PI); ctx.fill()
                    }
                }
            }
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                property int handle: 0
                function move(m) {
                    const p = area.fromPx(m.x, m.y)
                    const c = dlg.curve.slice()
                    c[2 * handle] = p[0]
                    c[2 * handle + 1] = p[1]
                    dlg.apply(c)
                }
                onPressed: (m) => {
                    // El tirador más cercano.
                    const c = dlg.curve
                    const d = [0, 1].map(i => {
                        const p = area.toPx(c[2 * i], c[2 * i + 1])
                        return Math.hypot(p.x - m.x, p.y - m.y)
                    })
                    handle = d[0] <= d[1] ? 0 : 1
                    move(m)
                }
                onPositionChanged: (m) => { if (pressed) move(m) }
            }
        }

        // Muestra del movimiento que produce la curva.
        Rectangle {
            id: track
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            radius: 4
            color: "#0C0D10"
            property real phase: 0
            Rectangle {
                width: 14
                height: 14
                radius: 3
                color: Theme.accent
                y: 2
                x: (dlg.eased(track.phase) - dlg.low) / (dlg.high - dlg.low) * (track.width - width)
            }
            SequentialAnimation on phase {
                running: dlg.visible
                loops: Animation.Infinite
                NumberAnimation { from: 0; to: 1; duration: 1000 }
                PauseAnimation { duration: 500 }
            }
        }

        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: dlg.curve.map(v => v.toFixed(2).replace(".", Qt.locale().decimalPoint)).join("   ")
            color: Theme.textMuted
            font.family: Theme.monoFont
            font.pixelSize: Theme.fontSmall
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 4
            rowSpacing: 4
            Repeater {
                model: dlg.presets
                Button {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: modelData.name
                    focusPolicy: Qt.NoFocus
                    onClicked: dlg.apply(modelData.curve)
                }
            }
        }
    }
}
