import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Crear efectos de sonido a partir de una descripción. Las propuestas se escuchan aquí y solo las que se
// añaden se guardan junto al proyecto.
Dialog {
    id: dlg

    required property AiController ai
    required property ProjectController project

    readonly property int steps: qualityCombo.currentIndex === 0 ? 30 : 100
    readonly property double downloadMB: {
        ai.models // se recalcula al instalar o quitar modelos
        return ai.pendingDownloadMB("moss-soundeffect-v2") + (englishCheck.checked ? 0 : ai.pendingDownloadMB("opus-mt-es-en"))
    }
    readonly property double estimate: 12 + 1.2 * steps * countBox.value // medido en una RTX 3050; a ratos va a la mitad

    function minutes(seconds) { return (Math.max(1, Math.round(seconds / 30)) / 2).toLocaleString(Qt.locale(), "f", seconds >= 285 ? 0 : 1) }

    title: qsTr("Crear efecto de sonido")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(760, parent ? parent.width - 40 : 760)
    closePolicy: Popup.CloseOnEscape
    onOpened: textArea.forceActiveFocus()
    onClosed: proposals.stop()

    footer: DialogButtonBox {
        Button {
            text: dlg.downloadMB > 0 ? qsTr("Descargar y crear") : qsTr("Crear")
            highlighted: true
            enabled: !dlg.ai.busy && textArea.text.trim() !== ""
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                proposals.stop()
                dlg.ai.createSounds({ text: textArea.text, english: englishCheck.checked, seconds: secondsBox.value, count: countBox.value, steps: dlg.steps })
            }
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 8
            Label { text: qsTr("Sonido"); Layout.alignment: Qt.AlignTop }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                TextArea {
                    id: textArea
                    wrapMode: TextArea.Wrap
                    placeholderText: qsTr("Una puerta vieja de madera cruje y se cierra de golpe")
                    background: Rectangle { color: Theme.surface; border.color: textArea.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                }
            }
            Item { implicitWidth: 1; implicitHeight: 1 }
            CheckBox { id: englishCheck; text: qsTr("Lo escribí en inglés (no traducir)") }
            Label { text: qsTr("Duración (segundos)") }
            RowLayout {
                spacing: 12
                SpinBox { id: secondsBox; from: 1; to: 30; value: 5; editable: true }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("Propuestas") }
                SpinBox { id: countBox; from: 1; to: 3; value: 2 }
            }
            Label { text: qsTr("Calidad") }
            ComboBox { id: qualityCombo; Layout.fillWidth: true; model: [qsTr("Normal"), qsTr("Máxima (el triple de tiempo y casi sin diferencia)")] }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Se crea en esta computadora y usa unos 5,4 GB de la tarjeta gráfica. Con una RTX 3050 tarda entre %1 y %2 minutos, dure lo que dure el sonido.")
                      .arg(dlg.minutes(dlg.estimate)).arg(dlg.minutes(dlg.estimate * 2.2))
        }
        Label {
            Layout.fillWidth: true
            visible: dlg.downloadMB > 0
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontSmall + 1
            text: qsTr("Se descargarán modelos (%1 MB). El de sonidos es MOSS-SoundEffect v2, con licencia Apache 2.0: puedes usar los sonidos también en videos comerciales.").arg(Math.round(dlg.downloadMB))
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dlg.ai.busy
            Label { text: dlg.ai.status; elide: Text.ElideRight; Layout.maximumWidth: 320 }
            ProgressBar { Layout.fillWidth: true; value: Math.max(0, dlg.ai.progress); indeterminate: dlg.ai.progress < 0 }
            Button { text: qsTr("Cancelar"); flat: true; onClicked: dlg.ai.cancel() }
        }

        AudioProposals {
            id: proposals
            ai: dlg.ai
            project: dlg.project
            tunes: dlg.ai.generatedSounds
            onAddRequested: index => dlg.ai.addGeneratedSound(index)
        }
        // La traducción a la vista: si salió mal, se nota por qué el sonido no es el esperado.
        Label {
            Layout.fillWidth: true
            visible: dlg.ai.generatedSounds.length > 0 && dlg.ai.soundPrompt !== ""
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            textFormat: Text.PlainText
            text: qsTr("Se pidió en inglés: «%1»").arg(dlg.ai.soundPrompt)
        }
    }
}
