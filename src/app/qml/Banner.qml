import QtQuick
import MovixStudio

// Aviso no bloqueante en la parte superior de la ventana (información o error).
Rectangle {
    id: banner

    // Un error no lo tapa el aviso siguiente: ese espera a que se cierre o pase su tiempo.
    property var waiting: []
    function show(message, isError) {
        if (visible && error && message !== text.text) {
            if (waiting.length === 0 || waiting[waiting.length - 1].message !== message)
                waiting = waiting.concat([{ message: message, isError: isError }]).slice(-5)
            return
        }
        display(message, isError)
    }
    function next() {
        visible = false
        if (waiting.length === 0)
            return
        const first = waiting[0]
        waiting = waiting.slice(1)
        display(first.message, first.isError)
    }
    function display(message, isError) {
        text.text = message
        error = isError
        visible = true
        // Los mensajes largos se quedan el tiempo de leerlos.
        hideTimer.interval = Math.max(isError ? 9000 : 5000, message.length * 60)
        hideTimer.restart()
    }

    property bool error: false

    z: 100
    visible: false
    width: Math.min(parent.width - 48, text.implicitWidth + 40)
    height: text.implicitHeight + 20
    radius: Theme.radius
    color: error ? Theme.dangerSurface : Theme.noticeSurface
    border.color: error ? Theme.danger : Theme.accent

    Text {
        id: text
        anchors.centerIn: parent
        width: parent.width - 32
        color: Theme.text
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
    }
    MouseArea {
        anchors.fill: parent
        onClicked: banner.next()
    }
    Timer {
        id: hideTimer
        onTriggered: banner.next()
    }
}
