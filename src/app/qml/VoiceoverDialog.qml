import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Grabar voz en off desde el cabezal, viendo el video. No es modal: deja ver el visor.
Dialog {
    id: dlg

    required property ProjectController project
    readonly property var voice: project.voiceover
    property int countdown: 0
    readonly property bool busy: voice.recording || countdown > 0

    title: qsTr("Grabar voz en off")
    modal: false
    width: 400
    x: parent ? parent.width - width - 16 : 0
    y: parent ? parent.height - height - 16 : 0
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    onAboutToShow: microphones.model = [qsTr("Micrófono predeterminado")].concat(voice.devices())
    onClosed: {
        countdown = 0
        voice.stop()
    }

    function record() {
        voice.start(microphones.currentIndex <= 0 ? "" : microphones.currentText, mute.checked)
    }

    Timer {
        interval: 1000
        repeat: true
        running: dlg.countdown > 0
        onTriggered: {
            if (--dlg.countdown === 0)
                dlg.record()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        ComboBox {
            id: microphones
            Layout.fillWidth: true
            enabled: !dlg.busy
            focusPolicy: Qt.NoFocus
        }
        CheckBox {
            id: mute
            enabled: !dlg.busy
            checked: true
            focusPolicy: Qt.NoFocus
            text: qsTr("Silenciar el proyecto mientras grabo")
        }
        CheckBox {
            id: delay
            enabled: !dlg.busy
            checked: true
            focusPolicy: Qt.NoFocus
            text: qsTr("Cuenta regresiva de 3 segundos")
        }
        // Nivel del micrófono, de −60 a 0 dBFS.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 8
            radius: 4
            color: Theme.background
            Rectangle {
                width: parent.width * (dlg.voice.recording && dlg.voice.level > 0
                                       ? Math.max(0, Math.min(1, 1 + 20 * Math.log(dlg.voice.level) / Math.LN10 / 60)) : 0)
                height: parent.height
                radius: 4
                color: dlg.voice.level > 0.97 ? Theme.danger : Theme.clipAudio
            }
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: dlg.countdown > 0 ? qsTr("Empieza en %1…").arg(dlg.countdown)
                  : dlg.voice.recording ? qsTr("Grabando · %1").arg(Format.duration(dlg.voice.seconds))
                  : qsTr("La voz se coloca desde el cabezal.")
            color: dlg.voice.recording ? Theme.danger : Theme.textMuted
            font.pixelSize: Theme.fontNormal
        }
        Text {
            Layout.fillWidth: true
            visible: !mute.checked
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Con el sonido del proyecto activo, usa audífonos para que el micrófono no lo recoja.")
        }
    }

    footer: DialogButtonBox {
        Button {
            visible: !dlg.busy
            text: qsTr("Grabar")
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: delay.checked ? dlg.countdown = 3 : dlg.record()
        }
        Button {
            visible: dlg.voice.recording
            text: qsTr("Detener y colocar")
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: { dlg.voice.stop(); dlg.close() }
        }
        Button {
            text: dlg.busy ? qsTr("Descartar") : qsTr("Cerrar")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                dlg.countdown = 0
                if (dlg.voice.recording)
                    dlg.voice.cancel()
                else
                    dlg.close()
            }
        }
    }
}
