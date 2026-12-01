import QtQuick
import QtQuick.Shapes
import MovixStudio

// Recuadro de transformación sobre el visor para el clip seleccionado: arrastrar el interior lo
// mueve y arrastrar una esquina lo escala. Los cambios van a la posición/escala en el cabezal
// (como keyframe si la propiedad está animada). Modos: "transform", "mask" (dibuja la máscara y
// arrastrarla la mueve), "shape" (los puntos de un trazado), "pick" (cuentagotas de la clave de
// croma) y "pickObject".
Item {
    id: overlay

    required property ProjectController project
    property string mode: "transform"
    signal picked()
    signal objectPicked(real u, real v)
    property var clipId: project.selection.length === 1 ? project.selection[0] : undefined
    property var geo: ({})
    // Rectángulo del lienzo dentro del visor (mismo ajuste que hace el compositor).
    readonly property real canvasAspect: project.canvasWidth / Math.max(1, project.canvasHeight)
    readonly property rect canvas: {
        const w = width, h = height
        if (w <= 0 || h <= 0)
            return Qt.rect(0, 0, 0, 0)
        if (w / h > canvasAspect)
            return Qt.rect((w - h * canvasAspect) / 2, 0, h * canvasAspect, h)
        return Qt.rect(0, (h - w / canvasAspect) / 2, w, w / canvasAspect)
    }

    property int maskIndex: 0
    // Lo que se edita punto a punto: la máscara elegida o el trazado de una forma (que se comporta
    // como una máscara de forma libre en el centro de su capa).
    readonly property bool shapeMode: mode === "shape" && geo.shapePath?.points !== undefined
    readonly property var mask: shapeMode ? geo.shapePath : ((geo.masks ?? [])[maskIndex] ?? null)
    readonly property bool editsPath: shapeMode || (mode === "mask" && mask !== null)
    // Parte de la capa que ocupa lo que se ve (formas y stickers).
    readonly property real contentWidth: geo.contentWidth ?? 1
    readonly property real contentHeight: geo.contentHeight ?? 1

    function isOpen(m) { return m !== null && m.closed === false }
    function setPoints(pts) {
        if (shapeMode)
            project.setShapePoints(clipId, pts)
        else
            project.setMaskPoints(clipId, maskIndex, pts)
    }

    // Sistema de una máscara (−0,5..0,5 de su caja, sin girar) ↔ píxeles de la caja de la capa.
    function localToBox(m, lx, ly) {
        const bw = m.width * box.width, bh = m.height * box.height
        const a = m.rotation * Math.PI / 180, c = Math.cos(a), s = Math.sin(a)
        const x = lx * bw, y = ly * bh
        return Qt.point(m.x * box.width + c * x - s * y, m.y * box.height + s * x + c * y)
    }
    function boxToLocal(m, bx, by) {
        const a = m.rotation * Math.PI / 180, c = Math.cos(a), s = Math.sin(a)
        const dx = bx - m.x * box.width, dy = by - m.y * box.height
        const x = c * dx + s * dy, y = -s * dx + c * dy
        return Qt.point(x / Math.max(1e-6, m.width * box.width), y / Math.max(1e-6, m.height * box.height))
    }
    // Contorno de Bézier de una máscara de forma libre (o de un trazado, quizá abierto), en píxeles
    // de la caja.
    function svgPath(m) {
        const pts = m.points ?? []
        if (pts.length < 2)
            return ""
        const open = isOpen(m)
        const at = (x, y) => { const q = localToBox(m, x, y); return q.x.toFixed(2) + " " + q.y.toFixed(2) }
        let d = "M " + at(pts[0][0], pts[0][1])
        for (let i = 1; i <= pts.length - (open ? 1 : 0); ++i) {
            const a = pts[i - 1], b = pts[i % pts.length]
            d += " C " + at(a[0] + a[4], a[1] + a[5]) + " " + at(b[0] + b[2], b[1] + b[3]) + " " + at(b[0], b[1])
        }
        return open ? d : d + " Z"
    }

    function refresh() {
        geo = clipId !== undefined ? project.clipGeometry(clipId) : ({})
    }
    onClipIdChanged: refresh()
    Component.onCompleted: refresh()
    Connections {
        target: overlay.project
        function onHistoryChanged() { overlay.refresh() }
    }
    Connections {
        target: overlay.project.player
        function onPositionChanged() { overlay.refresh() }
    }

    Item {
        id: box
        visible: overlay.geo.visible === true
        readonly property real cx: overlay.canvas.x + (overlay.geo.cx ?? 0.5) * overlay.canvas.width
        readonly property real cy: overlay.canvas.y + (overlay.geo.cy ?? 0.5) * overlay.canvas.height
        readonly property real hw: (overlay.geo.hw ?? 0) * overlay.canvas.width
        readonly property real hh: (overlay.geo.hh ?? 0) * overlay.canvas.height
        x: cx - hw
        y: cy - hh
        width: 2 * hw
        height: 2 * hh
        rotation: overlay.geo.rotation ?? 0
        // Espejo como el de la imagen: así las máscaras se dibujan donde se ven y los clics llegan
        // en coordenadas de la capa.
        transform: Scale {
            origin.x: box.width / 2
            origin.y: box.height / 2
            xScale: overlay.geo.flipX ? -1 : 1
            yScale: overlay.geo.flipY ? -1 : 1
        }

        Rectangle {
            x: (1 - overlay.contentWidth) / 2 * box.width
            y: (1 - overlay.contentHeight) / 2 * box.height
            width: overlay.contentWidth * box.width
            height: overlay.contentHeight * box.height
            color: "transparent"
            border.width: 1.5
            border.color: overlay.mode === "transform" ? Theme.clipSelected : "#80FFFFFF"
        }

        // Máscaras (en coordenadas de la capa: se mueven y giran con ella). La seleccionada se resalta.
        Repeater {
            model: overlay.mode === "mask" ? (overlay.geo.masks ?? []) : overlay.shapeMode ? [overlay.geo.shapePath] : []
            Item {
                id: maskEntry
                required property int index
                required property var modelData
                readonly property var m: modelData
                readonly property color stroke: overlay.shapeMode || index === overlay.maskIndex ? Theme.accentHover : "#70FFFFFF"
                anchors.fill: parent
                Item {
                    id: maskItem
                    readonly property bool linear: maskEntry.m.shape === "linear"
                    x: maskEntry.m.x * box.width - width / 2
                    y: maskEntry.m.y * box.height - height / 2
                    width: linear ? box.width * 3 : maskEntry.m.width * box.width
                    height: linear ? 0 : maskEntry.m.height * box.height
                    rotation: maskEntry.m.rotation
                    Rectangle {
                        anchors.fill: parent
                        visible: maskEntry.m.shape === "rectangle"
                        color: "transparent"
                        border.width: 1.5
                        border.color: maskEntry.stroke
                    }
                    Shape {
                        anchors.fill: parent
                        visible: maskEntry.m.shape === "ellipse"
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: maskEntry.stroke
                            strokeWidth: 1.5
                            fillColor: "transparent"
                            PathAngleArc {
                                centerX: maskItem.width / 2
                                centerY: maskItem.height / 2
                                radiusX: maskItem.width / 2
                                radiusY: maskItem.height / 2
                                startAngle: 0
                                sweepAngle: 360
                            }
                        }
                    }
                    Rectangle { // línea de la máscara lineal
                        visible: maskItem.linear
                        anchors.verticalCenter: parent.top
                        width: parent.width
                        height: 1.5
                        color: maskEntry.stroke
                    }
                }
                Shape { // forma libre: contorno ya transformado, en coordenadas de la caja
                    anchors.fill: parent
                    visible: maskEntry.m.shape === "path"
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: maskEntry.stroke
                        strokeWidth: 1.5
                        fillColor: "transparent"
                        PathSvg { path: overlay.svgPath(maskEntry.m) }
                    }
                }
            }
        }
        // Mover la máscara seleccionada o la forma (y, en la de forma libre, doble clic añade un punto).
        MouseArea {
            anchors.fill: parent
            enabled: overlay.editsPath
            visible: enabled
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.SizeAllCursor
            property point origin
            property real startX: 0.5
            property real startY: 0.5
            onPressed: (m) => {
                origin = overlay.shapeMode ? mapToItem(overlay, m.x, m.y) : Qt.point(m.x, m.y)
                startX = overlay.shapeMode ? (overlay.geo.x ?? 0) : overlay.mask.x
                startY = overlay.shapeMode ? (overlay.geo.y ?? 0) : overlay.mask.y
            }
            onPositionChanged: (m) => {
                if (overlay.shapeMode) {
                    const p = mapToItem(overlay, m.x, m.y)
                    overlay.project.setClipPosition(overlay.clipId, startX + (p.x - origin.x) / overlay.canvas.width,
                                                    startY + (p.y - origin.y) / overlay.canvas.height)
                    return
                }
                overlay.project.setClipPosition(overlay.clipId, startX + (m.x - origin.x) / box.width,
                                                startY + (m.y - origin.y) / box.height, "mask." + overlay.maskIndex + ".")
            }
            onReleased: overlay.project.endInteraction()
            onDoubleClicked: (m) => {
                if (overlay.mask.shape !== "path")
                    return
                const pts = overlay.mask.points.map(q => q.slice())
                const local = overlay.boxToLocal(overlay.mask, m.x, m.y)
                // Se inserta en el lado cuyo punto medio está más cerca.
                let best = 0, bestDist = 1e9
                for (let i = 0; i < pts.length - (overlay.isOpen(overlay.mask) ? 1 : 0); ++i) {
                    const q = pts[(i + 1) % pts.length]
                    const d = Math.hypot((pts[i][0] + q[0]) / 2 - local.x, (pts[i][1] + q[1]) / 2 - local.y)
                    if (d < bestDist) { bestDist = d; best = i }
                }
                pts.splice(best + 1, 0, [local.x, local.y, 0, 0, 0, 0])
                overlay.setPoints(pts)
                overlay.project.endInteraction()
            }
        }
        Rectangle { // centro de la máscara seleccionada
            visible: overlay.mode === "mask" && overlay.mask !== null
            x: (overlay.mask?.x ?? 0.5) * box.width - 7
            y: (overlay.mask?.y ?? 0.5) * box.height - 7
            width: 14
            height: 14
            radius: 7
            color: Theme.accent
            border.color: "white"
        }
        // Tiradores de las curvas de un trazado: arrastrar uno mueve también el opuesto (con Alt, no).
        Repeater {
            model: overlay.shapeMode ? (overlay.mask?.points?.length ?? 0) * 2 : 0
            Item {
                id: tangent
                required property int index
                readonly property int point: Math.floor(index / 2)
                readonly property int side: index % 2 === 0 ? 2 : 4 // columnas de la tangente de entrada o salida
                readonly property var pt: overlay.mask?.points?.[point] ?? [0, 0, 0, 0, 0, 0]
                readonly property point anchor: overlay.mask ? overlay.localToBox(overlay.mask, pt[0], pt[1]) : Qt.point(0, 0)
                readonly property point end: overlay.mask ? overlay.localToBox(overlay.mask, pt[0] + pt[side], pt[1] + pt[side + 1])
                                                          : Qt.point(0, 0)
                visible: pt[side] !== 0 || pt[side + 1] !== 0
                Rectangle {
                    x: tangent.anchor.x
                    y: tangent.anchor.y
                    width: Math.hypot(tangent.end.x - tangent.anchor.x, tangent.end.y - tangent.anchor.y)
                    height: 1
                    transformOrigin: Item.TopLeft
                    rotation: Math.atan2(tangent.end.y - tangent.anchor.y, tangent.end.x - tangent.anchor.x) * 180 / Math.PI
                    color: "#C0FFFFFF"
                }
                Rectangle {
                    x: tangent.end.x - 4
                    y: tangent.end.y - 4
                    width: 8
                    height: 8
                    radius: 4
                    color: Theme.accentHover
                    border.color: "white"
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: (m) => {
                            const p = mapToItem(box, m.x, m.y)
                            const local = overlay.boxToLocal(overlay.mask, p.x, p.y)
                            const pts = overlay.mask.points.map(q => q.slice())
                            const at = pts[tangent.point]
                            at[tangent.side] = local.x - at[0]
                            at[tangent.side + 1] = local.y - at[1]
                            if (!(m.modifiers & Qt.AltModifier)) {
                                const other = tangent.side === 2 ? 4 : 2
                                at[other] = -at[tangent.side]
                                at[other + 1] = -at[tangent.side + 1]
                            }
                            overlay.setPoints(pts)
                        }
                        onReleased: overlay.project.endInteraction()
                    }
                }
            }
        }
        // Puntos de la forma libre: arrastrar los mueve; clic derecho los quita (mínimo tres, o dos
        // en un trazado abierto).
        Repeater {
            // Modelo numérico: así los tiradores no se recrean (ni se pierde el arrastre) en cada cambio.
            model: overlay.editsPath && overlay.mask?.shape === "path" ? (overlay.mask?.points?.length ?? 0) : 0
            Rectangle {
                id: handle
                required property int index
                readonly property var pt: overlay.mask?.points?.[index] ?? [0, 0]
                readonly property point pos: overlay.mask ? overlay.localToBox(overlay.mask, pt[0], pt[1]) : Qt.point(0, 0)
                x: pos.x - 6
                y: pos.y - 6
                width: 12
                height: 12
                radius: 2
                rotation: 45
                color: "white"
                border.color: Theme.accent
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    onPressed: (m) => {
                        if (m.button !== Qt.RightButton)
                            return
                        const pts = overlay.mask.points.map(q => q.slice())
                        if (pts.length > (overlay.isOpen(overlay.mask) ? 2 : 3)) {
                            // Al quitar un punto, este tirador puede desaparecer a media función.
                            const owner = overlay
                            pts.splice(handle.index, 1)
                            owner.setPoints(pts)
                            owner.project.endInteraction()
                        }
                    }
                    onDoubleClicked: (m) => { // en un trazado: curva suave ↔ esquina
                        if (!overlay.shapeMode || m.button !== Qt.LeftButton)
                            return
                        const pts = overlay.mask.points.map(q => q.slice())
                        const i = handle.index, n = pts.length, at = pts[i]
                        if (at[2] !== 0 || at[3] !== 0 || at[4] !== 0 || at[5] !== 0) {
                            at[2] = at[3] = at[4] = at[5] = 0
                        } else {
                            const open = overlay.isOpen(overlay.mask)
                            const prev = pts[open && i === 0 ? i : (i + n - 1) % n], next = pts[open && i === n - 1 ? i : (i + 1) % n]
                            at[4] = (next[0] - prev[0]) / 6
                            at[5] = (next[1] - prev[1]) / 6
                            at[2] = -at[4]
                            at[3] = -at[5]
                        }
                        overlay.setPoints(pts)
                        overlay.project.endInteraction()
                    }
                    onPositionChanged: (m) => {
                        if (!(pressedButtons & Qt.LeftButton))
                            return
                        const p = mapToItem(box, m.x, m.y)
                        const local = overlay.boxToLocal(overlay.mask, p.x, p.y)
                        const pts = overlay.mask.points.map(q => q.slice())
                        pts[handle.index][0] = local.x
                        pts[handle.index][1] = local.y
                        overlay.setPoints(pts)
                    }
                    onReleased: overlay.project.endInteraction()
                }
            }
        }
        // Cuentagotas: toma el color del clip en el punto (coordenadas de la capa).
        MouseArea {
            anchors.fill: parent
            enabled: overlay.mode === "pick"
            visible: enabled
            cursorShape: Qt.CrossCursor
            onClicked: (m) => {
                if (overlay.project.pickKeyColor(overlay.clipId, m.x / box.width, m.y / box.height))
                    overlay.picked()
            }
        }

        // Señalar un objeto (SAM 2): coordenadas de la capa.
        MouseArea {
            anchors.fill: parent
            enabled: overlay.mode === "pickObject"
            visible: enabled
            cursorShape: Qt.PointingHandCursor
            onClicked: (m) => overlay.objectPicked(m.x / box.width, m.y / box.height)
        }

        // Mover.
        MouseArea {
            anchors.fill: parent
            enabled: overlay.mode === "transform"
            visible: enabled
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.SizeAllCursor
            property point origin
            property real startX: 0
            property real startY: 0
            onPressed: (m) => {
                origin = mapToItem(overlay, m.x, m.y)
                startX = overlay.geo.x ?? 0
                startY = overlay.geo.y ?? 0
            }
            onPositionChanged: (m) => {
                const p = mapToItem(overlay, m.x, m.y)
                overlay.project.setClipPosition(overlay.clipId, startX + (p.x - origin.x) / overlay.canvas.width,
                                                startY + (p.y - origin.y) / overlay.canvas.height)
            }
            onReleased: overlay.project.endInteraction()
        }

        // Interfaz del efecto OpenFX elegido (la dibuja el plugin): encima de mover, debajo de las
        // esquinas. Lo que el plugin no usa pasa a mover el clip.
        OfxOverlayItem {
            anchors.fill: parent
            readonly property var target: overlay.project.ofxOverlay
            visible: overlay.mode === "transform" && target.clipId !== undefined && target.clipId === overlay.clipId
            project: overlay.project
            clipId: visible ? target.clipId : 0
            index: target.index ?? 0
        }

        // Escalar desde las esquinas (proporcional a la distancia al centro).
        Repeater {
            model: [Qt.point(0, 0), Qt.point(1, 0), Qt.point(0, 1), Qt.point(1, 1)]
            Rectangle {
                required property point modelData
                visible: overlay.mode === "transform"
                x: (0.5 + (modelData.x - 0.5) * overlay.contentWidth) * box.width - 6
                y: (0.5 + (modelData.y - 0.5) * overlay.contentHeight) * box.height - 6
                width: 12
                height: 12
                radius: 2
                color: Theme.clipSelected
                border.color: "#80000000"
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.SizeFDiagCursor
                    property real startScale: 1
                    property real startDist: 1
                    function dist(m) {
                        const p = mapToItem(overlay, m.x, m.y)
                        return Math.max(1, Math.hypot(p.x - box.cx, p.y - box.cy))
                    }
                    onPressed: (m) => {
                        startScale = overlay.project.propertyState(overlay.clipId, "scale").value
                        startDist = dist(m)
                    }
                    onPositionChanged: (m) => overlay.project.setClipProperty(overlay.clipId, "scale", startScale * dist(m) / startDist)
                    onReleased: overlay.project.endInteraction()
                }
            }
        }
    }
}
