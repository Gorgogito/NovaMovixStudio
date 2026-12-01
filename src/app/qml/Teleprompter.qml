import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

// Teleprompter: el guion avanza solo en una ventana siempre encima, que no sale en las capturas de
// pantalla. Espacio: avanzar o pausar; rueda o flechas: moverse; Inicio: volver al principio.
ApplicationWindow {
    id: prompter

    palette { // el tema oscuro de la aplicación
        window: "#161920"
        windowText: "#E8EAF0"
        base: "#1D2129"
        text: "#E8EAF0"
        button: "#1D2129"
        buttonText: "#E8EAF0"
        highlight: "#7C6CFF"
        highlightedText: "#FFFFFF"
        mid: "#2A2F3A"
        dark: "#0F1115"
        light: "#262B35"
    }

    property var recorder: null // RecordController (o nada, en las pruebas)
    property bool playing: false
    property bool editing: false
    property alias text: saved.text
    property alias speed: saved.speed   // líneas por minuto
    property alias fontSize: saved.fontSize
    property alias mirrored: saved.mirrored
    property alias followRecording: saved.followRecording
    // Desplazamiento del guion en píxeles y hasta dónde llega.
    property alias position: view.contentY
    readonly property real end: Math.max(0, view.contentHeight - view.height)
    readonly property real pixelsPerSecond: speed * script.lineSpacing / 60

    function open() {
        editing = text.trim() === ""
        show()
        raise()
        requestActivate()
    }
    function toggle() {
        if (editing)
            editing = false
        if (!playing && position >= end - 1)
            position = 0
        playing = !playing
    }
    function restart() { position = 0 }
    function move(lines) { position = Math.max(0, Math.min(end, position + lines * script.lineSpacing)) }
    // Lo que avanza en `seconds` (lo llama cada fotograma; separado para poder probarlo).
    function advance(seconds) {
        if (!playing)
            return
        exact = Math.abs(exact - position) > 2 ? position : exact // lo movieron a mano
        exact = Math.min(end, exact + pixelsPerSecond * seconds)
        position = exact
        if (exact >= end)
            playing = false
    }
    property real exact: 0 // posición sin redondear (a poca velocidad avanza menos de un píxel)

    title: qsTr("Teleprompter")
    flags: Qt.Window | Qt.WindowStaysOnTopHint
    transientParent: null // no se minimiza con la ventana principal
    width: 640
    height: 420
    minimumWidth: 420
    minimumHeight: 220
    color: "#0B0D14"
    onVisibleChanged: {
        if (!visible)
            playing = false
        else if (recorder)
            recorder.excludeFromCapture(prompter)
    }
    onEditingChanged: if (editing) playing = false

    Settings {
        id: saved
        category: "teleprompter"
        property string text
        property real speed: 30
        property int fontSize: 40
        property bool mirrored: false
        property bool followRecording: true
    }
    Connections {
        target: prompter.recorder
        enabled: prompter.recorder !== null
        function onStateChanged() { // empieza y para con la grabación
            if (!prompter.visible || !prompter.followRecording || prompter.editing)
                return
            if (prompter.recorder.state === "recording" && !prompter.playing)
                prompter.toggle()
            else if (prompter.recorder.state === "idle")
                prompter.playing = false
        }
    }
    FrameAnimation {
        running: prompter.playing && prompter.visible
        onTriggered: prompter.advance(Math.min(0.1, frameTime))
    }

    Shortcut { sequence: "Space"; enabled: !prompter.editing; onActivated: prompter.toggle() }
    Shortcut { sequence: "Up"; enabled: !prompter.editing; onActivated: prompter.move(-1) }
    Shortcut { sequence: "Down"; enabled: !prompter.editing; onActivated: prompter.move(1) }
    Shortcut { sequence: "Home"; enabled: !prompter.editing; onActivated: prompter.restart() }

    FileDialog {
        id: fileDialog
        title: qsTr("Abrir guion")
        nameFilters: [qsTr("Texto") + " (*.txt *.md)", qsTr("Todos los archivos") + " (*)"]
        onAccepted: {
            const loaded = prompter.recorder.readTextFile(selectedFile)
            if (loaded !== "") {
                prompter.text = loaded
                prompter.restart()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        ToolBar {
            Layout.fillWidth: true
            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 0
                RowLayout {
                    Button {
                        text: prompter.playing ? qsTr("Pausar") : qsTr("Empezar")
                        highlighted: true
                        enabled: prompter.text !== ""
                        focusPolicy: Qt.NoFocus
                        onClicked: prompter.toggle()
                    }
                    Button { text: qsTr("Al principio"); focusPolicy: Qt.NoFocus; onClicked: prompter.restart() }
                    Button {
                        text: prompter.editing ? qsTr("Listo") : qsTr("Editar guion")
                        focusPolicy: Qt.NoFocus
                        onClicked: prompter.editing = !prompter.editing
                    }
                    Button {
                        visible: prompter.recorder !== null
                        text: qsTr("Abrir…")
                        focusPolicy: Qt.NoFocus
                        onClicked: fileDialog.open()
                    }
                    Item { Layout.fillWidth: true }
                    CheckBox {
                        text: qsTr("Espejo")
                        checked: prompter.mirrored
                        focusPolicy: Qt.NoFocus
                        onToggled: prompter.mirrored = checked
                    }
                }
                RowLayout {
                    Label { text: qsTr("Velocidad") }
                    Slider {
                        Layout.fillWidth: true
                        from: 5
                        to: 120
                        value: prompter.speed
                        focusPolicy: Qt.NoFocus
                        onMoved: prompter.speed = value
                    }
                    Label { text: qsTr("Letra") }
                    Slider {
                        Layout.fillWidth: true
                        from: 18
                        to: 96
                        stepSize: 1
                        value: prompter.fontSize
                        focusPolicy: Qt.NoFocus
                        onMoved: prompter.fontSize = value
                    }
                    CheckBox {
                        text: qsTr("Seguir la grabación")
                        checked: prompter.followRecording
                        focusPolicy: Qt.NoFocus
                        onToggled: prompter.followRecording = checked
                    }
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            visible: prompter.editing
            TextArea {
                text: prompter.text
                placeholderText: qsTr("Escribe o pega aquí tu guion")
                wrapMode: TextEdit.Wrap
                font.pixelSize: 16
                color: "white"
                onTextChanged: if (activeFocus) prompter.text = text
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !prompter.editing
            Flickable {
                id: view
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                clip: true
                contentWidth: width
                // Aire arriba para que la primera línea empiece en la guía, y abajo para que la
                // última llegue hasta ella.
                contentHeight: script.contentHeight + height
                boundsBehavior: Flickable.StopAtBounds
                transform: Scale {
                    origin.x: view.width / 2
                    xScale: prompter.mirrored ? -1 : 1
                }
                Text {
                    id: script
                    readonly property real lineSpacing: lineCount > 0 ? contentHeight / lineCount : font.pixelSize * 1.3
                    y: view.height / 3
                    width: view.width
                    text: prompter.text
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: "white"
                    font.pixelSize: prompter.fontSize
                    textFormat: Text.PlainText
                }
            }
            Rectangle { // la guía de lectura
                y: parent.height / 3 + script.lineSpacing / 2
                x: 6
                width: 10
                height: 3
                color: "#FFD23F"
            }
            Rectangle {
                y: parent.height / 3 + script.lineSpacing / 2
                x: parent.width - width - 6
                width: 10
                height: 3
                color: "#FFD23F"
            }
        }
    }
}
