import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import MovixStudio

// Anotaciones en vivo: la hoja sobre la pantalla y su barra de herramientas (que no sale en las
// capturas).
Item {
    id: tools

    required property ProjectController project
    readonly property var recorder: project.recorder
    readonly property bool active: overlay.visible

    // Se abre sobre la pantalla que se graba (o la principal).
    function open() {
        const monitors = recorder.sources().monitors
        const wanted = recorder.state !== "idle" && recorder.recordingMonitor >= 0 ? monitors[recorder.recordingMonitor]
                                                                                    : monitors.find(m => m.primary)
        // Qt conserva en píxeles físicos la esquina de cada pantalla.
        const screen = (wanted ? Qt.application.screens.find(s => s.virtualX === wanted.x && s.virtualY === wanted.y) : null)
                       ?? Qt.application.screens[0]
        overlay.screen = screen
        overlay.drawing = true
        overlay.cover(Qt.rect(screen.virtualX, screen.virtualY, screen.width, screen.height))
        bar.x = screen.virtualX + (screen.width - bar.width) / 2
        bar.y = screen.virtualY + screen.height - bar.height - 80
        bar.show()
        bar.raise()
        recorder.excludeFromCapture(bar)
        recorder.setAnnotationHotkeys(true)
    }
    function close() {
        overlay.clear()
        overlay.hide()
        bar.hide()
        recorder.setAnnotationHotkeys(false)
    }
    // El atajo global: abre, o alterna entre dibujar y dejar pasar los clics.
    function toggle() {
        if (!active)
            return open()
        overlay.drawing = !overlay.drawing
        overlay.raise()
        bar.raise()
    }

    Connections {
        target: tools.recorder
        function onAnnotationRequested(action) {
            if (action === "toggle")
                tools.toggle()
            else if (action === "clear")
                overlay.clear()
        }
        function onFinished() { if (tools.active) tools.close() }
    }

    AnnotationOverlay {
        id: overlay
        visible: false
        onDrawingChanged: if (visible) bar.raise()
    }

    ApplicationWindow {
        id: bar
        palette {
            window: Theme.surface
            windowText: Theme.text
            button: Theme.surfaceRaised
            buttonText: Theme.text
            highlight: Theme.accent
            highlightedText: "#FFFFFF"
            mid: Theme.border
            dark: Theme.background
            light: Theme.surfaceHover
        }
        title: qsTr("Anotaciones")
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
        transientParent: null
        visible: false
        width: content.implicitWidth + 20
        height: content.implicitHeight + 16
        color: "#F0161A26"
        onClosing: tools.close()

        DragHandler { target: null; onActiveChanged: if (active) bar.startSystemMove() }

        component Tool: Button {
            required property string name
            highlighted: overlay.tool === name && overlay.drawing
            focusPolicy: Qt.NoFocus
            onClicked: { overlay.tool = name; overlay.drawing = true; bar.raise() }
        }

        ColumnLayout {
            id: content
            anchors.centerIn: parent
            spacing: 4
            RowLayout {
                spacing: 4
                Button {
                    text: qsTr("Usar el equipo")
                    highlighted: !overlay.drawing
                    focusPolicy: Qt.NoFocus
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Los clics llegan a los programas (Ctrl+Mayús+F7)")
                    onClicked: overlay.drawing = !overlay.drawing
                }
                Tool { name: "pen"; text: qsTr("Lápiz") }
                Tool { name: "marker"; text: qsTr("Resaltador") }
                Tool { name: "arrow"; text: qsTr("Flecha") }
                Tool { name: "rect"; text: qsTr("Rectángulo") }
                Tool { name: "ellipse"; text: qsTr("Elipse") }
            }
            RowLayout {
                spacing: 6
                Repeater {
                    model: ["#FFFF3D57", "#FFFFD23F", "#FF2BD97C", "#FF2E8BFF", "#FFFFFFFF", "#FF101420"]
                    Rectangle {
                        required property string modelData
                        width: 22
                        height: 22
                        radius: 11
                        color: modelData
                        border.width: Qt.colorEqual(overlay.ink, modelData) ? 3 : 1
                        border.color: Qt.colorEqual(overlay.ink, modelData) ? Theme.accentHover : Theme.border
                        MouseArea { anchors.fill: parent; onClicked: overlay.ink = parent.modelData }
                    }
                }
                Slider {
                    Layout.preferredWidth: 90
                    from: 2
                    to: 16
                    value: overlay.thickness
                    focusPolicy: Qt.NoFocus
                    onMoved: overlay.thickness = value
                }
                CheckBox {
                    text: qsTr("Desvanecer")
                    checked: overlay.fading
                    focusPolicy: Qt.NoFocus
                    onToggled: overlay.fading = checked
                }
                Button { text: qsTr("Deshacer"); focusPolicy: Qt.NoFocus; enabled: overlay.strokes.length > 0; onClicked: overlay.undo() }
                Button { text: qsTr("Borrar"); focusPolicy: Qt.NoFocus; enabled: overlay.strokes.length > 0; onClicked: overlay.clear() }
                Button { text: qsTr("Cerrar"); focusPolicy: Qt.NoFocus; onClicked: tools.close() }
            }
            Text {
                visible: tools.recorder.recordingWindow
                color: Theme.danger
                font.pixelSize: Theme.fontSmall
                text: qsTr("Se está grabando una ventana: las anotaciones no saldrán en la grabación.")
            }
        }
    }
}
