import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Caras pixeladas del clip (pestaña «Clip»): intensidad, margen y cuáles se tapan.
ColumnLayout {
    id: panel

    required property ProjectController project
    property AiController ai: null
    property var info: ({})
    readonly property var faces: info.faces ?? ({})
    readonly property var tracks: faces.tracks ?? []
    readonly property bool retouch: faces.retouch === true

    function set(key, value) {
        const v = {}
        v[key] = value
        panel.project.setFaceOptions(panel.info.clipId, v)
    }

    spacing: 6

    Text {
        Layout.topMargin: 10
        text: panel.retouch ? qsTr("Retoque de caras") : qsTr("Caras pixeladas")
        color: Theme.accentHover
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
    }
    Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        visible: panel.faces.outdated === true
        wrapMode: Text.WordWrap
        color: Theme.danger
        font.pixelSize: Theme.fontSmall + 1
        text: qsTr("Parte de este clip no se ha analizado: en ese tramo las caras se ven.")
    }
    RowLayout {
        Layout.fillWidth: true
        CheckBox {
            Layout.fillWidth: true
            text: panel.retouch ? qsTr("Retocar") : qsTr("Pixelar")
            checked: panel.faces.enabled ?? true
            focusPolicy: Qt.NoFocus
            onToggled: panel.set("enabled", checked)
        }
        Button {
            visible: panel.ai !== null
            enabled: visible && !panel.ai.busy
            text: qsTr("Volver a analizar")
            focusPolicy: Qt.NoFocus
            onClicked: panel.ai.reanalyzeFaces()
        }
        Button {
            text: qsTr("Quitar")
            focusPolicy: Qt.NoFocus
            onClicked: panel.project.removeFaceBlur(panel.info.clipId)
        }
    }
    SliderRow {
        visible: panel.retouch
        label: qsTr("Suavizado de la piel")
        from: 0; to: 1; defaultValue: 0.6; suffix: "%"
        value: panel.faces.smooth ?? 0.6
        onMoved: (v) => panel.set("smooth", v)
        onReleased: panel.project.endInteraction()
    }
    SliderRow {
        visible: panel.retouch
        label: qsTr("Reducción de brillos")
        from: 0; to: 1; defaultValue: 0.5; suffix: "%"
        value: panel.faces.shine ?? 0.5
        onMoved: (v) => panel.set("shine", v)
        onReleased: panel.project.endInteraction()
    }
    SliderRow {
        visible: !panel.retouch
        label: qsTr("Cuadros por cara (menos oculta más)")
        from: 3; to: 24; defaultValue: 7; displayScale: 1
        value: panel.faces.blocks ?? 7
        onMoved: (v) => panel.set("blocks", Math.round(v))
        onReleased: panel.project.endInteraction()
    }
    SliderRow {
        label: qsTr("Margen alrededor de la cara")
        from: 0; to: 1; defaultValue: 0.3; suffix: "%"
        value: panel.faces.margin ?? 0.3
        onMoved: (v) => panel.set("margin", v)
        onReleased: panel.project.endInteraction()
    }
    Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        wrapMode: Text.WordWrap
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
        text: panel.retouch ? qsTr("Desmarca las caras que no deban retocarse. «Ver» lleva el cabezal a cada una. El retoque solo afecta a los tonos de piel dentro de la cara.")
                            : qsTr("Desmarca las caras que deban verse. «Ver» lleva el cabezal a cada una. Revisa el video completo antes de publicarlo: la detección puede fallar.")
    }
    Repeater {
        model: panel.tracks.length
        RowLayout {
            id: row
            required property int index
            readonly property var face: panel.tracks[index] ?? ({ index: 0, from: 0, to: 0, hidden: true })
            Layout.fillWidth: true
            CheckBox {
                Layout.fillWidth: true
                text: panel.faces.still ? qsTr("Cara %1").arg(row.index + 1)
                                        : qsTr("Cara %1 · %2 – %3").arg(row.index + 1).arg(Format.duration(row.face.from)).arg(Format.duration(row.face.to))
                checked: row.face.hidden
                focusPolicy: Qt.NoFocus
                onToggled: panel.project.setFaceHidden(panel.info.clipId, row.face.index, checked)
            }
            Button {
                text: qsTr("Ver")
                focusPolicy: Qt.NoFocus
                onClicked: panel.project.showFace(panel.info.clipId, row.face.index)
            }
        }
    }
}
