import QtQuick
import QtQuick.Shapes
import QtQuick.Window

// La hoja transparente sobre una pantalla donde se anota en vivo. Dibujando, recoge el ratón; «de
// paso», los clics llegan a lo que hay debajo y los dibujos siguen a la vista. Sale en las capturas
// de la pantalla.
Window {
    id: overlay

    property string tool: "pen" // "pen", "marker" (resaltador), "arrow", "rect" o "ellipse"
    property color ink: "#FFFF3D57"
    property real thickness: 5
    property bool drawing: true  // false: de paso
    property bool fading: false  // los trazos se desvanecen solos
    property int fadeAfter: 3000 // ms
    // Trazos: {tool, color, width, points: [x0, y0, x1, y1, …], born}
    property var strokes: []

    // `area`: Qt.rect en coordenadas del escritorio. Un píxel menos de alto: una ventana que cubre
    // exactamente la pantalla se trata como «pantalla completa» y deja de ser transparente.
    function cover(area) {
        x = area.x
        y = area.y
        width = area.width
        height = area.height - 1
        show()
        raise()
    }
    function clear() { strokes = [] }
    function undo() { strokes = strokes.slice(0, -1) }
    function begin(x, y) {
        strokes = strokes.concat([{ tool: tool, color: ink.toString(), width: thickness, points: [x, y], born: 0 }])
    }
    function extend(x, y) {
        if (!strokes.length)
            return
        const list = strokes.slice()
        const s = Object.assign({}, list[list.length - 1])
        // El lápiz y el resaltador siguen el recorrido; las figuras solo guardan sus dos extremos.
        if (s.tool === "pen" || s.tool === "marker")
            s.points = s.points.concat([x, y])
        else
            s.points = [s.points[0], s.points[1], x, y]
        list[list.length - 1] = s
        strokes = list
    }
    function finish() {
        if (!strokes.length)
            return
        const s = strokes[strokes.length - 1]
        if (s.points.length < 4 && s.tool !== "pen" && s.tool !== "marker") {
            undo() // un clic suelto no es una figura
            return
        }
        const list = strokes.slice()
        list[list.length - 1] = Object.assign({}, s, { born: Date.now() })
        strokes = list
    }
    // El dibujo de un trazo como ruta SVG.
    function path(s) {
        const p = s.points
        const x0 = p[0], y0 = p[1], x1 = p[p.length - 2], y1 = p[p.length - 1]
        if (s.tool === "pen" || s.tool === "marker") {
            let d = "M " + x0 + " " + y0
            for (let i = 2; i < p.length; i += 2)
                d += " L " + p[i] + " " + p[i + 1]
            return p.length < 4 ? d + " l 0.1 0" : d
        }
        if (p.length < 4)
            return ""
        if (s.tool === "rect")
            return "M " + x0 + " " + y0 + " L " + x1 + " " + y0 + " L " + x1 + " " + y1 + " L " + x0 + " " + y1 + " Z"
        if (s.tool === "ellipse") {
            const cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = Math.abs(x1 - x0) / 2, ry = Math.abs(y1 - y0) / 2
            return "M " + (cx - rx) + " " + cy + " A " + rx + " " + ry + " 0 1 0 " + (cx + rx) + " " + cy
                   + " A " + rx + " " + ry + " 0 1 0 " + (cx - rx) + " " + cy
        }
        // Flecha: la línea y sus dos aletas.
        const angle = Math.atan2(y1 - y0, x1 - x0), head = Math.max(14, s.width * 4)
        const wing = (a) => (x1 - head * Math.cos(angle + a)) + " " + (y1 - head * Math.sin(angle + a))
        return "M " + x0 + " " + y0 + " L " + x1 + " " + y1 + " M " + wing(0.5) + " L " + x1 + " " + y1 + " L " + wing(-0.5)
    }

    title: "Nova MovixStudio · anotaciones"
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | (drawing ? 0 : Qt.WindowTransparentForInput)
    transientParent: null
    color: "transparent"

    Timer {
        interval: 200
        repeat: true
        running: overlay.fading && overlay.visible && overlay.strokes.length > 0 && !area.pressed
        onTriggered: {
            const now = Date.now()
            const left = overlay.strokes.filter(s => s.born === 0 || now - s.born < overlay.fadeAfter)
            if (left.length !== overlay.strokes.length)
                overlay.strokes = left
        }
    }

    // Casi transparente mientras se dibuja: donde el alfa es cero, Windows deja pasar el ratón.
    Rectangle { anchors.fill: parent; color: overlay.drawing ? "#01000000" : "transparent" }

    Repeater {
        model: overlay.strokes.length
        Shape {
            id: shape
            required property int index
            readonly property var stroke: overlay.strokes[index] ?? null
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            opacity: stroke && stroke.tool === "marker" ? 0.45 : 1
            ShapePath {
                strokeColor: shape.stroke ? shape.stroke.color : "transparent"
                strokeWidth: shape.stroke ? shape.stroke.width * (shape.stroke.tool === "marker" ? 4 : 1) : 1
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: shape.stroke ? overlay.path(shape.stroke) : "" }
            }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: overlay.drawing
        cursorShape: Qt.CrossCursor
        onPressed: (m) => overlay.begin(m.x, m.y)
        onPositionChanged: (m) => overlay.extend(m.x, m.y)
        onReleased: overlay.finish()
    }
    Item {
        focus: true
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape)
                overlay.drawing = false
            else if (event.key === Qt.Key_Z && (event.modifiers & Qt.ControlModifier))
                overlay.undo()
            else if (event.key === Qt.Key_Delete)
                overlay.clear()
            else
                return
            event.accepted = true
        }
    }
}
