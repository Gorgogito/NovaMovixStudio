import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Texto a voz (en local): el audio generado se coloca en el cabezal.
Dialog {
    id: dlg

    required property AiController ai
    readonly property var voice: ai.voices[voiceCombo.currentIndex] ?? { id: "", own: false, model: "", installed: true }
    readonly property double downloadMB: {
        ai.models // se recalcula al instalar o quitar modelos
        const whisper = voice.own ? ai.pendingDownloadMB("whisper-base") : 0
        return voice.own ? whisper : voice.model ? ai.pendingDownloadMB(voice.model) : 0
    }
    readonly property bool missingModel: voice.own && !voice.installed
    // La voz recién creada queda elegida.
    function chooseVoice(id) {
        voiceCombo.currentIndex = Math.max(0, ai.voices.findIndex(v => v.id === id))
    }

    title: qsTr("Texto a voz")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 520

    footer: DialogButtonBox {
        Button {
            text: dlg.downloadMB > 0 ? qsTr("Descargar y generar") : qsTr("Generar")
            highlighted: true
            enabled: textArea.text.trim().length > 0 && !dlg.missingModel && !dlg.ai.busy
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cancelar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }
    onAccepted: ai.speak(textArea.text, voice.id, speedSlider.value)

    NewVoiceDialog { id: newVoiceDialog; ai: dlg.ai; onAccepted: dlg.close() }
    Dialog {
        id: removeDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 400
        title: qsTr("Quitar voz")
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: { dlg.ai.removeVoice(dlg.voice.id); voiceCombo.currentIndex = 0 }
        Label { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("«%1» irá a la papelera. Los audios ya generados no cambian.").arg(dlg.voice.name ?? "") }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            TextArea {
                id: textArea
                wrapMode: TextArea.Wrap
                placeholderText: qsTr("Escribe el texto que se leerá en voz alta…")
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 3
            columnSpacing: 12
            Label { text: qsTr("Voz") }
            ComboBox {
                id: voiceCombo
                Layout.fillWidth: true
                model: dlg.ai.voices
                textRole: "name"
            }
            RowLayout {
                Button { text: qsTr("Nueva…"); enabled: !dlg.ai.busy; onClicked: newVoiceDialog.open() }
                Button { text: qsTr("Quitar"); visible: dlg.voice.own; onClicked: removeDialog.open() }
            }
            Label { text: qsTr("Velocidad"); visible: !dlg.voice.own }
            Slider { id: speedSlider; visible: !dlg.voice.own; Layout.fillWidth: true; from: 0.6; to: 1.6; stepSize: 0.05; value: 1.0 }
            Label { visible: !dlg.voice.own; text: speedSlider.value.toLocaleString(Qt.locale(), "f", 2) + "×"; Layout.minimumWidth: 44 }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: dlg.missingModel ? Theme.danger : Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: dlg.missingModel
                  ? qsTr("Falta el modelo «Chatterbox LatAm». No se descarga: copia su carpeta desde otra computadora (IA → Modelos → Abrir carpeta) o prepáralo con scripts/preparar-voz-imitada.ps1.")
                  : (dlg.voice.own
                     ? qsTr("Cada frase se escucha y, si faltan o sobran palabras, se repite. Tarda más o menos lo que dura el audio y usa unos 5,5 GB de la tarjeta gráfica. Avisa a tu público si la voz es generada.")
                     : qsTr("La voz se genera en esta computadora y se añade en el cabezal, en una pista de audio libre."))
                    + (dlg.downloadMB > 0 ? " " + qsTr("Se descargarán modelos (%1 MB).").arg(Math.round(dlg.downloadMB)) : "")
        }
    }
}
