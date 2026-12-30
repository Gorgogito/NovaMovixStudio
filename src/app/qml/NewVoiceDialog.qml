import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Voz propia: se aprende de una grabación corta y queda en la lista de «Texto a voz».
Dialog {
    id: dlg

    required property AiController ai
    property url sample

    title: qsTr("Nueva voz a partir de una muestra")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 520

    onAboutToShow: { sample = ""; nameField.text = ""; allowed.checked = false }
    onAccepted: ai.learnVoice(nameField.text, sample, allowed.checked)

    footer: DialogButtonBox {
        Button {
            text: qsTr("Crear voz")
            highlighted: true
            enabled: nameField.text.trim().length > 0 && dlg.sample.toString().length > 0 && allowed.checked && !dlg.ai.busy
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cancelar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    FileDialog {
        id: sampleDialog
        title: qsTr("Elegir la grabación")
        nameFilters: [qsTr("Audio y video (*.wav *.mp3 *.m4a *.ogg *.opus *.flac *.aac *.mp4 *.mov *.mkv)"), qsTr("Todos los archivos (*)")]
        onAccepted: dlg.sample = selectedFile
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 8
            Label { text: qsTr("Nombre") }
            TextField { id: nameField; Layout.fillWidth: true; maximumLength: 40; placeholderText: qsTr("Mi voz") }
            Label { text: qsTr("Grabación") }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    color: dlg.sample.toString().length > 0 ? Theme.text : Theme.textMuted
                    text: dlg.sample.toString().length > 0 ? decodeURIComponent(dlg.sample.toString().split("/").pop()) : qsTr("Sin elegir")
                }
                Button { text: qsTr("Elegir…"); onClicked: sampleDialog.open() }
            }
        }
        CheckBox {
            id: allowed
            Layout.fillWidth: true
            text: qsTr("Es mi voz, o tengo permiso de su dueño para imitarla")
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Usa entre 10 y 15 segundos hablando seguido, sin música ni eco. Todo se hace en esta computadora: se guarda un perfil de la voz, no la grabación. La voz imitada lee en español latinoamericano.")
        }
    }
}
