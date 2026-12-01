import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import MovixStudio
import "Format.js" as Format

// Controles flotantes de la grabación: siempre encima y fuera de las capturas de pantalla.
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

    required property ProjectController project
    readonly property var recorder: project.recorder
    signal annotateRequested()
    signal teleprompterRequested()

    // Sin ventana madre: no se minimiza con la principal.
    transientParent: null
    visible: recorder.state !== "idle"
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    width: content.implicitWidth + 24
    height: content.implicitHeight + 16
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + 12
    color: "#F0161A26"
    title: qsTr("Grabación")
    onVisibleChanged: if (visible) recorder.excludeFromCapture(bar)
    onClosing: (close) => { close.accepted = false; recorder.stop() }

    component Level: Rectangle {
        property real value: 0
        implicitWidth: 6
        implicitHeight: 26
        radius: 3
        color: Theme.background
        Rectangle { // de −60 a 0 dBFS
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height * (parent.value > 0 ? Math.max(0, Math.min(1, 1 + 20 * Math.log(parent.value) / Math.LN10 / 60)) : 0)
            radius: 3
            color: parent.value > 0.97 ? Theme.danger : Theme.clipAudio
        }
    }

    DragHandler { target: null; onActiveChanged: if (active) bar.startSystemMove() }

    RowLayout {
        id: content
        anchors.centerIn: parent
        spacing: 10
        Rectangle {
            width: 12; height: 12; radius: 6
            color: bar.recorder.state === "recording" ? Theme.danger : Theme.textMuted
        }
        Text {
            Layout.minimumWidth: 110
            color: Theme.text
            font.pixelSize: Theme.fontNormal
            font.bold: true
            text: bar.recorder.state === "countdown" ? qsTr("Empieza en %1…").arg(bar.recorder.countdown)
                  : bar.recorder.state === "preparing" ? qsTr("Preparando…")
                  : Format.duration(bar.recorder.seconds)
        }
        Level { value: bar.recorder.microphoneLevel }
        Level { value: bar.recorder.systemLevel }
        Button {
            text: qsTr("Anotar")
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Dibujar sobre la pantalla")
            onClicked: bar.annotateRequested()
        }
        Button {
            text: qsTr("Teleprompter")
            focusPolicy: Qt.NoFocus
            onClicked: bar.teleprompterRequested()
        }
        Button {
            enabled: bar.recorder.state === "recording"
            text: bar.recorder.markerCount > 0 ? qsTr("Marcador (%1)").arg(bar.recorder.markerCount) : qsTr("Marcador")
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: bar.recorder.hotkeys ? "Ctrl+Mayús+F10" : ""
            onClicked: bar.recorder.addMarker()
        }
        Button {
            enabled: bar.recorder.state === "recording"
            text: qsTr("Detener")
            highlighted: true
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: bar.recorder.hotkeys ? "Ctrl+Mayús+F9" : ""
            onClicked: bar.recorder.stop()
        }
        Button {
            text: qsTr("Descartar")
            focusPolicy: Qt.NoFocus
            onClicked: bar.recorder.cancel()
        }
    }
}
