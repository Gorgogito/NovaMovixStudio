import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Reiluminación del clip (pestaña «Clip»): una luz virtual sobre el relieve que sale de la profundidad
// estimada por IA.
ColumnLayout {
    id: panel

    required property ProjectController project
    property AiController ai: null
    property var info: ({})
    readonly property var light: info.relight ?? ({})
    readonly property bool analyzed: light.analyzed === true

    function set(key, value) {
        const v = {}
        v[key] = value
        panel.project.setRelightOptions(panel.info.clipId, v)
    }

    spacing: 6

    ColorDialog {
        id: colorDialog
        onAccepted: {
            panel.set("color", selectedColor.toString())
            panel.project.endInteraction()
        }
    }

    Text {
        Layout.topMargin: 10
        text: qsTr("Reiluminar")
        color: Theme.accentHover
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
    }
    Button {
        Layout.fillWidth: true
        visible: !panel.analyzed
        enabled: panel.ai !== null && !panel.ai.busy
        text: qsTr("Analizar la profundidad del clip")
        focusPolicy: Qt.NoFocus
        ToolTip.visible: hovered
        ToolTip.delay: 600
        ToolTip.text: qsTr("La IA (Depth Anything V2 Small, 99 MB la primera vez) estima qué está cerca y qué lejos; con eso se coloca una luz virtual. Tarda unos segundos por segundo de video.")
        onClicked: panel.ai.relight()
    }
    RowLayout {
        Layout.fillWidth: true
        visible: panel.analyzed
        CheckBox {
            Layout.fillWidth: true
            text: qsTr("Luz virtual")
            checked: panel.light.enabled ?? true
            focusPolicy: Qt.NoFocus
            onToggled: panel.set("enabled", checked)
        }
        Button {
            visible: panel.ai !== null
            enabled: visible && !panel.ai.busy
            text: qsTr("Volver a analizar")
            focusPolicy: Qt.NoFocus
            onClicked: panel.ai.relight()
        }
        Button {
            text: qsTr("Quitar")
            focusPolicy: Qt.NoFocus
            onClicked: panel.project.removeRelight(panel.info.clipId)
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: panel.analyzed
        spacing: 6
        SliderRow {
            label: qsTr("Dirección de la luz (0° derecha, 90° arriba)")
            from: 0; to: 360; defaultValue: 315; displayScale: 1; suffix: "°"
            value: panel.light.azimuth ?? 315
            onMoved: (v) => panel.set("azimuth", v)
            onReleased: panel.project.endInteraction()
        }
        SliderRow {
            label: qsTr("Altura de la luz (90° = de frente)")
            from: 5; to: 90; defaultValue: 45; displayScale: 1; suffix: "°"
            value: panel.light.elevation ?? 45
            onMoved: (v) => panel.set("elevation", v)
            onReleased: panel.project.endInteraction()
        }
        SliderRow {
            label: qsTr("Intensidad (negativa: luz inversa)")
            from: -1; to: 1; defaultValue: 0.6; suffix: "%"
            value: panel.light.intensity ?? 0.6
            onMoved: (v) => panel.set("intensity", v)
            onReleased: panel.project.endInteraction()
        }
        SliderRow {
            label: qsTr("Relieve")
            from: 0; to: 1; defaultValue: 0.5; suffix: "%"
            value: panel.light.relief ?? 0.5
            onMoved: (v) => panel.set("relief", v)
            onReleased: panel.project.endInteraction()
        }
        RowLayout {
            Layout.fillWidth: true
            Text { text: qsTr("Color de la luz"); color: Theme.textMuted; font.pixelSize: Theme.fontSmall + 1; Layout.fillWidth: true }
            Rectangle {
                width: 44; height: 22; radius: 4
                color: panel.light.color ?? "#ffffffff"
                border.color: Theme.border
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        colorDialog.selectedColor = parent.color
                        colorDialog.open()
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("La luz se calcula con el relieve estimado, no con la escena real: sirve para dar volumen o cambiar la dirección de la luz, no para rehacer una toma. Se ve en la vista previa y en la exportación.")
        }
    }
}
