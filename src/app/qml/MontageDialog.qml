import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Montaje al ritmo: reparte los clips de video seleccionados entre los pulsos marcados en la línea
// de tiempo, con un corte cada cierto número de pulsos.
Dialog {
    id: dlg

    required property ProjectController project
    required property AiController ai
    property var info: ({ beats: 0, clips: 0 })
    readonly property var steps: [1, 2, 4, 8]

    title: qsTr("Montaje al ritmo")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 460

    function refresh() { info = project.montageInfo() }
    onAboutToShow: refresh()
    Connections {
        target: dlg.project
        enabled: dlg.visible
        function onHistoryChanged() { dlg.refresh() }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Montar")
            highlighted: true
            enabled: dlg.info.beats >= 2 && dlg.info.clips > 0
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cancelar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }
    onAccepted: project.beatMontage(steps[every.currentIndex], repeat.checked, mute.checked)

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Pulsos marcados: %1 · Clips de video seleccionados: %2").arg(dlg.info.beats).arg(dlg.info.clips)
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            visible: dlg.info.beats < 2 || dlg.info.clips === 0
            text: qsTr("Primero selecciona el clip de música y usa «IA → Montaje → Marcar los pulsos» (o pon marcadores con Ctrl+M). Después selecciona los videos o imágenes que quieres montar.")
        }
        RowLayout {
            Label { text: qsTr("Un corte cada") }
            ComboBox {
                id: every
                Layout.preferredWidth: 160
                model: [qsTr("pulso"), qsTr("2 pulsos"), qsTr("4 pulsos"), qsTr("8 pulsos")]
                currentIndex: 1
            }
        }
        CheckBox {
            id: repeat
            checked: true
            text: qsTr("Repetir los clips hasta el último pulso")
        }
        CheckBox {
            id: mute
            checked: true
            text: qsTr("Silenciar el audio de los clips montados")
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Cada clip se usa por tramos, en orden; los seleccionados se sustituyen por el montaje. Se deshace en un paso.")
        }
    }
}
