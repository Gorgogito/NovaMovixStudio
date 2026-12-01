import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import MovixStudio

// Dibujo sobre el visor. Pluma: cada clic pone un punto (arrastrando, curvo); se termina con
// «Terminar», Intro o doble clic, y se cierra con un clic en el primer punto. Lápiz: se dibuja
// arrastrando. Escape cancela. El resultado es un clip de forma en el cabezal.
Item {
    id: overlay

    required property ProjectController project
    property string tool: "" // "", "pen" o "pencil"
    signal finished()

    // Rectángulo del lienzo dentro del visor (como TransformOverlay).
    readonly property real canvasAspect: project.canvasWidth / Math.max(1, project.canvasHeight)
    readonly property rect canvas: {
        const w = width, h = height
        if (w <= 0 || h <= 0)
            return Qt.rect(0, 0, 0, 0)
        if (w / h > canvasAspect)
            return Qt.rect((w - h * canvasAspect) / 2, 0, h * canvasAspect, h)
        return Qt.rect(0, (h - w / canvasAspect) / 2, w, w / canvasAspect)
    }

    // Puntos [x, y, inX, inY, outX, outY] en fracciones del lienzo.
    property var points: []
    property color stroke: "#ffffd23f"
    property real strokeWidth: 0.01 // fracción del alto del lienzo
    property bool filled: false
    property color fillColor: "#807c6cff"

    onToolChanged: {
        points = []
        if (tool !== "")
            forceActiveFocus()
    }

    function toView(x, y) { return Qt.point(canvas.x + x * canvas.width, canvas.y + y * canvas.height) }
    function toCanvas(px, py) { return Qt.point((px - canvas.x) / canvas.width, (py - canvas.y) / canvas.height) }
    function argb(c) {
        const hex = (v) => Math.round(v * 255).toString(16).padStart(2, "0")
        return "#" + hex(c.a) + hex(c.r) + hex(c.g) + hex(c.b)
    }
    function svg(list) {
        if (list.length < 2)
            return ""
        const at = (x, y) => { const q = toView(x, y); return q.x.toFixed(2) + " " + q.y.toFixed(2) }
        let d = "M " + at(list[0][0], list[0][1])
        for (let i = 1; i < list.length; ++i) {
            const a = list[i - 1], b = list[i]
            d += " C " + at(a[0] + a[4], a[1] + a[5]) + " " + at(b[0] + b[2], b[1] + b[3]) + " " + at(b[0], b[1])
        }
        return d
    }
    // closed: undefined = lo decide el trazo (el lápiz cierra si acaba donde empezó).
    function finish(closed) {
        if (points.length >= 2) {
            let list = points
            if (closed === undefined) {
                const a = toView(list[0][0], list[0][1]), b = toView(list[list.length - 1][0], list[list.length - 1][1])
                closed = tool === "pencil" && list.length > 8 && Math.hypot(a.x - b.x, a.y - b.y) < 20
                if (closed)
                    list = list.slice(0, -1)
            }
            overlay.project.addDrawing(list, closed, tool === "pencil",
                                       { stroke: argb(stroke), strokeWidth: strokeWidth,
                                         fill: filled ? argb(fillColor) : "" })
        }
        points = []
        overlay.finished()
    }
    function cancel() {
        points = []
        overlay.finished()
    }

    focus: visible
    Keys.onEscapePressed: cancel()
    Keys.onReturnPressed: finish(undefined)
    Keys.onEnterPressed: finish(undefined)

    MouseArea {
        id: area
        anchors.fill: parent
        cursorShape: Qt.CrossCursor
        preventStealing: true
        property bool dragging: false
        onPressed: (m) => {
            overlay.forceActiveFocus()
            const p = overlay.toCanvas(m.x, m.y)
            if (overlay.tool === "pen" && overlay.points.length >= 3) {
                const first = overlay.toView(overlay.points[0][0], overlay.points[0][1])
                if (Math.hypot(first.x - m.x, first.y - m.y) < 10) {
                    overlay.finish(true)
                    return
                }
            }
            dragging = true
            overlay.points = (overlay.tool === "pencil" ? [] : overlay.points).concat([[p.x, p.y, 0, 0, 0, 0]])
        }
        onPositionChanged: (m) => {
            if (!dragging)
                return
            const p = overlay.toCanvas(m.x, m.y)
            const list = overlay.points.slice()
            const last = list[list.length - 1]
            if (overlay.tool === "pencil") {
                const q = overlay.toView(last[0], last[1])
                if (Math.hypot(q.x - m.x, q.y - m.y) < 3)
                    return
                list.push([p.x, p.y, 0, 0, 0, 0])
            } else { // arrastrar al poner un punto le da tiradores simétricos
                const dx = p.x - last[0], dy = p.y - last[1]
                list[list.length - 1] = [last[0], last[1], -dx, -dy, dx, dy]
            }
            overlay.points = list
        }
        onReleased: {
            if (!dragging)
                return
            dragging = false
            if (overlay.tool === "pencil")
                overlay.finish(undefined)
        }
        onDoubleClicked: {
            if (overlay.tool !== "pen")
                return
            // El segundo clic puso un punto encima del anterior.
            overlay.points = overlay.points.slice(0, -1)
            overlay.finish(false)
        }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        visible: overlay.points.length > 1
        ShapePath {
            strokeColor: overlay.stroke
            strokeWidth: Math.max(1.5, overlay.strokeWidth * overlay.canvas.height)
            fillColor: overlay.filled ? overlay.fillColor : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: overlay.svg(overlay.points) }
        }
    }
    Repeater {
        model: overlay.tool === "pen" ? overlay.points.length : 0
        Item {
            required property int index
            readonly property var pt: overlay.points[index] ?? [0, 0, 0, 0, 0, 0]
            readonly property point at: overlay.toView(pt[0], pt[1])
            readonly property point handle: overlay.toView(pt[0] + pt[4], pt[1] + pt[5])
            Rectangle {
                visible: parent.pt[4] !== 0 || parent.pt[5] !== 0
                x: parent.handle.x - 3
                y: parent.handle.y - 3
                width: 6
                height: 6
                radius: 3
                color: Theme.accentHover
            }
            Rectangle {
                x: parent.at.x - 5
                y: parent.at.y - 5
                width: 10
                height: 10
                color: parent.index === 0 ? Theme.accent : "white"
                border.color: Theme.accent
            }
        }
    }

    // El marco del lienzo y la barra de herramientas.
    Rectangle {
        x: overlay.canvas.x
        y: overlay.canvas.y
        width: overlay.canvas.width
        height: overlay.canvas.height
        color: "transparent"
        border.color: Theme.accent
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 8
        width: bar.implicitWidth + 16
        height: bar.implicitHeight + 10
        radius: Theme.radius
        color: "#E0161A26"
        border.color: Theme.border
        MouseArea { anchors.fill: parent } // los clics en la barra no dibujan
        RowLayout {
            id: bar
            anchors.centerIn: parent
            spacing: 8
            Text {
                text: overlay.tool === "pen" ? qsTr("Pluma") : qsTr("Lápiz")
                color: Theme.text
                font.bold: true
                font.pixelSize: Theme.fontSmall + 1
            }
            Rectangle {
                width: 22; height: 22; radius: 4
                color: overlay.stroke
                border.color: "white"
                MouseArea { anchors.fill: parent; onClicked: { colors.forFill = false; colors.selectedColor = overlay.stroke; colors.open() } }
            }
            MxSlider {
                Layout.preferredWidth: 90
                from: 0.002
                to: 0.05
                value: overlay.strokeWidth
                onMoved: overlay.strokeWidth = value
            }
            CheckBox {
                text: qsTr("Relleno")
                checked: overlay.filled
                focusPolicy: Qt.NoFocus
                onToggled: overlay.filled = checked
            }
            Rectangle {
                visible: overlay.filled
                width: 22; height: 22; radius: 4
                color: overlay.fillColor
                border.color: "white"
                MouseArea { anchors.fill: parent; onClicked: { colors.forFill = true; colors.selectedColor = overlay.fillColor; colors.open() } }
            }
            Button {
                visible: overlay.tool === "pen"
                text: qsTr("Terminar")
                enabled: overlay.points.length >= 2
                focusPolicy: Qt.NoFocus
                onClicked: overlay.finish(false)
            }
            Button {
                text: qsTr("Cancelar")
                focusPolicy: Qt.NoFocus
                onClicked: overlay.cancel()
            }
        }
    }
    ColorDialog {
        id: colors
        property bool forFill: false
        options: ColorDialog.ShowAlphaChannel
        onAccepted: {
            if (forFill)
                overlay.fillColor = selectedColor
            else
                overlay.stroke = selectedColor
        }
    }
}
