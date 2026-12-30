import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import MovixStudio

// Cabecera de una pista: nombre y conmutadores de visibilidad, sonido y bloqueo.
Rectangle {
    id: header

    required property var trackId
    required property string name
    required property string kind
    required property bool muted
    required property bool hidden
    required property bool locked
    required property int trackIndex
    property ProjectController project
    property int trackHeight: 56
    property int kindCount: 1
    // En video, la fila de arriba es la pista siguiente; en audio, la anterior.
    readonly property bool canMoveUp: kind === "video" ? trackIndex < kindCount - 1 : trackIndex > 0
    readonly property bool canMoveDown: kind === "video" ? trackIndex > 0 : trackIndex < kindCount - 1

    function startRename() {
        nameField.text = name
        nameField.visible = true
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    width: parent ? parent.width : 160
    height: trackHeight
    color: Theme.surface

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.border
    }
    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: Theme.border
    }

    component Toggle: IconButton {
        property bool on: false
        size: 26
        icon.color: on ? Theme.clipSelected : Theme.textMuted
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 6
        spacing: 2

        IconImage {
            source: "qrc:/qt/qml/MovixStudio/icons/" + (header.kind === "video" ? "film" : "music") + ".svg"
            sourceSize: Qt.size(16, 16)
            color: Theme.textMuted
        }
        Text {
            text: header.name
            color: Theme.text
            font.pixelSize: Theme.fontNormal
            font.bold: true
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 1 // sin ancho implícito: el nombre largo se recorta, no empuja los botones
            Layout.leftMargin: 6
        }
        Toggle {
            visible: header.kind === "video"
            iconName: header.hidden ? "eye-off" : "eye"
            on: header.hidden
            tip: header.hidden ? qsTr("Mostrar pista") : qsTr("Ocultar pista")
            onClicked: header.project.setTrackFlag(header.trackId, "hidden", !header.hidden)
        }
        Toggle {
            iconName: header.muted ? "volume-mute" : "volume"
            on: header.muted
            tip: header.muted ? qsTr("Activar sonido de la pista") : qsTr("Silenciar pista")
            onClicked: header.project.setTrackFlag(header.trackId, "muted", !header.muted)
        }
        Toggle {
            iconName: header.locked ? "lock" : "lock-open"
            on: header.locked
            tip: header.locked ? qsTr("Desbloquear pista") : qsTr("Bloquear pista")
            onClicked: header.project.setTrackFlag(header.trackId, "locked", !header.locked)
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        z: -1
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton)
                menu.popup()
        }
        onDoubleClicked: (mouse) => {
            if (mouse.button === Qt.LeftButton)
                header.startRename()
        }
    }
    TextField {
        id: nameField
        visible: false
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 6
        anchors.verticalCenter: parent.verticalCenter
        maximumLength: 60
        function finish(accept) {
            if (!visible)
                return
            visible = false // antes de soltar el foco: al perderlo volvería a entrar
            focus = false   // si no, oculto, se quedaría con las teclas de los atajos
            if (accept)
                header.project.renameTrack(header.trackId, text)
        }
        onAccepted: finish(true)
        onActiveFocusChanged: if (!activeFocus) finish(true)
        Keys.onEscapePressed: finish(false)
    }
    Menu {
        id: menu
        MenuItem { text: qsTr("Renombrar…"); onTriggered: Qt.callLater(header.startRename) }
        MenuItem { text: qsTr("Subir pista"); enabled: header.canMoveUp; onTriggered: header.project.moveTrack(header.trackId, true) }
        MenuItem { text: qsTr("Bajar pista"); enabled: header.canMoveDown; onTriggered: header.project.moveTrack(header.trackId, false) }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Eliminar pista")
            enabled: header.kindCount > 1 && !header.locked
            onTriggered: header.project.removeTrack(header.trackId)
        }
    }
}
