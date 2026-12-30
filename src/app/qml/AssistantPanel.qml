import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Asistente: se escribe una orden, se lee qué cambiaría y se aplica o no. No tapa la línea de tiempo
// ni la bloquea: se pueden elegir clips («este clip») con el panel abierto.
Dialog {
    id: dlg

    required property AssistantController assistant
    required property ProjectController project

    title: qsTr("Asistente")
    modal: false
    closePolicy: Popup.CloseOnEscape
    x: 12
    y: 40
    width: 420

    function start() {
        open()
        orderField.forceActiveFocus()
    }
    onAboutToShow: assistant.checkServer()
    onClosed: assistant.cancel()

    readonly property bool ready: assistant.serverState === "ready"
    function send() {
        if (orderField.text.trim() === "" || !ready || assistant.busy)
            return
        assistant.ask(orderField.text)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: orderField
                Layout.fillWidth: true
                maximumLength: 1000
                placeholderText: qsTr("Por ejemplo: quita el segundo clip y baja la música")
                onAccepted: dlg.send()
                Accessible.name: qsTr("Orden para el asistente")
            }
            Button {
                text: dlg.assistant.busy ? qsTr("Cancelar") : qsTr("Pedir")
                highlighted: !dlg.assistant.busy
                enabled: dlg.assistant.busy || (dlg.ready && orderField.text.trim() !== "")
                onClicked: dlg.assistant.busy ? dlg.assistant.cancel() : dlg.send()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: !dlg.ready
            wrapMode: Text.WordWrap
            text: dlg.assistant.serverState === "checking" ? qsTr("Buscando Ollama…") : dlg.assistant.serverMessage
        }
        Button {
            visible: dlg.assistant.serverState === "off"
            text: qsTr("Comprobar")
            onClicked: dlg.assistant.checkServer()
        }

        ProgressBar { Layout.fillWidth: true; visible: dlg.assistant.busy; indeterminate: true }
        Label {
            id: slowHint
            property bool shown: false
            Layout.fillWidth: true
            visible: dlg.assistant.busy && shown
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            text: qsTr("La primera orden tarda más: se está cargando el modelo. Con la tarjeta gráfica ocupada por otro programa puede tardar minutos.")
            Timer { running: dlg.assistant.busy; interval: 6000; onTriggered: slowHint.shown = true; onRunningChanged: if (running) slowHint.shown = false }
        }

        Label {
            Layout.fillWidth: true
            visible: text !== ""
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dlg.assistant.busy ? "" : dlg.assistant.reply.concat(dlg.assistant.error === "" ? [] : [dlg.assistant.error]).join("\n")
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: !dlg.assistant.busy && dlg.assistant.steps.length > 0
            spacing: 6
            Label {
                text: dlg.assistant.applied ? qsTr("Aplicado:") : qsTr("Esto es lo que cambiará:")
                color: Theme.textMuted
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(220, stepsText.implicitHeight + 4)
                contentWidth: availableWidth
                Label {
                    id: stepsText
                    width: parent.width
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    text: dlg.assistant.steps.map(s => "• " + s).join("\n")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    visible: !dlg.assistant.applied
                    highlighted: true
                    enabled: dlg.assistant.canApply
                    text: qsTr("Aplicar")
                    onClicked: {
                        if (dlg.assistant.apply())
                            orderField.clear()
                        orderField.forceActiveFocus()
                    }
                }
                Button {
                    visible: !dlg.assistant.applied
                    text: qsTr("Descartar")
                    onClicked: { dlg.assistant.discard(); orderField.forceActiveFocus() }
                }
                Button {
                    visible: dlg.assistant.applied
                    // Solo si lo último que se hizo es lo del asistente.
                    enabled: dlg.project.canUndo && dlg.project.undoText.startsWith("Asistente: ")
                    text: qsTr("Deshacer")
                    onClicked: { dlg.project.undo(); dlg.assistant.discard() }
                }
                Item { Layout.fillWidth: true }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dlg.ready
            Label { text: qsTr("Modelo"); color: Theme.textMuted; font.pixelSize: Theme.fontSmall }
            ComboBox {
                Layout.fillWidth: true
                model: dlg.assistant.models
                currentIndex: dlg.assistant.models.indexOf(dlg.assistant.model)
                enabled: !dlg.assistant.busy
                onActivated: dlg.assistant.model = currentText
            }
        }
        Button { Layout.alignment: Qt.AlignRight; text: qsTr("Cerrar"); flat: true; onClicked: dlg.close() }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Funciona en esta computadora con Ollama. Puede equivocarse: lee los cambios antes de aplicarlos; con Ctrl+Z se deshacen.")
        }
    }
}
