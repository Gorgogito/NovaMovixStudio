import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Clips cortos automáticos: busca en el clip seleccionado los mejores tramos (por lo que suena y se
// dice) y saca una copia de cada elegido después del final de la línea de tiempo.
Dialog {
    id: dlg

    required property ProjectController project
    required property AiController ai
    readonly property var lengths: [15, 30, 45, 60, 90]
    property var chosen: ({})

    title: qsTr("Clips cortos automáticos")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 560
    height: Math.min(560, Overlay.overlay ? Overlay.overlay.height - 80 : 560)

    function chosenIndexes() {
        const out = []
        for (const item of ai.shorts)
            if (chosen[item.index] !== false)
                out.push(item.index)
        return out
    }
    onClosed: ai.cancelShorts()

    footer: DialogButtonBox {
        Button {
            text: qsTr("Sacar a la línea de tiempo")
            highlighted: true
            enabled: !dlg.ai.findingShorts && dlg.chosenIndexes().length > 0
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }
    onAccepted: ai.createShorts(chosenIndexes())

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Selecciona en la línea de tiempo un clip largo con audio. Se eligen los tramos donde más se habla o suena, y se cortan en pausas o finales de frase. El clip original no cambia.")
        }
        RowLayout {
            spacing: 8
            Label { text: qsTr("Duración") }
            ComboBox {
                id: length
                Layout.preferredWidth: 110
                model: dlg.lengths.map(s => qsTr("%1 s").arg(s))
                currentIndex: 1
            }
            Label { text: qsTr("Cuántos") }
            SpinBox {
                id: count
                from: 1; to: 10; value: 5
                editable: true
            }
            Item { Layout.fillWidth: true }
            Button {
                text: dlg.ai.findingShorts ? qsTr("Cancelar") : qsTr("Buscar")
                highlighted: !dlg.ai.findingShorts
                enabled: dlg.ai.findingShorts || (!dlg.ai.busy && dlg.project.selection.length > 0)
                focusPolicy: Qt.NoFocus
                onClicked: {
                    if (dlg.ai.findingShorts) {
                        dlg.ai.cancelShorts()
                    } else {
                        dlg.chosen = ({})
                        dlg.ai.findShorts(dlg.lengths[length.currentIndex], count.value)
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: dlg.ai.findingShorts
            BusyIndicator { running: parent.visible; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
            Label { text: qsTr("Analizando el audio…"); color: Theme.textMuted }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 160
            clip: true
            spacing: 4
            model: dlg.ai.shorts
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: row
                required property var modelData
                width: list.width - 8
                height: rowLayout.implicitHeight + 12
                radius: Theme.radius
                color: Theme.surfaceRaised
                RowLayout {
                    id: rowLayout
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 8
                    CheckBox {
                        checked: dlg.chosen[row.modelData.index] !== false
                        focusPolicy: Qt.NoFocus
                        onToggled: {
                            const next = Object.assign({}, dlg.chosen)
                            next[row.modelData.index] = checked
                            dlg.chosen = next
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Corto %1 · %2 s · %3 %").arg(row.modelData.index + 1)
                                  .arg(Math.round(row.modelData.seconds)).arg(Math.round(row.modelData.score * 100))
                            font.bold: true
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.text !== "" ? "«" + row.modelData.text + "»" : qsTr("Sin transcripción: elegido por el audio")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                    }
                    Button {
                        text: qsTr("Ver")
                        focusPolicy: Qt.NoFocus
                        onClicked: dlg.project.player.seekFrame(row.modelData.startFrame)
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: list.count === 0 && !dlg.ai.findingShorts
                color: Theme.textMuted
                text: qsTr("Aún no se ha buscado.")
            }
        }
    }
}
