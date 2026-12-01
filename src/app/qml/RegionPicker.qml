import QtQuick
import QtQuick.Window
import MovixStudio

// Elegir arrastrando la parte de una pantalla que se graba. Escape cancela.
Window {
    id: picker

    // La pantalla de RecordController.sources().monitors (píxeles físicos).
    property var monitor
    signal picked(var region) // [x, y, ancho, alto] en fracciones
    signal done()

    transientParent: null // se muestra con la ventana principal oculta

    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"

    function choose(m) {
        monitor = m
        // Qt conserva en píxeles físicos la esquina de cada pantalla.
        const found = Qt.application.screens.find(s => s.virtualX === m.x && s.virtualY === m.y) ?? Qt.application.screens[0]
        screen = found
        x = found.virtualX
        y = found.virtualY
        width = found.width
        height = found.height
        selection.width = 0
        selection.height = 0
        showFullScreen()
        requestActivate()
    }
    function finish() {
        hide()
        done()
    }

    Rectangle { anchors.fill: parent; color: "#40000000" }
    Rectangle {
        id: selection
        color: "#307C6CFF"
        border.color: "white"
        border.width: 2
        visible: width > 0 && height > 0
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 40
        color: "white"
        font.pixelSize: 20
        font.bold: true
        style: Text.Outline
        styleColor: "black"
        text: qsTr("Arrastra para elegir la región que se grabará. Escape cancela.")
    }
    Item {
        focus: true
        Keys.onEscapePressed: picker.finish()
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.CrossCursor
        property point origin
        onPressed: (m) => {
            origin = Qt.point(m.x, m.y)
            selection.width = 0
            selection.height = 0
        }
        onPositionChanged: (m) => {
            const px = Math.max(0, Math.min(width, m.x)), py = Math.max(0, Math.min(height, m.y))
            selection.x = Math.min(origin.x, px)
            selection.y = Math.min(origin.y, py)
            selection.width = Math.abs(px - origin.x)
            selection.height = Math.abs(py - origin.y)
        }
        onReleased: {
            // Una región diminuta es un clic suelto: se sigue esperando.
            if (selection.width < 16 || selection.height < 16)
                return
            picker.picked([selection.x / width, selection.y / height, selection.width / width, selection.height / height])
            picker.finish()
        }
    }
}
