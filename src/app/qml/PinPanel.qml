import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Seguimiento de plano del clip (pestaña «Clip»): el clip se pega a una pantalla, un cartel o una
// pared del video de debajo y la acompaña con perspectiva.
ColumnLayout {
    id: panel

    required property ProjectController project
    property AiController ai: null
    property var info: ({})
    readonly property var pin: info.pin ?? ({})
    readonly property bool tracked: pin.tracked === true

    spacing: 6

    Text {
        Layout.topMargin: 10
        text: qsTr("Pegar a un plano")
        color: Theme.accentHover
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
    }
    Button {
        Layout.fillWidth: true
        enabled: panel.ai !== null && !panel.ai.busy
        text: panel.tracked ? qsTr("Volver a seguir desde el cabezal") : qsTr("Seguir el plano de debajo desde el cabezal")
        focusPolicy: Qt.NoFocus
        ToolTip.visible: hovered
        ToolTip.delay: 600
        ToolTip.text: qsTr("Coloca antes este clip sobre la pantalla, el cartel o la pared del video de debajo y pon el cabezal ahí. El programa sigue ese plano hasta el final del clip y lo deforma con perspectiva para que se mantenga pegado.")
        onClicked: panel.ai.trackPlane()
    }
    RowLayout {
        Layout.fillWidth: true
        visible: panel.tracked
        CheckBox {
            Layout.fillWidth: true
            text: qsTr("Pegado al plano")
            checked: panel.pin.enabled ?? true
            focusPolicy: Qt.NoFocus
            onToggled: panel.project.setPinEnabled(panel.info.clipId, checked)
        }
        Button {
            text: qsTr("Quitar")
            focusPolicy: Qt.NoFocus
            onClicked: panel.project.removePin(panel.info.clipId)
        }
    }
    Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        wrapMode: Text.WordWrap
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
        text: panel.tracked ? qsTr("El clip sigue el plano en %n fotogramas. La posición, la escala y el giro del clip no cuentan mientras esté pegado. Si el plano se tapa o gira mucho, el seguimiento se pierde: divide el clip y vuelve a seguir desde esa parte.", "", panel.pin.frames ?? 0)
                            : qsTr("El seguimiento no usa modelos de IA. Funciona mejor con superficies con textura (no con una pared lisa) que no se tapen.")
    }
}
