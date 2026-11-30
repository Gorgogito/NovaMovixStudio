import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Atenuar la música bajo la voz: detecta la voz (Silero VAD, en local) en lo demás que suena y baja
// los clips seleccionados mientras se habla.
Dialog {
    id: dlg

    required property AiController ai

    title: qsTr("Atenuar la música bajo la voz")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 460
    property double downloadMB: 0

    onAboutToShow: downloadMB = ai.pendingDownloadMB("")

    footer: DialogButtonBox {
        Button {
            text: qsTr("Atenuar")
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cancelar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }
    onAccepted: ai.duckMusic(reduction.value, fade.value)

    GridLayout {
        anchors.fill: parent
        columns: 3
        columnSpacing: 12
        rowSpacing: 10

        Label { text: qsTr("Bajar la música") }
        Slider { id: reduction; Layout.fillWidth: true; from: 3; to: 30; stepSize: 1; value: 12 }
        Label { text: qsTr("%1 dB").arg(reduction.value); Layout.minimumWidth: 52 }

        Label { text: qsTr("Transición") }
        Slider { id: fade; Layout.fillWidth: true; from: 0.1; to: 2; stepSize: 0.1; value: 0.4 }
        Label { text: qsTr("%1 s").arg(fade.value.toLocaleString(Qt.locale(), "f", 1)) }

        Label {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Selecciona antes los clips de música. Su volumen no cambia: la atenuación se guarda aparte, se puede quitar en las propiedades del clip y al repetirlo se sustituye.")
                  + (dlg.downloadMB > 0 ? " " + qsTr("Se descargará el modelo de detección de voz (%1 MB).").arg(dlg.downloadMB.toLocaleString(Qt.locale(), "f", 1)) : "")
        }
    }
}
